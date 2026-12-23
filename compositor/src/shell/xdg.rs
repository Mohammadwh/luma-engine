use std::cell::RefCell;

use smithay::{
    desktop::{
        find_popup_root_surface, get_popup_toplevel_coords, layer_map_for_output,
        space::SpaceElement, PopupKeyboardGrab, PopupKind, PopupPointerGrab, PopupUngrabStrategy,
        Space, Window, WindowSurfaceType,
    },
    input::{pointer::Focus, Seat},
    reexports::{
        wayland_protocols::xdg::{decoration as xdg_decoration, shell::server::xdg_toplevel},
        wayland_server::{
            protocol::{wl_output, wl_seat, wl_surface::WlSurface},
            Resource,
        },
    },
    utils::{Logical, Point, Rectangle, Serial},
    wayland::{
        compositor::with_states,
        seat::WaylandFocus,
        shell::xdg::{
            Configure, PopupSurface, PositionerState, ToplevelSurface, XdgShellHandler,
            XdgShellState,
        },
    },
};
use tracing::{trace, warn};

use crate::{
    focus::KeyboardFocusTarget,
    shell::{TouchMoveSurfaceGrab, TouchResizeSurfaceGrab},
    state::{AnvilState, Backend},
};

use super::{
    fullscreen_output_geometry, snap, FullscreenSurface, PointerMoveSurfaceGrab,
    PointerResizeSurfaceGrab, ResizeData, ResizeEdge, ResizeState, SurfaceData, WindowElement,
    WorkAreaFrame,
};

impl<BackendData: Backend> XdgShellHandler for AnvilState<BackendData> {
    fn xdg_shell_state(&mut self) -> &mut XdgShellState {
        &mut self.xdg_shell_state
    }

    fn new_toplevel(&mut self, surface: ToplevelSurface) {
        // Do not send a configure here, the initial configure
        // of a xdg_surface has to be sent during the commit if
        // the surface is not already configured
        let window = WindowElement(Window::new_wayland_window(surface.clone()));
        // The initial commit has no buffer. Do not give it focus or a hit-test region yet.
        self.policy.pending.push(window);
    }

    fn toplevel_destroyed(&mut self, surface: ToplevelSurface) {
        self.policy.forget(surface.wl_surface());
        if let Some(window) = self.window_for_surface(surface.wl_surface()) {
            let was_top = matches!(
                self.seat.get_keyboard().and_then(|k| k.current_focus()),
                Some(crate::focus::KeyboardFocusTarget::Window(ref w)) if w == &window.0
            ) || (self.space.elements().last() == Some(&window) && !window.is_drop_shelf());
            self.space.unmap_elem(&window);
            if was_top {
                self.focus_top();
            }
        }
    }

    fn minimize_request(&mut self, surface: ToplevelSurface) {
        if let Some(window) = self.window_for_surface(surface.wl_surface()) {
            self.minimize(window);
        }
    }

    fn show_window_menu(
        &mut self,
        surface: ToplevelSurface,
        seat: wl_seat::WlSeat,
        serial: Serial,
        _location: Point<i32, Logical>,
    ) {
        // Require a real pointer grab belonging to this precise toplevel.
        // Use the compositor's pointer position, never a client-supplied offset.
        let Some(seat) = Seat::<Self>::from_resource(&seat) else {
            return;
        };
        let Some(pointer) = seat.get_pointer().filter(|p| p.has_grab(serial)) else {
            return;
        };
        let Some((focus, _)) = pointer.grab_start_data().and_then(|s| s.focus) else {
            return;
        };
        if focus.wl_surface().as_deref() == Some(surface.wl_surface()) {
            self.window_menu = self.window_for_surface(surface.wl_surface());
        }
    }

    fn new_popup(&mut self, surface: PopupSurface, _positioner: PositionerState) {
        // Do not send a configure here, the initial configure
        // of a xdg_surface has to be sent during the commit if
        // the surface is not already configured

        self.unconstrain_popup(&surface);

        if let Err(err) = self.popups.track_popup(PopupKind::from(surface)) {
            warn!("Failed to track popup: {}", err);
        }
    }

    fn reposition_request(
        &mut self,
        surface: PopupSurface,
        positioner: PositionerState,
        token: u32,
    ) {
        surface.with_pending_state(|state| {
            let geometry = positioner.get_geometry();
            state.geometry = geometry;
            state.positioner = positioner;
        });
        self.unconstrain_popup(&surface);
        surface.send_repositioned(token);
    }

