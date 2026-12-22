use std::{cell::RefCell, os::unix::io::OwnedFd};

use smithay::{
    desktop::Window,
    input::pointer::Focus,
    reexports::wayland_server::protocol::wl_surface::WlSurface,
    utils::{Logical, Point, Rectangle, SERIAL_COUNTER},
    wayland::{
        compositor::with_states,
        seat::WaylandFocus,
        selection::{
            data_device::{
                clear_data_device_selection, current_data_device_selection_userdata,
                request_data_device_client_selection, set_data_device_selection,
            },
            primary_selection::{
                clear_primary_selection, current_primary_selection_userdata,
                request_primary_client_selection, set_primary_selection,
            },
            SelectionTarget,
        },
        xwayland_shell::{XWaylandShellHandler, XWaylandShellState},
    },
    xwayland::{
        xwm::{Reorder, ResizeEdge as X11ResizeEdge, WmWindowProperty, WmWindowType, XwmId},
        X11Surface, X11Wm, XwmHandler,
    },
};
use tracing::{error, trace, warn};

use crate::{
    focus::{KeyboardFocusTarget, PointerFocusTarget},
    state::Backend,
    AnvilState,
};

use super::{
    FullscreenSurface, PointerMoveSurfaceGrab, PointerResizeSurfaceGrab, ResizeData, ResizeEdge,
    ResizeState, SurfaceData, TouchMoveSurfaceGrab, WindowElement, WorkAreaFrame,
};

// Smithay 0.7 tracks later ClientMessages, but the initial EWMH property
// belongs to the client until the WM maps it. Read it before focus overwrites it.
fn initial_fullscreen(display: u32, window: &X11Surface) -> Option<bool> {
    use x11rb::protocol::xproto::{AtomEnum, ConnectionExt};
    let (conn, _) = x11rb::connect(Some(&format!(":{display}"))).ok()?;
    let state = conn.intern_atom(true, b"_NET_WM_STATE").ok()?;
    let full = conn.intern_atom(true, b"_NET_WM_STATE_FULLSCREEN").ok()?;
    let reply = conn
        .get_property(
            false,
            window.window_id(),
            state.reply().ok()?.atom,
            AtomEnum::ATOM,
            0,
            64,
        )
        .ok()?
        .reply()
        .ok()?;
    let atom = full.reply().ok()?.atom;
    let found = reply.value32()?.any(|v| v == atom);
    Some(found)
}

// X11 applications do not see Wayland's exclusive layer zones. Advertise a
// desktop work area and constrain notification popups which ignore that hint.
fn notification_rect(window: &X11Surface) -> bool {
    window.window_type() == Some(WmWindowType::Notification)
}

// Steam's Chromium popups can be exposed as ordinary override-redirect
// windows. Restrict the fallback to compact, corner-aligned Steam surfaces
// that actually overlap a reserved edge; leave in-app menus alone.
fn steam_corner_popup(window: &X11Surface, rect: Rectangle<i32, Logical>, screen: Rectangle<i32, Logical>, area: Rectangle<i32, Logical>) -> bool {
    let steam = [window.class(), window.instance()].iter().any(|s| s.eq_ignore_ascii_case("steam") || s.eq_ignore_ascii_case("steamwebhelper"));
    window.is_override_redirect() && steam
        && !matches!(window.window_type(), Some(WmWindowType::Tooltip | WmWindowType::DropdownMenu))
        && corner_overlap(rect, screen, area)
}

fn corner_overlap(rect: Rectangle<i32, Logical>, screen: Rectangle<i32, Logical>, area: Rectangle<i32, Logical>) -> bool {
    if rect.size.w < 120 || rect.size.h < 32 || rect.size.w > 700 || rect.size.h > 320
        || rect.intersection(screen).is_none() || rect.intersection(area) == Some(rect) {
        return false;
    }
    let right = rect.loc.x + rect.size.w;
    let bottom = rect.loc.y + rect.size.h;
    let screen_right = screen.loc.x + screen.size.w;
    let screen_bottom = screen.loc.y + screen.size.h;
    let near_x = (rect.loc.x - screen.loc.x).abs() <= 48 || (right - screen_right).abs() <= 48;
    let near_y = (rect.loc.y - screen.loc.y).abs() <= 48 || (bottom - screen_bottom).abs() <= 48;
    let joins_x = (area.loc.x > screen.loc.x && rect.loc.x < area.loc.x)
        || (area.loc.x + area.size.w < screen_right && right > area.loc.x + area.size.w);
    let joins_y = (area.loc.y > screen.loc.y && rect.loc.y < area.loc.y)
        || (area.loc.y + area.size.h < screen_bottom && bottom > area.loc.y + area.size.h);
    (near_x && joins_y) || (near_y && joins_x)
}

