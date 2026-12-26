//! The active desk lives in Space. Keep inactive and minimized clients alive without
//! exposing them to rendering, hit testing or keyboard focus.
#[path = "workspace_profiles.rs"]
mod workspace_profiles;

use smithay::{
    desktop::{layer_map_for_output, space::SpaceElement, Space, WindowSurface},
    output::Output,
    reexports::wayland_server::protocol::wl_surface::WlSurface,
    utils::{IsAlive, Logical, Point, Rectangle, Size, SERIAL_COUNTER},
    wayland::{compositor::with_states, shell::xdg::XdgToplevelSurfaceData},
};

use crate::{
    focus::KeyboardFocusTarget,
    shell::{FullscreenSurface, WindowElement},
    state::{AnvilState, Backend},
};

type Rect = Rectangle<i32, Logical>;

#[derive(Debug)]
struct Hidden {
    window: WindowElement,
    location: Point<i32, Logical>,
    desk: u8,
    minimized: bool,
    fullscreen: Option<Output>,
}

#[derive(Debug)]
pub struct Policy {
    pub(crate) zoom: u8,
    pub(crate) peeking: bool,
    peek_windows: Vec<WindowElement>,
    index: u8,
    hidden: Vec<Hidden>,
    // The MRU order includes minimized windows, unlike Space's z-order.
    recent: Vec<WindowElement>,
    shown_desktop: Vec<Vec<WindowElement>>,
    pub(crate) switching: Option<Output>,
    pub(crate) overview: bool,
    pub(crate) pending: Vec<WindowElement>,
}

impl Default for Policy {
    fn default() -> Self {
        Self {
            index: 0,
            hidden: vec![], recent: vec![], pending: vec![],
            switching: None, overview: false,
            shown_desktop: vec![vec![]; 4],
            zoom: 0, peeking: false, peek_windows: vec![],
        }
    }
}

impl Policy {
    // Include windows on inactive workspaces, minimized and not yet mapped.
    pub(crate) fn has_clients(&self, space: &Space<WindowElement>) -> bool {
        space.elements()
            .chain(self.hidden.iter().map(|h| &h.window))
            .chain(self.pending.iter())
            .any(|w| w.alive())
    }

    pub(crate) fn minimized_ids(&self) -> impl Iterator<Item=u32> + '_ {
        self.hidden.iter().filter(|h| h.desk == self.index + 1 && h.minimized).map(|h|crate::session::tasks::id(&h.window))
    }

    /// Reposition both visible and parked clients without changing focus or MRU.
    pub(crate) fn reflow(
        &mut self,
        space: &mut Space<WindowElement>,
        adjust: impl Fn(&WindowElement, Point<i32, Logical>) -> Option<Point<i32, Logical>>,
    ) {
        // map_element raises even when activation is false. Replay the rest
        // of the stack in order so a background window stays in the background.
        let mut moved = false;
        for window in space.elements().cloned().collect::<Vec<_>>() {
            let Some(old) = space.element_location(&window) else {
                continue;
            };
            let next = adjust(&window, old).unwrap_or(old);
            moved |= old != next;
            if moved {
                space.map_element(window, next, false);
            }
        }
        for item in &mut self.hidden {
            if item.fullscreen.is_none() {
                if let Some(next) = adjust(&item.window, item.location) {
                    item.location = next;
                }
            }
        }
    }

    pub(crate) fn focused(&mut self, win: WindowElement) {
        self.recent.retain(|w| w.alive() && *w != win);
        self.recent.push(win);
        self.shown_desktop[self.index as usize].clear();
    }

    pub(crate) fn unmapped(&self, surface: &WlSurface) -> Option<WindowElement> {
        self.pending
            .iter()
            .chain(self.hidden.iter().map(|h| &h.window))
            .find(|w| w.wl_surface().as_deref() == Some(surface))
            .cloned()
    }

    fn retain_windows(&mut self, keep: impl Fn(&WindowElement) -> bool) {
        self.recent.retain(&keep);
        for stack in &mut self.shown_desktop {
            stack.retain(&keep);
        }
        self.peek_windows.retain(&keep);
        self.pending.retain(&keep);
        self.hidden.retain(|h| keep(&h.window));
    }

    pub(crate) fn forget(&mut self, surface: &WlSurface) {
        self.retain_windows(|w| w.alive() && w.wl_surface().as_deref() != Some(surface));
    }

    // XWayland can detach the wl_surface before reporting the X11 unmap.
    #[cfg(feature = "xwayland")]
    pub(crate) fn forget_x11(&mut self, surface: &smithay::xwayland::X11Surface) {
        self.retain_windows(|w| w.alive() && w.0.x11_surface() != Some(surface));
    }
}