    fn move_request(&mut self, surface: ToplevelSurface, seat: wl_seat::WlSeat, serial: Serial) {
        let seat: Seat<AnvilState<BackendData>> = Seat::from_resource(&seat).unwrap();
        self.move_request_xdg(&surface, &seat, serial)
    }

    fn resize_request(
        &mut self,
        surface: ToplevelSurface,
        seat: wl_seat::WlSeat,
        serial: Serial,
        edges: xdg_toplevel::ResizeEdge,
    ) {
        if let Some(seat) = Seat::from_resource(&seat) {
            self.resize_request_xdg(&surface, &seat, serial, edges.into());
        }
    }

    fn ack_configure(&mut self, surface: WlSurface, configure: Configure) {
        if let Configure::Toplevel(configure) = configure {
            // A terminal may skip every intermediate configure during a short drag.
            // The acknowledged serial and state, not the previous buffer, identify the end.
            if !configure
                .state
                .states
                .contains(xdg_toplevel::State::Resizing)
            {
                with_states(&surface, |states| {
                    if let Some(cell) = states.data_map.get::<RefCell<SurfaceData>>() {
                        let mut data = cell.borrow_mut();
                        if let ResizeState::WaitingForFinalAck(resize, serial) = data.resize_state {
                            if configure.serial >= serial {
                                data.resize_state = ResizeState::WaitingForCommit(resize);
                            }
                        }
                    }
                });
            }

            let window = self
                .window_for_surface(&surface)
                .or_else(|| self.policy.unmapped(&surface));
            if let Some(window) = window {
                use xdg_decoration::zv1::server::zxdg_toplevel_decoration_v1::Mode;
                let is_ssd = configure
                    .state
                    .decoration_mode
                    .map(|mode| mode == Mode::ServerSide)
                    .unwrap_or(false);
                window.set_ssd(is_ssd && !configure.state.states.contains(xdg_toplevel::State::Fullscreen));
            }
        }
    }

    fn fullscreen_request(
        &mut self,
        surface: ToplevelSurface,
        mut wl_output: Option<wl_output::WlOutput>,
    ) {
        if surface
            .current_state()
            .capabilities
            .contains(xdg_toplevel::WmCapabilities::Fullscreen)
        {
            let wl_surface = surface.wl_surface();
            let mapped = self.window_for_surface(wl_surface);
            // Do not surface a minimized window or a different workspace.
            let candidate = mapped.as_ref().or_else(|| {
                self.policy.pending.iter().find(|w| w.wl_surface().as_deref() == Some(wl_surface))
            });
            if let Some((window, (output, geometry))) = candidate.and_then(|window| {
                fullscreen_output_geometry(window, wl_output.as_ref(), &self.space,
                    self.pointer.current_location()).map(|g| (window, g))
            }) {
                if let Ok(client) = self.display_handle.get_client(wl_surface.id()) {
                    wl_output = output.client_outputs(&client).next();
                }
                if let (Some(loc), Some(area), Some(min)) = (
                    self.space.element_location(window),
                    self.window_area(window),
                    snap::resizable_minimum(window),
                ) {
                    let client = Rectangle::new(loc, window.0.geometry().size);
                    WorkAreaFrame::new(window, area, client, min).save(window);
                }
                surface.with_pending_state(|state| {
                    state.states.set(xdg_toplevel::State::Fullscreen);
                    state.size = Some(geometry.size);
                    state.bounds = Some(geometry.size);
                    state.fullscreen_output = wl_output;
                });
                if mapped.is_some() {
                    output.user_data().get_or_insert(FullscreenSurface::default).set(window.clone());
                }
                trace!("Fullscreening: {:?}", window);
            }
        }

        // The protocol demands us to always reply with a configure,
        // regardless of we fulfilled the request or not
        if surface.is_initial_configure_sent() {
            surface.send_configure();
        } else {
            // Will be sent during initial configure
        }
    }