fn safe_toast_location(rect: Rectangle<i32, Logical>, area: Rectangle<i32, Logical>) -> Point<i32, Logical> {
    // Do not move a popup already inside the usable area. Otherwise leave an
    // extra gap to the taskbar, without resizing the client's own surface.
    if rect.intersection(area) == Some(rect) {
        return rect.loc;
    }
    let inset_x = 8.min(((area.size.w - rect.size.w) / 2).max(0));
    let inset_y = 8.min(((area.size.h - rect.size.h) / 2).max(0));
    let inset = Rectangle::new(
        (area.loc.x + inset_x, area.loc.y + inset_y).into(),
        (area.size.w - inset_x * 2, area.size.h - inset_y * 2).into(),
    );
    crate::policy::fit(rect.loc, rect.size, inset)
}

// Called on each frame. A failed X11 write can leave a partial result,
// so invalidate the last success and retry without blocking each frame.
fn publish_workarea<T: Copy + Eq, E>(
    last: &mut Option<T>,
    retry: &mut Option<std::time::Instant>,
    now: std::time::Instant,
    key: T,
    send: impl FnOnce() -> Result<(), E>,
) -> Result<(), E> {
    if *last == Some(key) || retry.is_some_and(|deadline| now < deadline) {
        return Ok(());
    }
    *last = None;
    *retry = Some(now + std::time::Duration::from_secs(1));
    send()?;
    *last = Some(key);
    *retry = None;
    Ok(())
}

fn ewmh_workarea(display: u32, area: [u32; 4], count: u8, current: u8) -> Result<(), Box<dyn std::error::Error>> {
    use x11rb::{connection::Connection, protocol::xproto::{AtomEnum, ConnectionExt, PropMode}, wrapper::ConnectionExt as _};
    let (conn, screen) = x11rb::connect(Some(&format!(":{display}")))?;
    let root = conn.setup().roots[screen].root;
    let atom = |name: &[u8]| -> Result<u32, Box<dyn std::error::Error>> {
        Ok(conn.intern_atom(false, name)?.reply()?.atom)
    };
    let work = atom(b"_NET_WORKAREA")?;
    let supported = atom(b"_NET_SUPPORTED")?;
    let desktops = atom(b"_NET_NUMBER_OF_DESKTOPS")?;
    let active = atom(b"_NET_CURRENT_DESKTOP")?;
    let areas = area.repeat(count as usize);
    conn.change_property32(PropMode::REPLACE, root, work, AtomEnum::CARDINAL, &areas)?.check()?;
    // Publish read-only workspace status so clients can select the relevant
    // four-item work-area entry. Do not claim unsupported desktop requests.
    conn.change_property32(PropMode::REPLACE, root, desktops, AtomEnum::CARDINAL, &[count as u32])?.check()?;
    conn.change_property32(PropMode::REPLACE, root, active, AtomEnum::CARDINAL, &[current as u32])?.check()?;
    let supported_reply = conn.get_property(false, root, supported, AtomEnum::ATOM, 0, 1024)?.reply()?;
    let mut atoms: Vec<u32> = supported_reply.value32().into_iter().flatten().collect();
    if !atoms.contains(&work) {
        atoms.push(work);
        conn.change_property32(PropMode::REPLACE, root, supported, AtomEnum::ATOM, &atoms)?.check()?;
    }
    conn.flush()?;
    Ok(())
}