impl WindowElement {
    // Override-redirect surfaces include menus, tooltips and drag icons.
    pub(crate) fn is_task(&self) -> bool {
        #[cfg(feature = "xwayland")]
        if self
            .0
            .x11_surface()
            .is_some_and(|w| w.is_override_redirect() || w.window_type() == Some(smithay::xwayland::xwm::WmWindowType::Notification))
        {
            return false;
        }
        self.alive()
    }

    pub(crate) fn request_close(&self) {
        match self.0.underlying_surface() {
            WindowSurface::Wayland(w) => w.send_close(),
            #[cfg(feature = "xwayland")]
            WindowSurface::X11(w) => {
                let _ = w.close();
            }
        }
    }

    pub(crate) fn task_labels(&self) -> Option<(String, String)> {
        #[cfg(feature = "xwayland")]
        if let Some(w) = self.0.x11_surface() {
            let class = w.class();
            let app = if class.trim().is_empty() {
                w.instance()
            } else {
                class
            };
            return Some((app, w.title()));
        }
        let surface = self.wl_surface()?;
        with_states(&surface, |states| {
            let top = states
                .data_map
                .get::<XdgToplevelSurfaceData>()?
                .lock()
                .ok()?;
            Some((
                top.app_id.clone().unwrap_or_default(),
                top.title.clone().unwrap_or_default(),
            ))
        })
    }
}

pub(crate) fn app_id(window: &WindowElement) -> Option<String> {
    window
        .task_labels()
        .map(|(app, _)| app)
        .filter(|app| !app.is_empty())
}

pub(crate) fn work_area(space: &Space<WindowElement>, output: &Output) -> Option<Rect> {
    let geo = space.output_geometry(output)?;
    let zone = layer_map_for_output(output).non_exclusive_zone();
    (!zone.is_empty()).then(|| Rect::new(geo.loc + zone.loc, zone.size))
}

pub(crate) fn fit(
    location: Point<i32, Logical>,
    size: Size<i32, Logical>,
    area: Rect,
) -> Point<i32, Logical> {
    let x = location
        .x
        .clamp(area.loc.x, area.loc.x + (area.size.w - size.w).max(0));
    let y = location
        .y
        .clamp(area.loc.y, area.loc.y + (area.size.h - size.h).max(0));
    (x, y).into()
}

impl<B: Backend> AnvilState<B> {
    pub fn desk_count(&self) -> u8 {
        self.policy.shown_desktop.len() as u8
    }

    pub fn desk_number(&self) -> u8 {
        self.policy.index + 1
    }

    pub(crate) fn window_area(&self, window: &WindowElement) -> Option<Rect> {
        let outputs = self.space.outputs_for_element(window);
        let output = outputs
            .first()
            .or_else(|| {
                self.space
                    .output_under(self.pointer.current_location())
                    .next()
            })
            .or_else(|| self.space.outputs().next())?;
        work_area(&self.space, output)
    }

    // An exclusive layer temporarily receives keyboard input. A client may
    // redraw while it is open, so paint order is not a reliable focus history.
    pub(crate) fn last_focused_visible(&self) -> Option<WindowElement> {
        self.policy
            .recent
            .iter()
            .rev()
            .find(|window| window.is_task() && self.space.element_location(window).is_some())
            .or_else(|| {
                self.space
                    .elements()
                    .filter(|window| window.is_task())
                    .last()
            })
            .cloned()
    }

    pub(crate) fn active_window(&self) -> Option<WindowElement> {
        if matches!(
            self.seat.get_keyboard().and_then(|k| k.current_focus()),
            Some(KeyboardFocusTarget::LayerSurface(_))
        ) {
            return self.last_focused_visible();
        }
        if let Some(KeyboardFocusTarget::Window(window)) =
            self.seat.get_keyboard().and_then(|k| k.current_focus())
        {
            let elem = WindowElement(window);
            if elem.is_task() && self.space.element_location(&elem).is_some() {
                return Some(elem);
            }
        }
        self.space
            .elements()
            .filter(|w| w.is_task())
            .last()
            .cloned()
    }