    fn unfullscreen_request(&mut self, surface: ToplevelSurface) {
        // A client may cancel fullscreen before the first configure, or
        // before acknowledging the last one. Check the latest requested state.
        use xdg_decoration::zv1::server::zxdg_toplevel_decoration_v1::Mode;
        let (full, maximized, decorated) = surface.with_pending_state(|state| {
            (
                state.states.contains(xdg_toplevel::State::Fullscreen),
                state.states.contains(xdg_toplevel::State::Maximized),
                state.decoration_mode == Some(Mode::ServerSide),
            )
        });
        if !full {
            return;
        }
        let window = self.window_for_surface(surface.wl_surface());
        let target = window.clone().or_else(|| self.policy.unmapped(surface.wl_surface()));
        let area = target.as_ref().and_then(|w| self.window_area(w));
        let adjusted = window.as_ref().and_then(|w| {
            let saved = WorkAreaFrame::take(w);
            let area = area?;
            if let Some(frame) = &saved {
                if frame.maximized == maximized {
                    return Some(frame.adjusted(area).unwrap_or(frame.client));
                }
            }
            // Maximize can change while fullscreen. Never save the fullscreen
            // buffer as the floating restore size, or include an SSD twice.
            let header = if decorated { super::ssd::HEADER_BAR_HEIGHT } else { 0 };
            let min = snap::minimum(&surface);
            if maximized {
                if let Some(frame) = saved {
                    snap::restore_rect(w, Some((frame.client, snap::Target::Maximize)));
                }
                Some(snap::layout(area, snap::Target::Maximize, header, None, min))
            } else if saved.is_some() {
                let previous = snap::restore_rect(w, None);
                Some(snap::layout(area, snap::Target::Restore, header, previous, min))
            } else {
                // A window that started fullscreen has no previous size.
                // Let the client choose its ordinary size.
                None
            }
        });
        surface.with_pending_state(|state| {
            state.states.unset(xdg_toplevel::State::Fullscreen);
            state.bounds = area.map(|rect| rect.size);
            state.size = adjusted.map(|rect| rect.size).or_else(|| {
                if maximized { state.bounds } else { None }
            });
            state.fullscreen_output = None;
        });
        // The client may have released its wl_output, or unplugged the
        // monitor. Only clear a slot that still belongs to this surface.
        for output in self.space.outputs() {
            if let Some(slot) = output.user_data().get::<FullscreenSurface>() {
                if slot
                    .get()
                    .is_some_and(|w| w.wl_surface().as_deref() == Some(surface.wl_surface()))
                {
                    slot.clear();
                    self.backend_data.reset_buffers(output);
                }
            }
        }
        if let (Some(window), Some(rect)) = (window, adjusted.or(area)) {
            self.space.map_element(window, rect.loc, false);
        }
        if surface.is_initial_configure_sent() {
            surface.send_configure();
        }
    }

    fn maximize_request(&mut self, surface: ToplevelSurface) {
        // Fullscreen takes precedence. Remember maximize for restoration.
        if surface.with_pending_state(|state| {
            let full = state.states.contains(xdg_toplevel::State::Fullscreen);
            if full { state.states.set(xdg_toplevel::State::Maximized); }
            full
        }) {
            if surface.is_initial_configure_sent() { surface.send_configure(); }
            return;
        }
        let wl = surface.wl_surface();
        if let Some(window) = self
            .window_for_surface(wl)
            .or_else(|| self.policy.unmapped(wl))
        {
            if let Some(area) = self.window_area(&window) {
                let mapped = self.space.element_location(&window);
                if let Some(loc) = mapped {
                    let size = window.0.geometry().size;
                    with_states(wl, |states| {
                        if let Some(data) = states.data_map.get::<RefCell<SurfaceData>>() {
                            let mut data = data.borrow_mut();
                            data.snap_target = Some(snap::Target::Maximize);
                            data.geometry
                                .get_or_insert(smithay::utils::Rectangle::new(loc, size));
                        }
                    });
                }
                let header = window.geometry().size.h - window.0.geometry().size.h;
                let mut client_size = area.size;
                client_size.h = (client_size.h - header).max(1);
                surface.with_pending_state(|state| {
                    state.states.set(xdg_toplevel::State::Maximized);
                    state.size = Some(client_size);
                });
                if mapped.is_some() {
                    self.space.map_element(window, area.loc, true);
                }
            }
        }
        if surface.is_initial_configure_sent() {
            surface.send_configure();
        }
    }

    fn unmaximize_request(&mut self, surface: ToplevelSurface) {
        if surface.with_pending_state(|state| {
            let full = state.states.contains(xdg_toplevel::State::Fullscreen);
            if full { state.states.unset(xdg_toplevel::State::Maximized); }
            full
        }) {
            if surface.is_initial_configure_sent() { surface.send_configure(); }
            return;
        }
        let wl = surface.wl_surface();
        // A window can start maximized, with no saved free-floating geometry.
        if let Some(window) = self.window_for_surface(wl) {
            if window.maximized() && self.window_area(&window).is_some() {
                self.apply_snap(&window, "center");
                return;
            }
        }
        let previous = with_states(wl, |states| {
            let mut data = states.data_map.get::<RefCell<SurfaceData>>()?.borrow_mut();
            data.snap_target = None;
            data.geometry.take()
        });
        surface.with_pending_state(|state| {
            state.states.unset(xdg_toplevel::State::Maximized);
            state.size = previous.map(|rect| rect.size);
        });
        if let (Some(window), Some(rect)) = (self.window_for_surface(wl), previous) {
            let pos = self.window_area(&window).map_or(rect.loc, |area| {
                let mut outer = rect.size;
                outer.h += window.geometry().size.h - window.0.geometry().size.h;
                crate::policy::fit(rect.loc, outer, area)
            });
            self.space.map_element(window, pos, true);
        }
        if surface.is_initial_configure_sent() {
            surface.send_configure();
        }
    }