fn owns_grab(window: &X11Surface, focus: &PointerFocusTarget) -> bool {
    match focus {
        PointerFocusTarget::X11Surface(x11) => x11 == window,
        PointerFocusTarget::SSD(frame) => frame
            .wl_surface()
            .is_some_and(|surface| window.wl_surface().as_ref() == Some(surface.as_ref())),
        PointerFocusTarget::WlSurface(_) => false,
    }
}

impl<BackendData: Backend> XWaylandShellHandler for AnvilState<BackendData> {
    fn xwayland_shell_state(&mut self) -> &mut XWaylandShellState {
        &mut self.xwayland_shell_state
    }

    fn surface_associated(&mut self, _: XwmId, _: WlSurface, window: X11Surface) {
        if !window.is_override_redirect() && !notification_rect(&window) {
            // This hook can run before the first Wayland buffer is committed.
            self.handle.insert_idle(move |state| {
                if let Some(element) = state.x11_element(&window) {
                    state.focus_window(Some(element));
                }
            });
        }
    }
}

impl<BackendData: Backend> XwmHandler for AnvilState<BackendData> {
    fn xwm_state(&mut self, _xwm: XwmId) -> &mut X11Wm {
        self.xwm.as_mut().unwrap()
    }

    fn new_window(&mut self, _xwm: XwmId, _window: X11Surface) {}
    fn new_override_redirect_window(&mut self, _xwm: XwmId, _window: X11Surface) {}

    fn map_window_request(&mut self, xwm: XwmId, window: X11Surface) {
        let notification = notification_rect(&window);
        let fullscreen = !notification && (window.is_fullscreen()
            || self.output_sized_game(&window)
            || self
                .xdisplay
                .and_then(|d| initial_fullscreen(d, &window))
                .unwrap_or(false));
        if let Err(err) = window.set_mapped(true) {
            warn!(%err, "Could not map X11 window");
            return;
        }
        let element = WindowElement(Window::new_x11_window(window.clone()));
        element.set_ssd(!notification && !window.is_decorated());
        // No Wayland buffer may exist yet. Use the X client's dimensions,
        // never the hit-test bbox (which includes our invisible resize grips).
        let mut rect = window.geometry();
        if notification {
            rect.loc = self.notification_location(&window, rect);
        } else if let Some(area) = self.window_area(&element) {
            let header = if window.is_decorated() {
                0
            } else {
                super::ssd::HEADER_BAR_HEIGHT
            };
            rect.size.w = rect.size.w.clamp(1, area.size.w.max(1));
            rect.size.h = rect.size.h.clamp(1, (area.size.h - header).max(1));
            rect.loc.x = area.loc.x + (area.size.w - rect.size.w) / 2;
            rect.loc.y = area.loc.y + (area.size.h - rect.size.h - header).max(0) / 2;
        }
        if let Err(err) = window.configure(rect) {
            warn!(%err, "Could not configure X11 window");
            let _ = window.set_mapped(false);
            return;
        }
        self.space.map_element(element, rect.loc, !notification);
        // Initial EWMH state may precede mapping. SDL also uses fixed-size
        // borderless windows without sending an EWMH client message.
        if fullscreen {
            self.fullscreen_request(xwm, window);
        }
    }

    fn mapped_override_redirect_window(&mut self, _xwm: XwmId, window: X11Surface) {
        let location = self.notification_location(&window, window.geometry());
        let window = WindowElement(Window::new_x11_window(window));
        self.space.map_element(window, location, false);
    }

    fn unmapped_window(&mut self, _xwm: XwmId, window: X11Surface) {
        self.remove_x11(&window);
        if !window.is_override_redirect() {
            let _ = window.set_mapped(false);
        }
    }

    fn destroyed_window(&mut self, _xwm: XwmId, window: X11Surface) {
        self.remove_x11(&window);
    }

    fn disconnected(&mut self, _xwm: XwmId) {
        self.xdisplay = None;
        self.x11_workarea = None;
        warn!("Xwayland disconnected, continuing with native Wayland");
    }