    pub(crate) fn focus_window(&mut self, window: Option<WindowElement>) {
        if crate::lock::active(){return;}
        if let Some(window) = &window {
            #[cfg(feature = "xwayland")]
            if let (Some(wm), Some(surface)) = (self.xwm.as_mut(), window.0.x11_surface()) {
                let _ = wm.raise_window(surface);
            }
            self.space.raise_element(window, true);
        }
        if let Some(keyboard) = self.seat.get_keyboard() {
            keyboard.set_focus(self, window.map(Into::into), SERIAL_COUNTER.next_serial());
        }
    }

    pub(crate) fn focus_top(&mut self) {
        let top = self.space.elements().filter(|w| w.is_task()).last().cloned();
        let top = if top.as_ref().is_some_and(WindowElement::is_drop_shelf) {
            self.last_focused_visible()
        } else {
            top
        };
        self.focus_window(top);
    }

    fn hide_window(&mut self, window: WindowElement, minimized: bool) {
        let Some(location) = self.space.element_location(&window) else {
            return;
        };
        // The fullscreen renderer keeps a separate reference outside Space.
        let fullscreen = self.space.outputs().find_map(|o| {
            let slot = o.user_data().get::<FullscreenSurface>()?;
            if slot.get().as_ref() != Some(&window) {
                return None;
            }
            slot.clear();
            Some(o.clone())
        });
        if let Some(output) = &fullscreen {
            self.backend_data.reset_buffers(output);
        }
        window.set_activate(false);
        self.space.unmap_elem(&window);
        self.policy.hidden.push(Hidden {
            window,
            location,
            desk: self.desk_number(),
            minimized,
            fullscreen,
        });
    }

    fn restore_window(&mut self, saved: Hidden) {
        let Hidden {
            window,
            location,
            fullscreen,
            ..
        } = saved;
        let area = self
            .space
            .outputs()
            .find(|o| {
                self.space
                    .output_geometry(o)
                    .is_some_and(|g| g.contains(location))
            })
            .or_else(|| self.space.outputs().next())
            .and_then(|o| work_area(&self.space, o));
        let position = fullscreen.as_ref().and_then(|o|self.space.output_geometry(o)).map(|r|r.loc)
            .unwrap_or_else(||area.map_or(location, |rect| fit(location, window.geometry().size, rect)));
        self.space.map_element(window.clone(), position, false);
        if let Some(output) = fullscreen {
            if let Some(slot) = output.user_data().get::<FullscreenSurface>() {
                slot.set(window);
            }
        }
    }

    pub fn switch_desk(&mut self, n: u8) {
        if !(1..=self.desk_count()).contains(&n) || n == self.desk_number() {
            return;
        }
        self.peek(false);
        self.finish_switcher(false);
        let windows: Vec<_> = self.space.elements().cloned().collect();
        for window in windows {
            self.hide_window(window, false);
        }
        self.policy.index = n - 1;
        for saved in std::mem::take(&mut self.policy.hidden) {
            if !saved.window.alive() {
                continue;
            }
            if saved.desk == n && !saved.minimized {
                self.restore_window(saved);
            } else {
                self.policy.hidden.push(saved);
            }
        }
        self.focus_top();
    }

    pub(crate) fn minimize(&mut self, window: WindowElement) {
        let focused = self.active_window().as_ref() == Some(&window);
        self.hide_window(window, true);
        if focused {
            self.focus_top();
        }
    }

    pub fn minimize_window(&mut self) {
        if let Some(window) = self.active_window() {
            self.minimize(window);
        }
    }

    fn recover(&mut self, app: Option<&str>) -> bool {
        let desk = self.desk_number();
        let Some(i) = self.policy.hidden.iter().position(|h| {
            h.desk == desk
                && h.minimized
                && h.window.is_task()
                && (app.is_none() || (!h.window.is_drop_shelf() && app_id(&h.window).as_deref() == app))
        }) else {
            return false;
        };
        let saved = self.policy.hidden.remove(i);
        let window = saved.window.clone();
        self.restore_window(saved);
        self.focus_window(Some(window));
        true
    }

