use std::{cell::RefCell, os::unix::io::OwnedFd};

use smithay::{
    desktop::Window,
    input::pointer::Focus,
    reexports::wayland_server::protocol::wl_surface::WlSurface,
    utils::{Logical, Rectangle, SERIAL_COUNTER},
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
        xwm::{Reorder, ResizeEdge as X11ResizeEdge, WmWindowProperty, XwmId},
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
        if !window.is_override_redirect() {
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
        let fullscreen = window.is_fullscreen()
            || self.output_sized_game(&window)
            || self
                .xdisplay
                .and_then(|d| initial_fullscreen(d, &window))
                .unwrap_or(false);
        if let Err(err) = window.set_mapped(true) {
            warn!(%err, "Could not map X11 window");
            return;
        }
        let element = WindowElement(Window::new_x11_window(window.clone()));
        element.set_ssd(!window.is_decorated());
        // No Wayland buffer may exist yet. Use the X client's dimensions,
        // never the hit-test bbox (which includes our invisible resize grips).
        let mut rect = window.geometry();
        if let Some(area) = self.window_area(&element) {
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
        self.space.map_element(element, rect.loc, true);
        // Initial EWMH state may precede mapping. SDL also uses fixed-size
        // borderless windows without sending an EWMH client message.
        if fullscreen {
            self.fullscreen_request(xwm, window);
        }
    }

    fn mapped_override_redirect_window(&mut self, _xwm: XwmId, window: X11Surface) {
        let location = window.geometry().loc;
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
        warn!("Xwayland disconnected, continuing with native Wayland");
    }

    fn configure_request(
        &mut self,
        _xwm: XwmId,
        window: X11Surface,
        _x: Option<i32>,
        _y: Option<i32>,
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
                self.space.map_element(element, geometry.loc, false);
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