    fn configure_request(
        &mut self,
        _xwm: XwmId,
        window: X11Surface,
        x: Option<i32>,
        y: Option<i32>,
        w: Option<u32>,
        h: Option<u32>,
        _reorder: Option<Reorder>,
    ) {
        // we just set the new size, but don't let windows move themselves around freely
        if window.is_fullscreen() || window.is_maximized() {
            let _ = window.configure(None);
            return;
        }
        let mut geo = window.geometry();
        if let Some(w) = w {
            geo.size.w = w.clamp(1, u16::MAX as u32) as i32;
        }
        if let Some(h) = h {
            geo.size.h = h.clamp(1, u16::MAX as u32) as i32;
        }
        if notification_rect(&window) {
            if let Some(x) = x { geo.loc.x = x; }
            if let Some(y) = y { geo.loc.y = y; }
            geo.loc = self.notification_location(&window, geo);
            if window.configure(geo).is_ok() {
                if let Some(element) = self.x11_element(&window) {
                    self.space.map_element(element, geo.loc, false);
                }
            }
            return;
        }
        let _ = window.configure(geo);
    }

    fn configure_notify(
        &mut self,
        _xwm: XwmId,
        window: X11Surface,
        geometry: Rectangle<i32, Logical>,
        _above: Option<u32>,
    ) {
        // A managed client's position belongs to Space. A delayed notification
        // from an earlier resize must not move it back during a drag.
        if window.is_override_redirect() {
            if let Some(element) = self.x11_element(&window) {
                let location = self.notification_location(&window, geometry);
                self.space.map_element(element, location, false);
            }
        }
    }

    fn minimize_request(&mut self, _: XwmId, window: X11Surface) {
        if let Some(element) = self.x11_element(&window) {
            self.minimize(element);
        }
    }

    fn unminimize_request(&mut self, _: XwmId, window: X11Surface) {
        if let Some(element) = self
            .task_windows()
            .into_iter()
            .find_map(|(w, _, _)| (w.0.x11_surface() == Some(&window)).then_some(w))
        {
            self.select_task(&element);
        }
    }

    fn maximize_request(&mut self, _xwm: XwmId, window: X11Surface) {
        self.maximize_request_x11(&window);
    }

    fn unmaximize_request(&mut self, _xwm: XwmId, window: X11Surface) {
        if !window.is_maximized() {
            return;
        }
        if let Some(element) = self.x11_element(&window) {
            self.apply_snap(&element, "down");
        }
    }

    fn property_notify(&mut self, xwm: XwmId, window: X11Surface, property: WmWindowProperty) {
        if matches!(
            property,
            WmWindowProperty::NormalHints | WmWindowProperty::MotifHints
        ) && !window.is_fullscreen()
            && self.output_sized_game(&window)
        {
            self.fullscreen_request(xwm, window);
        }
    }

    fn fullscreen_request(&mut self, _: XwmId, window: X11Surface) {
        let Some(element) = self.x11_element(&window) else {
            return;
        };
        let Some(output) = self
            .game_output(&window)
            .or_else(|| self.space.outputs_for_element(&element).into_iter().next())
            .or_else(|| {
                self.space
                    .output_under(self.pointer.current_location())
                    .next()
                    .cloned()
            })
            .or_else(|| self.space.outputs().next().cloned())
        else {
            return;
        };
        if output
            .user_data()
            .get::<FullscreenSurface>()
            .and_then(FullscreenSurface::get)
            .as_ref()
            == Some(&element)
        {
            return;
        }
        let Some(geometry) = self.space.output_geometry(&output) else {
            return;
        };
        let area = self.window_area(&element).unwrap_or(geometry);
        let old = WorkAreaFrame::new(
            &element,
            area,
            window.geometry(),
            window.min_size().unwrap_or_default(),
        );
        if window.set_fullscreen(true).is_err() || window.configure(geometry).is_err() {
            return;
        }
        old.save(&element);
        element.set_ssd(false);
        self.space.map_element(element.clone(), geometry.loc, true);
        output
            .user_data()
            .insert_if_missing(FullscreenSurface::default);
        if let Some(slot) = output.user_data().get::<FullscreenSurface>() {
            slot.set(element);
        }
    }