    pub fn summon_app(&mut self, app: &str) -> bool {
        if app.is_empty() {
            return false;
        }
        let window = self
            .space
            .elements()
            .filter(|w| w.is_task() && !w.is_drop_shelf() && app_id(w).as_deref() == Some(app))
            .last()
            .cloned();
        if window.is_some() {
            self.focus_window(window);
            return true;
        }
        self.recover(Some(app))
    }

    pub fn cycle_window(&mut self) {
        if !self.recover(None) {
            // Raising the bottom window rotates the full stack, including a third or fourth window.
            let next = self.space.elements().find(|w| w.is_task()).cloned();
            self.focus_window(next);
        }
    }

    pub fn close_window(&mut self) {
        if let Some(window) = self.active_window() {
            window.request_close();
        }
    }

    pub fn snap_window(&mut self, side: &str) {
        if let Some(window) = self.active_window() {
            self.snap_shortcut(&window, side);
        }
    }

    /// The current desktop only. Tuples contain the window, minimized and active flags.
    pub fn task_windows(&self) -> Vec<(WindowElement, bool, bool)> {
        let active = self.active_window();
        self.space
            .elements()
            .filter(|window| window.is_task())
            .map(|w| (w.clone(), false, active.as_ref() == Some(w)))
            .chain(
                self.policy
                    .hidden
                    .iter()
                    .filter(|h| h.desk == self.desk_number() && h.minimized && h.window.is_task())
                    .map(|h| (h.window.clone(), true, false)),
            )
            .collect()
    }

    /// A preview references the topmost visible window without mapping
    /// clients on other desktops or changing the current keyboard focus.
    pub(crate) fn desktop_preview(&self, desk: u8) -> Option<WindowElement> {
        if desk == self.desk_number() {
            return self
                .space
                .elements()
                .filter(|w| w.is_task())
                .last()
                .cloned();
        }
        self.policy
            .hidden
            .iter()
            .rev()
            .find(|h| h.desk == desk && !h.minimized && h.window.is_task())
            .map(|h| h.window.clone())
    }

    pub(crate) fn switching_order(&self) -> Vec<(WindowElement, bool, bool)> {
        let mut tasks = self.task_windows();
        tasks.reverse();
        tasks.sort_by_cached_key(|(window, _, active)| {
            let recent = self.policy.recent.iter().rev().position(|w| w == window);
            (!active, recent.unwrap_or(usize::MAX))
        });
        tasks
    }

    /// Select a task without toggling it. A switcher snapshot may outlive a closed window.
    pub(crate) fn select_task(&mut self, window: &WindowElement) {
        if !window.is_task() {
            return;
        }
        let hidden = self
            .policy
            .hidden
            .iter()
            .position(|h| h.desk == self.desk_number() && h.minimized && &h.window == window);
        if hidden.is_none() && self.space.element_location(window).is_none() {
            return;
        }

        // A fullscreen client has a separate scan-out slot. Keep it resumable
        // without letting that slot cover the newly selected task.
        let output = hidden
            .and_then(|i| {
                let item = &self.policy.hidden[i];
                item.fullscreen.clone().or_else(|| {
                    self.space
                        .output_under(item.location.to_f64())
                        .next()
                        .cloned()
                })
            })
            .or_else(|| self.space.outputs_for_element(window).first().cloned());
        if let Some(full) = output
            .as_ref()
            .and_then(|o| o.user_data().get::<FullscreenSurface>())
            .and_then(FullscreenSurface::get)
            .filter(|full| full != window)
        {
            self.hide_window(full, true);
        }
        if let Some(i) = hidden {
            let item = self.policy.hidden.remove(i);
            self.restore_window(item);
        }
        self.focus_window(Some(window.clone()));
    }