    fn grab(&mut self, surface: PopupSurface, seat: wl_seat::WlSeat, serial: Serial) {
        if crate::lock::active(){return;}
        let seat: Seat<AnvilState<BackendData>> = Seat::from_resource(&seat).unwrap();
        let kind = PopupKind::Xdg(surface);
        if let Some(root) = find_popup_root_surface(&kind).ok().and_then(|root| {
            self.space
                .elements()
                .find(|w| w.wl_surface().map(|s| *s == root).unwrap_or(false))
                .cloned()
                .map(KeyboardFocusTarget::from)
                .or_else(|| {
                    self.space
                        .outputs()
                        .find_map(|o| {
                            let map = layer_map_for_output(o);
                            map.layer_for_surface(&root, WindowSurfaceType::TOPLEVEL)
                                .cloned()
                        })
                        .map(KeyboardFocusTarget::LayerSurface)
                })
        }) {
            let ret = self.popups.grab_popup(root, kind, &seat, serial);

            if let Ok(mut grab) = ret {
                if let Some(keyboard) = seat.get_keyboard() {
                    if keyboard.is_grabbed()
                        && !(keyboard.has_grab(serial)
                            || keyboard.has_grab(grab.previous_serial().unwrap_or(serial)))
                    {
                        grab.ungrab(PopupUngrabStrategy::All);
                        return;
                    }
                    keyboard.set_focus(self, grab.current_grab(), serial);
                    keyboard.set_grab(self, PopupKeyboardGrab::new(&grab), serial);
                }
                if let Some(pointer) = seat.get_pointer() {
                    if pointer.is_grabbed()
                        && !(pointer.has_grab(serial)
                            || pointer
                                .has_grab(grab.previous_serial().unwrap_or_else(|| grab.serial())))
                    {
                        grab.ungrab(PopupUngrabStrategy::All);
                        return;
                    }
                    pointer.set_grab(self, PopupPointerGrab::new(&grab), serial, Focus::Keep);
                }
            }
        }
    }
}

impl<BackendData: Backend> AnvilState<BackendData> {
    // A compositor frame and a client-side grip share the same seat checks and
    // resize grab. The frame origin includes the caption but the XDG size must not.
    pub(super) fn resize_request_xdg(
        &mut self,
        surface: &ToplevelSurface,
        seat: &Seat<Self>,
        serial: Serial,
        edges: ResizeEdge,
    ) {
        if edges.is_empty() {
            return;
        }
        let wl = surface.wl_surface();
        let Some(window) = self.window_for_surface(wl) else {
            return;
        };
        let Some(initial_window_location) = self.space.element_location(&window) else {
            return;
        };
        let initial_window_size = window.0.geometry().size;
        let begin = || {
            with_states(wl, |states| {
                let Some(cell) = states.data_map.get::<RefCell<SurfaceData>>() else {
                    return false;
                };
                cell.borrow_mut().resize_state = ResizeState::Resizing(ResizeData {
                    edges,
                    initial_window_location,
                    initial_window_size,
                });
                true
            })
        };
        if let Some(touch) = seat.get_touch().filter(|t| t.has_grab(serial)) {
            let Some(start_data) = touch.grab_start_data() else {
                return;
            };
            if !start_data
                .focus
                .as_ref()
                .is_some_and(|(focus, _)| focus.same_client_as(&wl.id()))
                || !begin()
            {
                return;
            }
            let grab = TouchResizeSurfaceGrab {
                start_data,
                window,
                edges,
                initial_window_location,
                initial_window_size,
                last_window_size: initial_window_size,
            };
            touch.set_grab(self, grab, serial);
            return;
        }

        let Some(pointer) = seat.get_pointer().filter(|p| p.has_grab(serial)) else {
            return;
        };
        let Some(start_data) = pointer.grab_start_data() else {
            return;
        };
        if !start_data
            .focus
            .as_ref()
            .is_some_and(|(focus, _)| focus.same_client_as(&wl.id()))
            || !begin()
        {
            return;
        }
        let decorated = window.decoration_state().is_ssd;
        let grab = PointerResizeSurfaceGrab {
            start_data,
            window,
            edges,
            initial_window_location,
            initial_window_size,
            last_window_size: initial_window_size,
        };
        pointer.set_grab(self, grab, serial, Focus::Clear);
        if decorated {
            self.cursor_status = super::ssd::resize_cursor(edges);
        }
    }