    fn unfullscreen_request(&mut self, _: XwmId, window: X11Surface) {
        let Some(element) = self.x11_element(&window) else {
            return;
        };
        if window.set_fullscreen(false).is_err() {
            return;
        }
        self.clear_x11_fullscreen(&element);
        element.set_ssd(!window.is_decorated());
        if let Some(saved) = WorkAreaFrame::take(&element) {
            let rect = self
                .window_area(&element)
                .and_then(|area| saved.adjusted(area))
                .unwrap_or(saved.client);
            let _ = window.configure(rect);
            self.space.map_element(element, rect.loc, true);
        }
    }

    fn resize_request(&mut self, _: XwmId, window: X11Surface, _: u32, edges: X11ResizeEdge) {
        self.resize_request_x11(&window, edges.into());
    }

    fn move_request(&mut self, _xwm: XwmId, window: X11Surface, _button: u32) {
        self.move_request_x11(&window)
    }

    fn allow_selection_access(&mut self, xwm: XwmId, _selection: SelectionTarget) -> bool {
        if let Some(keyboard) = self.seat.get_keyboard() {
            // check that an X11 window is focused
            if let Some(KeyboardFocusTarget::Window(w)) = keyboard.current_focus() {
                if let Some(surface) = w.x11_surface() {
                    if surface.xwm_id() == Some(xwm) {
                        return true;
                    }
                }
            }
        }
        false
    }

    fn send_selection(
        &mut self,
        _xwm: XwmId,
        selection: SelectionTarget,
        mime_type: String,
        fd: OwnedFd,
    ) {
        match selection {
            SelectionTarget::Clipboard => {
                if let Err(err) = request_data_device_client_selection(&self.seat, mime_type, fd) {
                    error!(
                        ?err,
                        "Failed to request current wayland clipboard for Xwayland",
                    );
                }
            }
            SelectionTarget::Primary => {
                if let Err(err) = request_primary_client_selection(&self.seat, mime_type, fd) {
                    error!(
                        ?err,
                        "Failed to request current wayland primary selection for Xwayland",
                    );
                }
            }
        }
    }

    fn new_selection(&mut self, _xwm: XwmId, selection: SelectionTarget, mime_types: Vec<String>) {
        trace!(?selection, ?mime_types, "Got Selection from X11",);
        // TODO check, that focused windows is X11 window before doing this
        match selection {
            SelectionTarget::Clipboard => {
                set_data_device_selection(&self.display_handle, &self.seat, mime_types, None)
            }
            SelectionTarget::Primary => {
                set_primary_selection(&self.display_handle, &self.seat, mime_types, None)
            }
        }
    }

    fn cleared_selection(&mut self, _xwm: XwmId, selection: SelectionTarget) {
        match selection {
            SelectionTarget::Clipboard => {
                if current_data_device_selection_userdata(&self.seat)
                    .is_some_and(|data| data.is_none())
                {
                    clear_data_device_selection(&self.display_handle, &self.seat)
                }
            }
            SelectionTarget::Primary => {
                if current_primary_selection_userdata(&self.seat).is_some_and(|data| data.is_none())
                {
                    clear_primary_selection(&self.display_handle, &self.seat)
                }
            }
        }
    }
}

impl<BackendData: Backend> AnvilState<BackendData> {
    fn notification_location(&self, window: &X11Surface, rect: Rectangle<i32, Logical>) -> Point<i32, Logical> {
        let output = self.space.outputs().filter_map(|o| {
            let screen = self.space.output_geometry(o)?;
            let overlap = rect.intersection(screen)?;
            Some((o, screen, i64::from(overlap.size.w) * i64::from(overlap.size.h)))
        }).max_by_key(|(_, _, pixels)| *pixels);
        let Some((output, screen, _)) = output else { return rect.loc; };
        let Some(area) = crate::policy::work_area(&self.space, output) else { return rect.loc; };
        if notification_rect(window) || steam_corner_popup(window, rect, screen, area) {
            return safe_toast_location(rect, area);
        }
        rect.loc
    }