    /// Notification clicks select an existing window. Taskbar clicks also
    /// toggle minimization, which would hide an already focused conversation.
    pub(crate) fn focus_notification(&mut self, names: &str) -> bool {
        let visible = self.switching_order();
        for name in names.split('\0').filter(|s| !s.is_empty()) {
            let matches = |w: &WindowElement| {
                w.alive() && w.is_task() && app_id(w).is_some_and(|id| id.eq_ignore_ascii_case(name))
            };
            let target = visible
                .iter()
                .find(|(w, _, _)| matches(w))
                .map(|(w, _, _)| (w.clone(), self.desk_number()))
                .or_else(|| {
                    self.policy
                        .hidden
                        .iter()
                        .rev()
                        .find(|h| h.desk != self.desk_number() && matches(&h.window))
                        .map(|h| (h.window.clone(), h.desk))
                });
            if let Some((window, desk)) = target {
                self.finish_switcher(false);
                self.switch_desk(desk);
                self.select_task(&window);
                return true;
            }
        }
        false
    }

    pub fn activate_task(&mut self, window: &WindowElement) {
        self.finish_switcher(false);
        if self.active_window().as_ref() == Some(window) {
            // A delayed drag hover can race with a focus change. Only an
            // actual task button click should toggle the active window.
            if self.dnd_icon.is_none() {
                self.minimize(window.clone());
            }
        } else {
            self.select_task(window);
        }
    }

    // Each workspace owns its own minimized stack. Nine desks fit the
    // numeric shortcuts and the single-byte session protocol.
    pub fn change_workspace(&mut self, new: bool) {
        let here = self.desk_number();
        let count = self.desk_count();
        if new {
            if count < 9 {
                self.policy.shown_desktop.push(vec![]);
                self.switch_desk(count + 1);
            }
            return;
        }
        if count == 1 { return; }
        let target = if here == 1 { 2 } else { here - 1 };
        self.switch_desk(target);
        let parked = self.policy.shown_desktop.remove((here - 1) as usize);
        if target > here { self.policy.index -= 1; }
        self.policy.shown_desktop[self.policy.index as usize].extend(parked);
        for mut h in std::mem::take(&mut self.policy.hidden) {
            if !h.window.alive() { continue; }
            if h.desk == here {
                h.desk = self.desk_number();
                if !h.minimized {
                    self.restore_window(h);
                    continue;
                }
            } else if h.desk > here {
                h.desk -= 1;
            }
            self.policy.hidden.push(h);
        }
        self.focus_top();
    }

    // Peek owns a distinct snapshot: previously minimized windows stay hidden.
    pub(crate) fn peek(&mut self, on: bool) {
        if self.policy.peeking == on { return; }
        self.policy.peeking = on;
        if on {
            let windows: Vec<_> = self.space.elements().filter(|w| w.is_task()).cloned().collect();
            for win in &windows { self.hide_window(win.clone(), true); }
            self.policy.peek_windows = windows;
            self.focus_window(None);
        } else {
            for win in std::mem::take(&mut self.policy.peek_windows) {
                if let Some(i) = self.policy.hidden.iter().position(|h|
                    h.desk == self.desk_number() && h.minimized && h.window == win && win.is_task()) {
                    let saved = self.policy.hidden.remove(i);
                    self.restore_window(saved);
                }
            }
            self.focus_top();
        }
    }

    pub fn minimize_group(&mut self, keep:bool) {
        self.finish_switcher(false);
        let active = if keep { self.active_window() } else { None };
        let windows: Vec<_> = self.space.elements().filter(|w|w.is_task() && Some(*w)!=active.as_ref()).cloned().collect();
        if windows.is_empty() {
            if keep { self.restore_group(); }
            return;
        }
        for w in &windows { self.hide_window(w.clone(),true); }
        self.policy.shown_desktop[self.policy.index as usize].extend(windows);
        self.focus_window(active);
    }

    /// Only restore windows hidden by this invocation, in their original z-order.
    pub fn toggle_desktop(&mut self) {
        self.finish_switcher(false);
        if self.space.elements().any(|w|w.is_task()) {
            self.minimize_group(false);
        } else {
            self.restore_group();
        }
    }
    pub fn restore_group(&mut self) {
        let desk = self.desk_number();
        for w in std::mem::take(&mut self.policy.shown_desktop[self.policy.index as usize]) {
            if let Some(i) = self
                .policy
                .hidden
                .iter()
                .position(|h| h.desk == desk && h.minimized && h.window == w && w.is_task())
            {
                let item = self.policy.hidden.remove(i);
                self.restore_window(item);
            }
        }
        self.focus_top();
    }
}