    pub fn move_request_xdg(
        &mut self,
        surface: &ToplevelSurface,
        seat: &Seat<Self>,
        serial: Serial,
    ) {
        if let Some(touch) = seat.get_touch() {
            if touch.has_grab(serial) {
                let start_data = touch.grab_start_data().unwrap();

                // If the client disconnects after requesting a move
                // we can just ignore the request
                let Some(window) = self.window_for_surface(surface.wl_surface()) else {
                    return;
                };

                // If the focus was for a different surface, ignore the request.
                if start_data.focus.is_none()
                    || !start_data
                        .focus
                        .as_ref()
                        .unwrap()
                        .0
                        .same_client_as(&surface.wl_surface().id())
                {
                    return;
                }

                let Some(origin) = self.space.element_location(&window) else {
                    return;
                };
                let grab = TouchMoveSurfaceGrab {
                    start_data,
                    window,
                    drag: super::snap::MoveDrag::new(origin),
                };

                touch.set_grab(self, grab, serial);
                return;
            }
        }

        let pointer = seat.get_pointer().unwrap();

        // Check that this surface has a click grab.
        if !pointer.has_grab(serial) {
            return;
        }

        let start_data = pointer.grab_start_data().unwrap();

        // If the client disconnects after requesting a move
        // we can just ignore the request
        let Some(window) = self.window_for_surface(surface.wl_surface()) else {
            return;
        };

        // If the focus was for a different surface, ignore the request.
        if start_data.focus.is_none()
            || !start_data
                .focus
                .as_ref()
                .unwrap()
                .0
                .same_client_as(&surface.wl_surface().id())
        {
            return;
        }

        let Some(origin) = self.space.element_location(&window) else {
            return;
        };
        let grab = PointerMoveSurfaceGrab {
            start_data,
            window,
            drag: super::snap::MoveDrag::new(origin),
        };

        pointer.set_grab(self, grab, serial, Focus::Clear);
    }

    fn unconstrain_popup(&self, popup: &PopupSurface) {
        let Ok(root) = find_popup_root_surface(&PopupKind::Xdg(popup.clone())) else {
            return;
        };
        let Some(window) = self.window_for_surface(&root) else {
            return;
        };

        let mut outputs_for_window = self.space.outputs_for_element(&window);
        if outputs_for_window.is_empty() {
            return;
        }

        // Get a union of all outputs' geometries.
        let mut outputs_geo = self
            .space
            .output_geometry(&outputs_for_window.pop().unwrap())
            .unwrap();
        for output in outputs_for_window {
            outputs_geo = outputs_geo.merge(self.space.output_geometry(&output).unwrap());
        }

        let window_geo = self.space.element_geometry(&window).unwrap();

        // The target geometry for the positioner should be relative to its parent's geometry, so
        // we will compute that here.
        let mut target = outputs_geo;
        target.loc -= get_popup_toplevel_coords(&PopupKind::Xdg(popup.clone()));
        target.loc -= window_geo.loc;

        popup.with_pending_state(|state| {
            state.geometry = state.positioner.get_unconstrained_geometry(target);
        });
    }
}

// Run after Window::on_commit, when the geometry reflects the newly attached buffer.
// A terminal can quantize its size to a grid that differs from the configure request.
pub(super) fn handle_toplevel_commit(
    space: &mut Space<WindowElement>,
    window: &WindowElement,
    surface: &WlSurface,
) {
    let Some(current) = space.element_location(window) else {
        return;
    };
    let resize = with_states(surface, |states| {
        let cell = states.data_map.get::<RefCell<SurfaceData>>()?;
        match cell.borrow().resize_state {
            ResizeState::Resizing(resize)
            | ResizeState::WaitingForFinalAck(resize, _)
            | ResizeState::WaitingForCommit(resize) => Some(resize),
            ResizeState::NotResizing => None,
        }
    });
    if let Some(resize) = resize {
        let next = resize.anchored_location(current, window.0.geometry().size);
        if next != current {
            space.map_element(window.clone(), next, false);
        }
    }
}