    pub(crate) fn sync_x11_workarea(&mut self) {
        if self.xwm.is_none() { return; }
        let Some(display) = self.xdisplay else { return; };
        // EWMH only provides one rectangle per desktop, so publish the
        // bounding area for all monitors and enforce each output separately
        // when mapping an actual notification.
        let Some(area) = self.space.outputs()
            .filter_map(|o| crate::policy::work_area(&self.space, o))
            .reduce(|a, b| a.merge(b)) else { return; };
        let scale = std::env::var("ANVIL_XWAYLAND_SCALE").ok()
            .and_then(|v| v.parse::<f64>().ok())
            .filter(|v| v.is_finite() && *v > 0.).unwrap_or(1.);
        let px = |v: i32| (f64::from(v) * scale).round().max(0.) as u32;
        let x = px(area.loc.x);
        let y = px(area.loc.y);
        let values = [x, y, px(area.loc.x + area.size.w).saturating_sub(x), px(area.loc.y + area.size.h).saturating_sub(y)];
        let count = self.desk_count();
        let current = self.desk_number().saturating_sub(1);
        let key = (display, values, count, current);
        if let Err(err) = publish_workarea(
            &mut self.x11_workarea,
            &mut self.x11_workarea_retry,
            std::time::Instant::now(),
            key,
            || ewmh_workarea(display, values, count, current),
        ) {
            warn!(%err, "Could not publish X11 desktop work area");
        }
    }

    fn game_output(&self, window: &X11Surface) -> Option<smithay::output::Output> {
        let size = window.min_size()?;
        if window.max_size() != Some(size) {
            return None;
        }
        let loc = window.geometry().loc;
        self.space
            .outputs()
            .filter(|o| {
                self.space
                    .output_geometry(o)
                    .is_some_and(|r| r.size == size)
            })
            .max_by_key(|o| {
                self.space
                    .output_geometry(o)
                    .is_some_and(|r| r.contains(loc))
            })
            .cloned()
    }
    fn output_sized_game(&self, window: &X11Surface) -> bool {
        // Smithay is_decorated() here means Motif explicitly disables WM borders.
        window.is_decorated()
            && !window.is_maximized()
            && !window.is_override_redirect()
            && !window.is_popup()
            && window.is_transient_for().is_none()
            && self.game_output(window).is_some()
    }

    fn x11_element(&self, window: &X11Surface) -> Option<WindowElement> {
        self.space
            .elements()
            .find(|w| w.0.x11_surface() == Some(window))
            .cloned()
    }

    fn clear_x11_fullscreen(&mut self, element: &WindowElement) {
        for output in self.space.outputs() {
            if let Some(slot) = output.user_data().get::<FullscreenSurface>() {
                if slot.get().as_ref() == Some(element) {
                    slot.clear();
                    self.backend_data.reset_buffers(output);
                }
            }
        }
    }

    fn remove_x11(&mut self, window: &X11Surface) {
        self.policy.forget_x11(window);
        if let Some(element) = self.x11_element(window) {
            let focused = matches!(self.seat.get_keyboard().and_then(|k| k.current_focus()),
                Some(KeyboardFocusTarget::Window(w)) if w == element.0);
            self.clear_x11_fullscreen(&element);
            self.space.unmap_elem(&element);
            if focused {
                self.focus_top();
            }
        }
    }

    pub fn maximize_request_x11(&mut self, window: &X11Surface) {
        if let Some(element) = self.x11_element(window) {
            self.apply_snap(&element, "maximize");
        }
    }

    pub(super) fn resize_request_x11(&mut self, window: &X11Surface, edges: ResizeEdge) {
        if edges.is_empty()
            || window.is_fullscreen()
            || window.is_maximized()
            || window.is_override_redirect()
        {
            return;
        }
        let Some(start_data) = self.pointer.grab_start_data() else {
            return;
        };
        if !start_data
            .focus
            .as_ref()
            .is_some_and(|(focus, _)| owns_grab(window, focus))
        {
            return;
        }
        let Some(element) = self.x11_element(window) else {
            return;
        };
        let Some(initial_window_location) = self.space.element_location(&element) else {
            return;
        };
        let Some(surface) = window.wl_surface() else {
            return;
        };
        let initial_window_size = element.0.geometry().size;
        with_states(&surface, |states| {
            states
                .data_map
                .insert_if_missing(|| RefCell::new(SurfaceData::default()));
            if let Some(data) = states.data_map.get::<RefCell<SurfaceData>>() {
                data.borrow_mut().resize_state = ResizeState::Resizing(ResizeData {
                    edges,
                    initial_window_location,
                    initial_window_size,
                });
            }
        });
        let grab = PointerResizeSurfaceGrab {
            start_data,
            window: element,
            edges,
            initial_window_location,
            initial_window_size,
            last_window_size: initial_window_size,
        };
        self.pointer
            .clone()
            .set_grab(self, grab, SERIAL_COUNTER.next_serial(), Focus::Clear);
        self.cursor_status = super::ssd::resize_cursor(edges);
    }

    pub fn move_request_x11(&mut self, window: &X11Surface) {
        if window.is_fullscreen() || window.is_override_redirect() {
            return;
        }
        let Some(element) = self.x11_element(window) else {
            return;
        };
        let Some(location) = self.space.element_location(&element) else {
            return;
        };
        let drag = super::snap::MoveDrag::new(location);
        if let Some(touch) = self.seat.get_touch() {
            if let Some(start_data) = touch.grab_start_data() {
                if !start_data
                    .focus
                    .as_ref()
                    .is_some_and(|(focus, _)| owns_grab(window, focus))
                {
                    return;
                }
                let grab = TouchMoveSurfaceGrab {
                    start_data,
                    window: element,
                    drag,
                };
                touch.set_grab(self, grab, SERIAL_COUNTER.next_serial());
                return;
            }
        }
        let Some(start_data) = self.pointer.grab_start_data() else {
            return;
        };
        if !start_data
            .focus
            .as_ref()
            .is_some_and(|(focus, _)| owns_grab(window, focus))
        {
            return;
        }
        let grab = PointerMoveSurfaceGrab {
            start_data,
            window: element,
            drag,
        };
        self.pointer
            .clone()
            .set_grab(self, grab, SERIAL_COUNTER.next_serial(), Focus::Clear);
    }
}

#[cfg(test)]
mod toast_tests {
    use super::*;
    fn r(x:i32,y:i32,w:i32,h:i32) -> Rectangle<i32,Logical> {
        Rectangle::new((x,y).into(),(w,h).into())
    }
    #[test]
    fn retries_failed_workarea_writes_and_caches_only_success() {
        let now = std::time::Instant::now();
        let mut last = Some(1);
        let mut retry = None;
        assert!(publish_workarea(&mut last, &mut retry, now, 2, || Err(())).is_err());
        assert_eq!(last, None);
        publish_workarea(&mut last, &mut retry, now, 2, || -> Result<(), ()> { panic!() }).unwrap();
        let later = now + std::time::Duration::from_secs(2);
        publish_workarea(&mut last, &mut retry, later, 2, || Ok::<_, ()>(())).unwrap();
        assert_eq!(last, Some(2));
        assert_eq!(retry, None);
        publish_workarea(&mut last, &mut retry, later, 2, || -> Result<(), ()> { panic!() }).unwrap();
    }

    #[test]
    fn moves_popups_clear_of_every_taskbar_edge() {
        let screen = r(1920,0,1920,1080);
        for (area, popup, expected) in [
            (r(1920,0,1920,1024),r(3500,1000,320,80),(3500,936)),
            (r(1920,56,1920,1024),r(3500,0,320,80),(3500,64)),
            (r(1976,0,1864,1080),r(1920,995,320,80),(1984,992)),
            (r(1920,0,1864,1080),r(3520,995,320,80),(3456,992)),
        ] {
            assert!(corner_overlap(popup, screen, area));
            assert_eq!(safe_toast_location(popup,area),expected.into());
        }
    }
    #[test]
    fn ordinary_menus_and_already_safe_popups_are_unchanged() {
        let screen = r(0,0,1920,1080);
        let area = r(0,0,1920,1024);
        let safe = r(1580,900,320,80);
        assert!(!corner_overlap(safe,screen,area));
        assert_eq!(safe_toast_location(safe,area),safe.loc);
        assert!(!corner_overlap(r(700,1000,320,80),screen,area));
        assert!(!corner_overlap(r(0,0,1920,1080),screen,area));
        assert!(!corner_overlap(r(1850,1050,60,25),screen,area));
    }
}
