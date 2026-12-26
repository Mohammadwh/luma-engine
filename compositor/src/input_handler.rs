use std::convert::TryInto;

use crate::{focus::PointerFocusTarget, shell::FullscreenSurface, AnvilState};

#[cfg(feature = "udev")]
use crate::udev::UdevData;
#[cfg(feature = "udev")]
use smithay::backend::renderer::DebugFlags;

use smithay::{
    backend::input::{
        self, Axis, AxisSource, Event, InputBackend, InputEvent, KeyState, KeyboardKeyEvent,
        PointerAxisEvent, PointerButtonEvent, PointerMotionEvent,
    },
    desktop::{layer_map_for_output, WindowSurfaceType},
    input::{
        keyboard::{keysyms as xkb, FilterResult, Keysym, ModifiersState},
        pointer::{AxisFrame, ButtonEvent, MotionEvent},
    },
    output::Scale,
    reexports::{
        wayland_protocols::xdg::decoration::zv1::server::zxdg_toplevel_decoration_v1,
        wayland_server::protocol::wl_pointer,
    },
    utils::{Logical, Point, Rectangle, Serial, Transform, SERIAL_COUNTER as SCOUNTER},
    wayland::{
        input_method::InputMethodSeat, keyboard_shortcuts_inhibit::KeyboardShortcutsInhibitorSeat,
        seat::WaylandFocus, shell::wlr_layer::Layer as WlrLayer,
    },
};

use smithay::backend::input::AbsolutePositionEvent;

#[cfg(any(feature = "winit", feature = "x11"))]
use smithay::output::Output;
use tracing::{debug, error, info};

use crate::state::Backend;
use crate::shell::snap::SnapChoice;
#[cfg(feature = "udev")]
use smithay::{
    backend::{
        input::{
            Device, DeviceCapability, GestureBeginEvent, GestureEndEvent,
            GesturePinchUpdateEvent as _, GestureSwipeUpdateEvent as _,
            ProximityState, TabletToolButtonEvent, TabletToolEvent, TabletToolProximityEvent,
            TabletToolTipEvent, TabletToolTipState, TouchEvent,
        },
        session::Session,
    },
    input::{
        pointer::{
            GestureHoldBeginEvent, GestureHoldEndEvent, GesturePinchBeginEvent,
            GesturePinchEndEvent, GesturePinchUpdateEvent, GestureSwipeBeginEvent,
            GestureSwipeEndEvent, GestureSwipeUpdateEvent, RelativeMotionEvent,
        },
        touch::{DownEvent, UpEvent},
    },
    reexports::wayland_server::DisplayHandle,
    wayland::{
        pointer_constraints::{with_pointer_constraint, PointerConstraint},
        tablet_manager::{TabletDescriptor, TabletSeatTrait},
    },
};

// A modifier-only shortcut fires on release. This leaves Super+Space,
// Super+letter and Alt+Shift+Tab available to their usual handlers.
#[derive(Debug, Default, PartialEq, Eq, Clone, Copy)]
pub(crate) enum ModifierTaps {
    #[default]
    Idle,
    Start,
    Layout,
}

impl ModifierTaps {
    fn update(&mut self, sym: Keysym, mods: ModifiersState, state: KeyState) -> Self {
        let start = matches!(sym, Keysym::Super_L | Keysym::Super_R);
        let alt_shift = matches!(
            sym,
            Keysym::Alt_L
                | Keysym::Alt_R
                | Keysym::Shift_L
                | Keysym::Shift_R
                | Keysym::Meta_L
                | Keysym::Meta_R
        );
        if state == KeyState::Pressed {
            *self = if start && !mods.shift && !mods.alt && !mods.ctrl {
                Self::Start
            } else if alt_shift && mods.alt && mods.shift && !mods.ctrl && !mods.logo {
                Self::Layout
            } else {
                Self::Idle
            };
        } else {
            match std::mem::take(self) {
                Self::Start if start => return Self::Start,
                Self::Layout if alt_shift => return Self::Layout,
                _ => (),
            }
        }
        Self::Idle
    }
}

// Crossing a lock boundary cancels the previous client's buttons. Never
// deliver the matching physical release to a client on the other side.
fn track_button(buttons: &mut Vec<u32>, button: u32, state: input::ButtonState) -> bool {
    match (buttons.iter().position(|b| *b == button), state) {
        (None, input::ButtonState::Pressed) => buttons.push(button),
        (Some(index), input::ButtonState::Released) => { buttons.swap_remove(index); }
        _ => return false,
    }
    true
}

impl<BackendData: Backend> AnvilState<BackendData> {
    fn process_common_key_action(&mut self, action: KeyAction) {
        match action {
            KeyAction::None => (),
            KeyAction::Lock => {
                self.peek(false);
                self.start_locker();
            }
            KeyAction::MoveDisplay(right) => self.move_to_display(right),
            KeyAction::Peek => self.peek(true),
            KeyAction::Zoom(delta) => {
                self.policy.zoom = (i16::from(self.policy.zoom) + i16::from(delta)).clamp(0, 12) as u8;
                for out in self.space.outputs() { self.backend_data.reset_buffers(out); }
            }
            KeyAction::Panel(p) => self.panel_action = Some(p),
            KeyAction::Desk(n) => {
                self.finish_switcher(false);
                self.switch_desk(n);
            }
            KeyAction::Neighbor(right) => {
                self.finish_switcher(false);
                let current = self.desk_number();
                self.switch_desk(if right { current + 1 } else { current - 1 });
            }
            KeyAction::DeskLane(on) => self.focus_desktop_cards(on),
            KeyAction::Close => self.close_window(),
            KeyAction::Minimize => self.minimize_group(false),
            KeyAction::RestoreAll => self.restore_group(),
            KeyAction::KeepActive => self.minimize_group(true),
            KeyAction::DeskChange(new) => self.change_workspace(new),
            KeyAction::RotateTasks => self.cycle_window(),
            KeyAction::Cycle(reverse) => self.step_switcher(reverse),
            KeyAction::Overview => self.toggle_overview(),
            KeyAction::ShowDesktop => self.toggle_desktop(),
            KeyAction::Files => self.open_luma("files"),
            KeyAction::Photos => self.open_luma("photos"),
            KeyAction::Settings => self.open_luma("settings"),
            KeyAction::Snap(side) => self.snap_window(side),

            KeyAction::Screenshot => self.request_screenshot(),
            KeyAction::Snip => self.request_region(),
            KeyAction::Terminal => self.open_luma("terminal"),

            KeyAction::TogglePreview => {
                self.show_window_preview = !self.show_window_preview;
            }

            KeyAction::ToggleDecorations => {
                for element in self.space.elements() {
                    #[allow(irrefutable_let_patterns)]
                    if let Some(toplevel) = element.0.toplevel() {
                        let mode_changed = toplevel.with_pending_state(|state| {
                            if let Some(current_mode) = state.decoration_mode {
                                let new_mode = if current_mode
                                    == zxdg_toplevel_decoration_v1::Mode::ClientSide
                                {
                                    zxdg_toplevel_decoration_v1::Mode::ServerSide
                                } else {
                                    zxdg_toplevel_decoration_v1::Mode::ClientSide
                                };
                                state.decoration_mode = Some(new_mode);
                                true
                            } else {
                                false
                            }
                        });

                        if mode_changed && toplevel.is_initial_configure_sent() {
                            toplevel.send_pending_configure();
                        }
                    }
                }
            }

            _ => unreachable!(
                "Common key action handler encountered backend specific action {:?}",
                action
            ),
        }
    }

    fn keyboard_key_to_action<B: InputBackend>(&mut self, evt: B::KeyboardKeyEvent) -> KeyAction {
        let keycode = evt.key_code();
        let state = evt.state();

        let serial = SCOUNTER.next_serial();
        let time = Event::time_msec(&evt);
        // Match releases by physical key even when the active group changed.
        let suppressed = state == KeyState::Released && self.suppressed_keys.contains(&keycode);
        if suppressed {
            self.suppressed_keys.retain(|key| *key != keycode);
        }
        let keyboard = self.seat.get_keyboard().unwrap();

        // Never forward early typing to the app behind the starting locker.
        if self.lock_starting() && !crate::lock::active() {
            keyboard.input_intercept(self, keycode, state, |_,_,_| ());
            return KeyAction::None;
        }
        if crate::lock::active() {
            self.lock_focus();
            let mut change_layout = false;
            keyboard.input(self, keycode, state, serial, time, |data, modifiers, handle| {
                // Use the ordinary tap detector, but never dispatch desktop
                // shortcuts, inhibit requests or debug output for passwords.
                change_layout = data.taps.update(handle.modified_sym(), *modifiers, state)
                    == ModifierTaps::Layout;
                FilterResult::<()>::Forward
            });
            if change_layout {
                keyboard.with_xkb_state(self, |mut xkb| xkb.cycle_next_layout());
            }
            return KeyAction::None;
        }
        let exclusive = self.focus_exclusive_layer(serial);

        let inhibited = keyboard
            .current_focus()
            .and_then(|focus| {
                let surface = focus.wl_surface()?;
                self.seat.keyboard_shortcuts_inhibitor_for_surface(&surface)
            })
            .map(|inhibitor| inhibitor.is_active())
            .unwrap_or(false);

        let switching = self.switcher_active();
        let mut picking = self.snap_picker_active();
        if picking && (inhibited || exclusive || switching) {
            self.clear_snap_preview();
            picking = false;
        }
        let mut stop_peek = false;
        let mut snap_commit = None;
        let mut tap = ModifierTaps::Idle;
        let mut commit = None;
        let mut close_selection = false;
        let action = keyboard
            .input(
                self,
                keycode,
                state,
                serial,
                time,
                |data, modifiers, handle| {
                    let keysym = handle.modified_sym();

                    debug!(
                        ?state,
                        mods = ?modifiers,
                        keysym = ::xkbcommon::xkb::keysym_get_name(keysym),
                        "keysym"
                    );

                    if state==KeyState::Pressed && modifiers.logo && !modifiers.alt && !modifiers.ctrl && !modifiers.shift
                        && handle.raw_latin_sym_or_raw_current_sym()==Some(Keysym::l) {
                        data.taps=ModifierTaps::Idle;
                        data.suppressed_keys.push(keycode);
                        return FilterResult::Intercept(KeyAction::Lock);
                    }
                    if data.policy.peeking && state == KeyState::Released &&
                        (!modifiers.logo || handle.raw_latin_sym_or_raw_current_sym() == Some(Keysym::comma)) {
                        stop_peek = true;
                    }
                    if switching || inhibited || picking {
                        data.taps = ModifierTaps::Idle;
                    } else {
                        tap = data.taps.update(keysym, *modifiers, state);
                    }
                    // Let the original client see Alt-up before changing focus.
                    if switching
                        && !data.policy.overview
                        && state == KeyState::Released
                        && !modifiers.alt
                        && !modifiers.iso_level3_shift
                    {
                        commit = Some(true);
                    }

                    if state == KeyState::Pressed && !inhibited {
                        if data.suppressed_keys.contains(&keycode) {
                            return FilterResult::Intercept(KeyAction::None);
                        }
                        let action = if picking {
                            let raw = handle.raw_latin_sym_or_raw_current_sym().unwrap_or(keysym).raw();
                            match keysym {
                                Keysym::Escape | Keysym::Return | Keysym::KP_Enter | Keysym::space => {
                                    snap_commit = Some(match keysym {
                                        Keysym::Escape => SnapChoice::Dismiss,
                                        Keysym::space => SnapChoice::Space,
                                        _ if modifiers.shift => SnapChoice::Fill,
                                        _ => SnapChoice::Place,
                                    });
                                    Some(KeyAction::None)
                                }
                                _ if (xkb::KEY_0..=xkb::KEY_9).contains(&raw)
                                    && !modifiers.ctrl && !modifiers.alt => {
                                    data.snap_digit((raw - xkb::KEY_0) as usize);
                                    Some(KeyAction::None)
                                }
                                Keysym::Tab
                                | Keysym::ISO_Left_Tab
                                | Keysym::Left
                                | Keysym::Right
                                | Keysym::Up
                                | Keysym::Down => {
                                    let reverse = matches!(keysym, Keysym::Left | Keysym::Up)
                                        || (modifiers.shift
                                            && matches!(
                                                keysym,
                                                Keysym::Tab | Keysym::ISO_Left_Tab
                                            ));
                                    data.step_snap_picker(reverse);
                                    Some(KeyAction::None)
                                }
                                Keysym::Shift_L
                                | Keysym::Shift_R
                                | Keysym::Alt_L
                                | Keysym::Alt_R
                                | Keysym::Control_L
                                | Keysym::Control_R
                                | Keysym::Super_L
                                | Keysym::Super_R => None,
                                _ => {
                                    let other = binding_for_key(
                                        *modifiers,
                                        handle,
                                        &data.input_preferences,
                                    );
                                    if !matches!(other, Some(KeyAction::Media(_, _))) {
                                        snap_commit = Some(SnapChoice::Dismiss);
                                    }
                                    match other {
                                        Some(KeyAction::Snap("layouts")) | None => {
                                            Some(KeyAction::None)
                                        }
                                        action => action,
                                    }
                                }
                            }
                        } else if switching {
                            let raw = handle
                                .raw_latin_sym_or_raw_current_sym()
                                .unwrap_or(keysym)
                                .raw();
                            match keysym {
                                Keysym::Escape | Keysym::Return | Keysym::KP_Enter => {
                                    commit = Some(keysym != Keysym::Escape);
                                    Some(KeyAction::None)
                                }
                                Keysym::Left | Keysym::Right
                                    if modifiers.logo && modifiers.ctrl =>
                                {
                                    Some(KeyAction::Neighbor(keysym == Keysym::Right))
                                }
                                Keysym::Delete | Keysym::F4 if !data.policy.overview => {
                                    close_selection = true;
                                    Some(KeyAction::None)
                                }
                                Keysym::Down | Keysym::Up if data.policy.overview => {
                                    Some(KeyAction::DeskLane(keysym == Keysym::Down))
                                }
                                _ if data.policy.overview
                                    && (xkb::KEY_1..=xkb::KEY_9).contains(&raw) =>
                                {
                                    Some(KeyAction::Desk((raw - xkb::KEY_1 + 1) as u8))
                                }
                                Keysym::Left | Keysym::Up => Some(KeyAction::Cycle(true)),
                                Keysym::Right | Keysym::Down => Some(KeyAction::Cycle(false)),
                                _ if data.policy.overview
                                    && modifiers.logo
                                    && (keysym == Keysym::Tab
                                        || matches!(
                                            data.input_preferences.letter(*modifiers, raw),
                                            Some(KeyAction::Overview)
                                        )) =>
                                {
                                    commit = Some(false);
                                    Some(KeyAction::None)
                                }
                                Keysym::Tab | Keysym::ISO_Left_Tab => {
                                    Some(KeyAction::Cycle(modifiers.shift))
                                }
                                Keysym::Shift_L
                                | Keysym::Shift_R
                                | Keysym::Alt_L
                                | Keysym::Alt_R => None,
                                Keysym::Print => Some(KeyAction::Screenshot),
                                _ => Some(KeyAction::None),
                            }
                        } else {
                            binding_for_key(*modifiers, handle, &data.input_preferences).filter(
                                |action| {
                                    !exclusive
                                        || matches!(
                                            action,
                                            KeyAction::VtSwitch(_)
                                                | KeyAction::Panel(
                                                    _
                                                )
                                                | KeyAction::Screenshot
                                                | KeyAction::Snip
                                                | KeyAction::Media(_, _)
                                        )
                                },
                            )
                        };
                        if let Some(action) = action {
                            data.suppressed_keys.push(keycode);
                            FilterResult::Intercept(action)
                        } else {
                            FilterResult::Forward
                        }
                    } else if suppressed {
                        FilterResult::Intercept(KeyAction::None)
                    } else {
                        FilterResult::Forward
                    }
                },
            )
            .unwrap_or(KeyAction::None);
        if stop_peek { self.peek(false); }
        // A placement may focus a client. Never re-enter the keyboard lock.
        if let Some(commit) = snap_commit {
            self.finish_snap_picker(commit);
        }
        if close_selection {
            self.close_switcher_selection();
        }
        if let Some(commit) = commit {
            self.finish_switcher(commit);
        }
        match tap {
            ModifierTaps::Start => return KeyAction::Panel(b'L'),
            ModifierTaps::Layout => {
                keyboard.with_xkb_state(self, |mut xkb| xkb.cycle_next_layout())
            }
            ModifierTaps::Idle => (),
        }
        action
    }

    fn on_pointer_button<B: InputBackend>(&mut self, evt: B::PointerButtonEvent) {
        let serial = SCOUNTER.next_serial();
        let button = evt.button_code();

        let state = wl_pointer::ButtonState::from(evt.state());

        self.taps = ModifierTaps::Idle;
        if state == wl_pointer::ButtonState::Released && self.swallowed_button == Some(button) {
            self.swallowed_button = None;
            return;
        }
        if wl_pointer::ButtonState::Pressed == state {
            if self.hover_snap_picker(self.pointer.current_location()) {
                self.swallowed_button = Some(button);
                let shift = self.seat.get_keyboard().is_some_and(|k| k.modifier_state().shift);
                self.finish_snap_picker(match button {
                    0x110 if shift => SnapChoice::Fill,
                    0x110 => SnapChoice::Place,
                    _ => SnapChoice::Dismiss,
                });
                return;
            }
            if self.switcher_active() && !self.pointer.is_grabbed() {
                self.swallowed_button = Some(button);
                self.pick_switcher(button);
                return;
            }
            let location = self.pointer.current_location();
            // The last motion may have gone to a surface that was hidden or
            // replaced under a stationary pointer. Retarget before dispatching
            // a new click, never in the middle of a grab or pointer lock.
            let pointer = self.pointer.clone();
            if !pointer.is_grabbed() {
                let current = pointer.current_focus();
                let under = self.surface_under(location);
                if current.as_ref() != under.as_ref().map(|(surface, _)| surface) {
                    let constrained = current
                        .as_ref()
                        .and_then(|target| target.wl_surface())
                        .is_some_and(|surface| {
                            with_pointer_constraint(&surface, &pointer, |constraint| {
                                constraint.is_some_and(|c| c.is_active())
                            })
                        });
                    if !constrained {
                        pointer.motion(
                            self,
                            under,
                            &MotionEvent {
                                location,
                                serial,
                                time: evt.time_msec(),
                            },
                        );
                        pointer.frame(self);
                    }
                }
            }
            self.update_keyboard_focus(location, serial);
        };
        if !track_button(&mut self.pointer_buttons, button, evt.state()) { return; }
        let pointer = self.pointer.clone();
        pointer.button(
            self,
            &ButtonEvent {
                button,
                state: state.try_into().unwrap(),
                serial,
                time: evt.time_msec(),
            },
        );
        pointer.frame(self);
    }

    // Entering an application can give it focus. Do not follow synthetic
    // pointer warps, layer-shell popups, drag grabs or the task switcher.
    fn follow_pointer_focus(
        &mut self,
        location: Point<f64, Logical>,
        under: &Option<(PointerFocusTarget, Point<f64, Logical>)>,
        serial: Serial,
    ) {
        if !self.input_preferences.follow_pointer
            || self.pointer.is_grabbed()
            || self.dnd_icon.is_some()
            || self.switcher_active()
        {
            return;
        }
        let Some((target, _)) = under else { return };
        if self.pointer.current_focus().as_ref() == Some(target) {
            return;
        }
        let Some(keyboard) = self.seat.get_keyboard() else {
            return;
        };
        if keyboard.is_grabbed() {
            return;
        }
        let Some((window, loc)) = self.space.element_under(location) else {
            return;
        };
        // The pointer hit test must agree with the window hit test. This keeps
        // the taskbar, desktop and non-interactive overlays from raising a
        // covered window, including when two outputs are in use.
        let main = window.surface_under(
            location - loc.to_f64(),
            WindowSurfaceType::ALL & !WindowSurfaceType::POPUP,
        );
        if main.as_ref().map(|(surface, _)| surface) != Some(target) {
            return;
        }
        match keyboard.current_focus() {
            None => (),
            Some(crate::focus::KeyboardFocusTarget::Window(active)) if active != window.0 => (),
            _ => return,
        }
        self.update_keyboard_focus(location, serial);
    }

    fn update_keyboard_focus(&mut self, location: Point<f64, Logical>, serial: Serial) {
        let keyboard = self.seat.get_keyboard().unwrap();
        let touch = self.seat.get_touch();
        let input_method = self.seat.input_method();
        // change the keyboard focus unless the pointer or keyboard is grabbed
        // We test for any matching surface type here but always use the root
        // (in case of a window the toplevel) surface for the focus.
        // So for example if a user clicks on a subsurface or popup the toplevel
        // will receive the keyboard focus. Directly assigning the focus to the
        // matching surface leads to issues with clients dismissing popups and
        // subsurface menus (for example firefox-wayland).
        // see here for a discussion about that issue:
        // https://gitlab.freedesktop.org/wayland/wayland/-/issues/294
        if !self.pointer.is_grabbed()
            && (!keyboard.is_grabbed() || input_method.keyboard_grabbed())
            && !touch.map(|touch| touch.is_grabbed()).unwrap_or(false)
        {
            let output = self.space.output_under(location).next().cloned();
            if let Some(output) = output.as_ref() {
                let output_geo = self.space.output_geometry(output).unwrap();
                {
                    let layers = layer_map_for_output(output);
                    if let Some(layer) =
                        layers.layer_under(WlrLayer::Overlay, location - output_geo.loc.to_f64())
                    {
                        if layer.can_receive_keyboard_focus() {
                            keyboard.set_focus(self, Some(layer.clone().into()), serial);
                        }
                        return;
                    }
                }
                if let Some(window) = output
                    .user_data()
                    .get::<FullscreenSurface>()
                    .and_then(|f| f.get())
                {
                    if let Some((_, _)) = window
                        .surface_under(location - output_geo.loc.to_f64(), WindowSurfaceType::ALL)
                    {
                        #[cfg(feature = "xwayland")]
                        if let (Some(wm), Some(surface)) =
                            (self.xwm.as_mut(), window.0.x11_surface())
                        {
                            let _ = wm.raise_window(surface);
                        }
                        keyboard.set_focus(self, Some(window.into()), serial);
                        return;
                    }
                    return; // Never pass clicks through a fullscreen input hole.
                }

                let layers = layer_map_for_output(output);
                if let Some(layer) =
                    layers.layer_under(WlrLayer::Top, location - output_geo.loc.to_f64())
                {
                    if layer.can_receive_keyboard_focus() {
                        if let Some((_, _)) = layer.surface_under(
                            location
                                - output_geo.loc.to_f64()
                                - layers.layer_geometry(layer).unwrap().loc.to_f64(),
                            WindowSurfaceType::ALL,
                        ) {
                            keyboard.set_focus(self, Some(layer.clone().into()), serial);
                            return;
                        }
                    }
                }
            }

            if let Some((window, _)) = self
                .space
                .element_under(location)
                .map(|(w, p)| (w.clone(), p))
            {
                #[cfg(feature = "xwayland")]
                if window
                    .0
                    .x11_surface()
                    .is_some_and(|w| w.is_override_redirect() || w.window_type() == Some(smithay::xwayland::xwm::WmWindowType::Notification))
                {
                    // Menus and tooltips must not steal the task's keyboard focus.
                    return;
                }
                self.space.raise_element(&window, true);
                #[cfg(feature = "xwayland")]
                if let (Some(wm), Some(surface)) = (self.xwm.as_mut(), window.0.x11_surface()) {
                    let _ = wm.raise_window(surface);
                }
                keyboard.set_focus(self, Some(window.into()), serial);
                return;
            }

            if let Some(output) = output.as_ref() {
                let output_geo = self.space.output_geometry(output).unwrap();
                let layers = layer_map_for_output(output);
                if let Some(layer) = layers
                    .layer_under(WlrLayer::Bottom, location - output_geo.loc.to_f64())
                    .or_else(|| {
                        layers.layer_under(WlrLayer::Background, location - output_geo.loc.to_f64())
                    })
                {
                    if layer.can_receive_keyboard_focus() {
                        if let Some((_, _)) = layer.surface_under(
                            location
                                - output_geo.loc.to_f64()
                                - layers.layer_geometry(layer).unwrap().loc.to_f64(),
                            WindowSurfaceType::ALL,
                        ) {
                            keyboard.set_focus(self, Some(layer.clone().into()), serial);
                        }
                    }
                }
            };
        }
    }

    pub(crate) fn refresh_drag_target(&mut self) {
        // The first event enters a new target. GTK negotiates its action on
        // motion inside the target, which normally needs another mouse move.
        self.drag_motion();
        self.drag_motion();
    }

    pub(crate) fn drag_motion(&mut self) {
        let pointer = self.pointer.clone();
        let location = pointer.current_location();
        let under = self.surface_under(location);
        pointer.motion(
            self,
            under,
            &MotionEvent {
                location,
                serial: SCOUNTER.next_serial(),
                time: self.clock.now().as_millis(),
            },
        );
        pointer.frame(self);
    }

    pub fn surface_under(
        &self,
        pos: Point<f64, Logical>,
    ) -> Option<(PointerFocusTarget, Point<f64, Logical>)> {
        let output = self.space.outputs().find(|o| {
            let geometry = self.space.output_geometry(o).unwrap();
            geometry.contains(pos.to_i32_round())
        })?;
        let output_geo = self.space.output_geometry(output).unwrap();
        let layers = layer_map_for_output(output);

        let mut under = None;
        if let Some(layer) = layers.layer_under(WlrLayer::Overlay, pos - output_geo.loc.to_f64()) {
            let loc = output_geo.loc + layers.layer_geometry(layer)?.loc;
            if let Some((surface, offset)) =
                layer.surface_under(pos - loc.to_f64(), WindowSurfaceType::ALL)
            {
                return Some((PointerFocusTarget::from(surface), (loc + offset).to_f64()));
            }
        }
        if let Some(window) = output.user_data().get::<FullscreenSurface>().and_then(FullscreenSurface::get) {
            return window.surface_under(pos-output_geo.loc.to_f64(), WindowSurfaceType::ALL)
                .map(|(surface,loc)|(surface,(loc+output_geo.loc).to_f64()));
        } else if let Some(focus) = layers
            .layer_under(WlrLayer::Top, pos - output_geo.loc.to_f64())
            .and_then(|layer| {
                let layer_loc = layers.layer_geometry(layer).unwrap().loc;
                layer
                    .surface_under(
                        pos - output_geo.loc.to_f64() - layer_loc.to_f64(),
                        WindowSurfaceType::ALL,
                    )
                    .map(|(surface, loc)| {
                        (
                            PointerFocusTarget::from(surface),
                            loc + layer_loc + output_geo.loc,
                        )
                    })
            })
        {
            under = Some(focus)
        } else if let Some(focus) = self.space.element_under(pos).and_then(|(window, loc)| {
            window
                .surface_under(pos - loc.to_f64(), WindowSurfaceType::ALL)
                .map(|(surface, surf_loc)| (surface, surf_loc + loc))
        }) {
            under = Some(focus);
        } else if let Some(focus) = layers
            .layer_under(WlrLayer::Bottom, pos - output_geo.loc.to_f64())
            .or_else(|| layers.layer_under(WlrLayer::Background, pos - output_geo.loc.to_f64()))
            .and_then(|layer| {
                let layer_loc = layers.layer_geometry(layer).unwrap().loc;
                layer
                    .surface_under(
                        pos - output_geo.loc.to_f64() - layer_loc.to_f64(),
                        WindowSurfaceType::ALL,
                    )
                    .map(|(surface, loc)| {
                        (
                            PointerFocusTarget::from(surface),
                            loc + layer_loc + output_geo.loc,
                        )
                    })
            })
        {
            under = Some(focus)
        };
        under.map(|(s, l)| (s, l.to_f64()))
    }

    fn on_pointer_axis<B: InputBackend>(&mut self, evt: B::PointerAxisEvent) {
        if !crate::lock::active() && self.snap_picker_active() {
            let amount = evt.amount_v120(input::Axis::Vertical).unwrap_or_else(||
                evt.amount(input::Axis::Vertical).unwrap_or(0.0));
            if amount != 0.0 {
                self.step_snap_picker(amount < 0.0);
            }
            return;
        }
        self.taps = ModifierTaps::Idle;
        let horizontal_amount = evt.amount(input::Axis::Horizontal).unwrap_or_else(|| {
            evt.amount_v120(input::Axis::Horizontal).unwrap_or(0.0) * 15.0 / 120.
        });
        let vertical_amount = evt
            .amount(input::Axis::Vertical)
            .unwrap_or_else(|| evt.amount_v120(input::Axis::Vertical).unwrap_or(0.0) * 15.0 / 120.);
        let horizontal_amount_discrete = evt.amount_v120(input::Axis::Horizontal);
        let vertical_amount_discrete = evt.amount_v120(input::Axis::Vertical);
        if !crate::lock::active() && self.switcher_active() && !self.pointer.is_grabbed() {
            let amount = if vertical_amount.abs() >= horizontal_amount.abs() {
                vertical_amount
            } else {
                horizontal_amount
            };
            self.switcher_scroll(amount);
            return;
        }

        {
            let mut frame = AxisFrame::new(evt.time_msec()).source(evt.source());
            if horizontal_amount != 0.0 {
                frame = frame
                    .relative_direction(Axis::Horizontal, evt.relative_direction(Axis::Horizontal));
                frame = frame.value(Axis::Horizontal, horizontal_amount);
                if let Some(discrete) = horizontal_amount_discrete {
                    frame = frame.v120(Axis::Horizontal, discrete as i32);
                }
            }
            if vertical_amount != 0.0 {
                frame = frame
                    .relative_direction(Axis::Vertical, evt.relative_direction(Axis::Vertical));
                frame = frame.value(Axis::Vertical, vertical_amount);
                if let Some(discrete) = vertical_amount_discrete {
                    frame = frame.v120(Axis::Vertical, discrete as i32);
                }
            }
            if evt.source() == AxisSource::Finger {
                if evt.amount(Axis::Horizontal) == Some(0.0) {
                    frame = frame.stop(Axis::Horizontal);
                }
                if evt.amount(Axis::Vertical) == Some(0.0) {
                    frame = frame.stop(Axis::Vertical);
                }
            }
            let pointer = self.pointer.clone();
            pointer.axis(self, frame);
            pointer.frame(self);
        }
    }
}

#[cfg(any(feature = "winit", feature = "x11"))]
impl<BackendData: Backend> AnvilState<BackendData> {
    pub fn process_input_event_windowed<B: InputBackend>(
        &mut self,
        event: InputEvent<B>,
        output_name: &str,
    ) {
        if (crate::lock::active() || self.lock_starting()) && !matches!(&event, InputEvent::Keyboard { .. }) {
            return self.lock_pointer_event(event, Some(output_name));
        }
        match event {
            InputEvent::Keyboard { event } => match self.keyboard_key_to_action::<B>(event) {
                KeyAction::ScaleUp => {
                    let output = self
                        .space
                        .outputs()
                        .find(|o| o.name() == output_name)
                        .unwrap()
                        .clone();

                    let current_scale = output.current_scale().fractional_scale();
                    let new_scale = current_scale + 0.25;
                    output.change_current_state(
                        None,
                        None,
                        Some(Scale::Fractional(new_scale)),
                        None,
                    );

                    crate::shell::fixup_positions(&mut self.space, self.pointer.current_location());
                    self.backend_data.reset_buffers(&output);
                }

                KeyAction::ScaleDown => {
                    let output = self
                        .space
                        .outputs()
                        .find(|o| o.name() == output_name)
                        .unwrap()
                        .clone();

                    let current_scale = output.current_scale().fractional_scale();
                    let new_scale = f64::max(1.0, current_scale - 0.25);
                    output.change_current_state(
                        None,
                        None,
                        Some(Scale::Fractional(new_scale)),
                        None,
                    );

                    crate::shell::fixup_positions(&mut self.space, self.pointer.current_location());
                    self.backend_data.reset_buffers(&output);
                }

                KeyAction::RotateOutput => {
                    let output = self
                        .space
                        .outputs()
                        .find(|o| o.name() == output_name)
                        .unwrap()
                        .clone();

                    let current_transform = output.current_transform();
                    let new_transform = match current_transform {
                        Transform::Normal => Transform::_90,
                        Transform::_90 => Transform::_180,
                        Transform::_180 => Transform::_270,
                        Transform::_270 => Transform::Flipped,
                        Transform::Flipped => Transform::Flipped90,
                        Transform::Flipped90 => Transform::Flipped180,
                        Transform::Flipped180 => Transform::Flipped270,
                        Transform::Flipped270 => Transform::Normal,
                    };
                    tracing::info!(?current_transform, ?new_transform, output = ?output.name(), "changing output transform");
                    output.change_current_state(None, Some(new_transform), None, None);
                    crate::shell::fixup_positions(&mut self.space, self.pointer.current_location());
                    self.backend_data.reset_buffers(&output);
                }

                action => match action {
                    KeyAction::None
                    | KeyAction::Screenshot
                    | KeyAction::Snip
                    | KeyAction::Terminal
                    | KeyAction::TogglePreview
                    | KeyAction::Close
                    | KeyAction::Cycle(_)
                    | KeyAction::Neighbor(_)
                    | KeyAction::DeskLane(_)
                    | KeyAction::Overview
                    | KeyAction::ShowDesktop
                    | KeyAction::Minimize
                    | KeyAction::Panel(_)
                    | KeyAction::Lock
                    | KeyAction::RestoreAll
                    | KeyAction::KeepActive
                    | KeyAction::MoveDisplay(_)
                    | KeyAction::Peek
                    | KeyAction::Zoom(_)
                    | KeyAction::DeskChange(_)
                    | KeyAction::RotateTasks
                    | KeyAction::Desk(_)
                    | KeyAction::Files
                    | KeyAction::Photos
                    | KeyAction::Settings
                    | KeyAction::Snap(_)
                    | KeyAction::ToggleDecorations => self.process_common_key_action(action),

                    _ => tracing::warn!(
                        ?action,
                        output_name,
                        "Key action unsupported on on output backend.",
                    ),
                },
            },

            InputEvent::PointerMotionAbsolute { event } => {
                let output = self
                    .space
                    .outputs()
                    .find(|o| o.name() == output_name)
                    .unwrap()
                    .clone();
                self.on_pointer_move_absolute_windowed::<B>(event, &output)
            }
            InputEvent::PointerButton { event } => self.on_pointer_button::<B>(event),
            InputEvent::PointerAxis { event } => self.on_pointer_axis::<B>(event),
            _ => (), // other events are not handled in anvil (yet)
        }
    }

    fn on_pointer_move_absolute_windowed<B: InputBackend>(
        &mut self,
        evt: B::PointerMotionAbsoluteEvent,
        output: &Output,
    ) {
        let output_geo = self.space.output_geometry(output).unwrap();

        let pos = clamp_to_output(
            evt.position_transformed(output_geo.size) + output_geo.loc.to_f64(),
            output_geo,
        );
        let serial = SCOUNTER.next_serial();

        let pointer = self.pointer.clone();
        let under = if self.hover_snap_picker(pos) {
            None
        } else {
            self.surface_under(pos)
        };
        self.follow_pointer_focus(pos, &under, serial);
        pointer.motion(
            self,
            under,
            &MotionEvent {
                location: pos,
                serial,
                time: evt.time_msec(),
            },
        );
        pointer.frame(self);
    }

    pub fn release_all_keys(&mut self) {
        self.clear_snap_preview();
        self.taps = ModifierTaps::Idle;
        self.finish_switcher(false);
        self.suppressed_keys.clear();
        let keyboard = self.seat.get_keyboard().unwrap();
        for keycode in keyboard.pressed_keys() {
            keyboard.input(
                self,
                keycode,
                KeyState::Released,
                SCOUNTER.next_serial(),
                0,
                |_, _, _| FilterResult::Forward::<bool>,
            );
        }
    }
}

#[cfg(feature = "udev")]
impl AnvilState<UdevData> {
    pub fn process_input_event<B: InputBackend>(
        &mut self,
        dh: &DisplayHandle,
        event: InputEvent<B>,
    ) {
        if (crate::lock::active() || self.lock_starting()) && !matches!(&event, InputEvent::Keyboard { .. }) {
            return self.lock_pointer_event(event, None);
        }
        match event {
            InputEvent::Keyboard { event, .. } => match self.keyboard_key_to_action::<B>(event) {
                #[cfg(feature = "udev")]
                KeyAction::VtSwitch(vt) => {
                    info!(to = vt, "Trying to switch vt");
                    if let Err(err) = self.backend_data.session.change_vt(vt) {
                        error!(vt, "Error switching vt: {}", err);
                    }
                }
                KeyAction::Media(program, args) => {
                    // Media keys operate on the native seat only.
                    std::thread::spawn(move || {
                        if let Err(err) = std::process::Command::new(program)
                            .args(args)
                            .stdin(std::process::Stdio::null())
                            .status()
                        {
                            error!(program, %err, "Media key helper unavailable");
                        }
                    });
                }
                KeyAction::Screen(num) => {
                    let geometry = self
                        .space
                        .outputs()
                        .nth(num)
                        .map(|o| self.space.output_geometry(o).unwrap());

                    if let Some(geometry) = geometry {
                        let x = geometry.loc.x as f64 + geometry.size.w as f64 / 2.0;
                        let y = geometry.size.h as f64 / 2.0;
                        let location = (x, y).into();
                        let pointer = self.pointer.clone();
                        let under = self.surface_under(location);
                        pointer.motion(
                            self,
                            under,
                            &MotionEvent {
                                location,
                                serial: SCOUNTER.next_serial(),
                                time: self.clock.now().as_millis(),
                            },
                        );
                        pointer.frame(self);
                    }
                }
                KeyAction::ScaleUp => {
                    let pos = self.pointer.current_location().to_i32_round();
                    let output = self
                        .space
                        .outputs()
                        .find(|o| self.space.output_geometry(o).unwrap().contains(pos))
                        .cloned();

                    if let Some(output) = output {
                        let (output_location, scale) = (
                            self.space.output_geometry(&output).unwrap().loc,
                            output.current_scale().fractional_scale(),
                        );
                        let new_scale = scale + 0.25;
                        output.change_current_state(
                            None,
                            None,
                            Some(Scale::Fractional(new_scale)),
                            None,
                        );

                        let rescale = scale / new_scale;
                        let output_location = output_location.to_f64();
                        let mut pointer_output_location =
                            self.pointer.current_location() - output_location;
                        pointer_output_location.x *= rescale;
                        pointer_output_location.y *= rescale;
                        let pointer_location = output_location + pointer_output_location;

                        crate::shell::fixup_positions(&mut self.space, pointer_location);
                        let pointer = self.pointer.clone();
                        let under = self.surface_under(pointer_location);
                        pointer.motion(
                            self,
                            under,
                            &MotionEvent {
                                location: pointer_location,
                                serial: SCOUNTER.next_serial(),
                                time: self.clock.now().as_millis(),
                            },
                        );
                        pointer.frame(self);
                        self.backend_data.reset_buffers(&output);
                    }
                }
                KeyAction::ScaleDown => {
                    let pos = self.pointer.current_location().to_i32_round();
                    let output = self
                        .space
                        .outputs()
                        .find(|o| self.space.output_geometry(o).unwrap().contains(pos))
                        .cloned();

                    if let Some(output) = output {
                        let (output_location, scale) = (
                            self.space.output_geometry(&output).unwrap().loc,
                            output.current_scale().fractional_scale(),
                        );
                        let new_scale = f64::max(1.0, scale - 0.25);
                        output.change_current_state(
                            None,
                            None,
                            Some(Scale::Fractional(new_scale)),
                            None,
                        );

                        let rescale = scale / new_scale;
                        let output_location = output_location.to_f64();
                        let mut pointer_output_location =
                            self.pointer.current_location() - output_location;
                        pointer_output_location.x *= rescale;
                        pointer_output_location.y *= rescale;
                        let pointer_location = output_location + pointer_output_location;

                        crate::shell::fixup_positions(&mut self.space, pointer_location);
                        let pointer = self.pointer.clone();
                        let under = self.surface_under(pointer_location);
                        pointer.motion(
                            self,
                            under,
                            &MotionEvent {
                                location: pointer_location,
                                serial: SCOUNTER.next_serial(),
                                time: self.clock.now().as_millis(),
                            },
                        );
                        pointer.frame(self);
                        self.backend_data.reset_buffers(&output);
                    }
                }
                KeyAction::RotateOutput => {
                    let pos = self.pointer.current_location().to_i32_round();
                    let output = self
                        .space
                        .outputs()
                        .find(|o| self.space.output_geometry(o).unwrap().contains(pos))
                        .cloned();

                    if let Some(output) = output {
                        let current_transform = output.current_transform();
                        let new_transform = match current_transform {
                            Transform::Normal => Transform::_90,
                            Transform::_90 => Transform::_180,
                            Transform::_180 => Transform::_270,
                            Transform::_270 => Transform::Flipped,
                            Transform::Flipped => Transform::Flipped90,
                            Transform::Flipped90 => Transform::Flipped180,
                            Transform::Flipped180 => Transform::Flipped270,
                            Transform::Flipped270 => Transform::Normal,
                        };
                        output.change_current_state(None, Some(new_transform), None, None);
                        crate::shell::fixup_positions(
                            &mut self.space,
                            self.pointer.current_location(),
                        );
                        self.backend_data.reset_buffers(&output);
                    }
                }
                KeyAction::ToggleTint => {
                    let mut debug_flags = self.backend_data.debug_flags();
                    debug_flags.toggle(DebugFlags::TINT);
                    self.backend_data.set_debug_flags(debug_flags);
                }

                action => match action {
                    KeyAction::None
                    | KeyAction::Screenshot
                    | KeyAction::Snip
                    | KeyAction::Terminal
                    | KeyAction::TogglePreview
                    | KeyAction::Close
                    | KeyAction::Cycle(_)
                    | KeyAction::Neighbor(_)
                    | KeyAction::DeskLane(_)
                    | KeyAction::Overview
                    | KeyAction::ShowDesktop
                    | KeyAction::Minimize
                    | KeyAction::Panel(_)
                    | KeyAction::Lock
                    | KeyAction::RestoreAll
                    | KeyAction::KeepActive
                    | KeyAction::MoveDisplay(_)
                    | KeyAction::Peek
                    | KeyAction::Zoom(_)
                    | KeyAction::DeskChange(_)
                    | KeyAction::RotateTasks
                    | KeyAction::Desk(_)
                    | KeyAction::Files
                    | KeyAction::Photos
                    | KeyAction::Settings
                    | KeyAction::Snap(_)
                    | KeyAction::ToggleDecorations => self.process_common_key_action(action),

                    _ => unreachable!(),
                },
            },
            InputEvent::PointerMotion { event, .. } => self.on_pointer_move::<B>(dh, event),
            InputEvent::PointerMotionAbsolute { event, .. } => {
                self.on_pointer_move_absolute::<B>(dh, event)
            }
            InputEvent::PointerButton { event, .. } => self.on_pointer_button::<B>(event),
            InputEvent::PointerAxis { event, .. } => self.on_pointer_axis::<B>(event),
            InputEvent::TabletToolAxis { event, .. } => self.on_tablet_tool_axis::<B>(event),
            InputEvent::TabletToolProximity { event, .. } => {
                self.on_tablet_tool_proximity::<B>(dh, event)
            }
            InputEvent::TabletToolTip { event, .. } => self.on_tablet_tool_tip::<B>(event),
            InputEvent::TabletToolButton { event, .. } => self.on_tablet_button::<B>(event),
            InputEvent::GestureSwipeBegin { event, .. } => self.on_gesture_swipe_begin::<B>(event),
            InputEvent::GestureSwipeUpdate { event, .. } => {
                self.on_gesture_swipe_update::<B>(event)
            }
            InputEvent::GestureSwipeEnd { event, .. } => self.on_gesture_swipe_end::<B>(event),
            InputEvent::GesturePinchBegin { event, .. } => self.on_gesture_pinch_begin::<B>(event),
            InputEvent::GesturePinchUpdate { event, .. } => {
                self.on_gesture_pinch_update::<B>(event)
            }
            InputEvent::GesturePinchEnd { event, .. } => self.on_gesture_pinch_end::<B>(event),
            InputEvent::GestureHoldBegin { event, .. } => self.on_gesture_hold_begin::<B>(event),
            InputEvent::GestureHoldEnd { event, .. } => self.on_gesture_hold_end::<B>(event),

            InputEvent::TouchDown { event } => self.on_touch_down::<B>(event),
            InputEvent::TouchUp { event } => self.on_touch_up::<B>(event),
            InputEvent::TouchMotion { event } => self.on_touch_motion::<B>(event),
            InputEvent::TouchFrame { event } => self.on_touch_frame::<B>(event),
            InputEvent::TouchCancel { event } => self.on_touch_cancel::<B>(event),

            InputEvent::DeviceAdded { device } => {
                if device.has_capability(DeviceCapability::TabletTool) {
                    self.seat
                        .tablet_seat()
                        .add_tablet::<Self>(dh, &TabletDescriptor::from(&device));
                }
                if device.has_capability(DeviceCapability::Touch) && self.seat.get_touch().is_none()
                {
                    self.seat.add_touch();
                }
            }
            InputEvent::DeviceRemoved { device } => {
                if device.has_capability(DeviceCapability::TabletTool) {
                    let tablet_seat = self.seat.tablet_seat();

                    tablet_seat.remove_tablet(&TabletDescriptor::from(&device));

                    // If there are no tablets in seat we can remove all tools
                    if tablet_seat.count_tablets() == 0 {
                        tablet_seat.clear_tools();
                    }
                }
            }
            _ => {
                // other events are not handled in anvil (yet)
            }
        }
    }

    fn on_pointer_move<B: InputBackend>(
        &mut self,
        _dh: &DisplayHandle,
        evt: B::PointerMotionEvent,
    ) {
        let mut pointer_location = self.pointer.current_location();
        let serial = SCOUNTER.next_serial();

        let pointer = self.pointer.clone();
        let under = self.surface_under(pointer_location);

        let mut pointer_locked = false;
        let mut pointer_confined = false;
        let mut confine_region = None;
        if let Some((surface, surface_loc)) = under
            .as_ref()
            .and_then(|(target, l)| Some((target.wl_surface()?, l)))
        {
            with_pointer_constraint(&surface, &pointer, |constraint| match constraint {
                Some(constraint) if constraint.is_active() => {
                    // Constraint does not apply if not within region
                    if !constraint.region().map_or(true, |x| {
                        x.contains((pointer_location - *surface_loc).to_i32_round())
                    }) {
                        return;
                    }
                    match &*constraint {
                        PointerConstraint::Locked(_locked) => {
                            pointer_locked = true;
                        }
                        PointerConstraint::Confined(confine) => {
                            pointer_confined = true;
                            confine_region = confine.region().cloned();
                        }
                    }
                }
                _ => {}
            });
        }

        pointer.relative_motion(
            self,
            under.clone(),
            &RelativeMotionEvent {
                delta: evt.delta(),
                delta_unaccel: evt.delta_unaccel(),
                utime: evt.time(),
            },
        );

        // If pointer is locked, only emit relative motion
        if pointer_locked {
            pointer.frame(self);
            return;
        }

        pointer_location += evt.delta();

        // clamp to screen limits
        // this event is never generated by winit
        pointer_location = self.clamp_coords(pointer_location);

        let new_under = if self.hover_snap_picker(pointer_location) {
            None
        } else {
            self.surface_under(pointer_location)
        };

        // If confined, don't move pointer if it would go outside surface or region
        if pointer_confined {
            if let Some((surface, surface_loc)) = &under {
                if new_under.as_ref().and_then(|(under, _)| under.wl_surface())
                    != surface.wl_surface()
                {
                    pointer.frame(self);
                    return;
                }
                if let Some(region) = confine_region {
                    if !region.contains((pointer_location - *surface_loc).to_i32_round()) {
                        pointer.frame(self);
                        return;
                    }
                }
            }
        }

        self.follow_pointer_focus(pointer_location, &new_under, serial);
        // A drop can immediately follow the last motion across a client boundary.
        pointer.motion(
            self,
            new_under.clone(),
            &MotionEvent {
                location: pointer_location,
                serial,
                time: evt.time_msec(),
            },
        );
        pointer.frame(self);

        // If pointer is now in a constraint region, activate it
        // TODO Anywhere else pointer is moved needs to do this
        if let Some((under, surface_location)) =
            new_under.and_then(|(target, loc)| Some((target.wl_surface()?.into_owned(), loc)))
        {
            with_pointer_constraint(&under, &pointer, |constraint| match constraint {
                Some(constraint) if !constraint.is_active() => {
                    let point = (pointer_location - surface_location).to_i32_round();
                    if constraint
                        .region()
                        .map_or(true, |region| region.contains(point))
                    {
                        constraint.activate();
                    }
                }
                _ => {}
            });
        }
    }

    fn on_pointer_move_absolute<B: InputBackend>(
        &mut self,
        _dh: &DisplayHandle,
        evt: B::PointerMotionAbsoluteEvent,
    ) {
        let serial = SCOUNTER.next_serial();

        let max_x = self.space.outputs().fold(0, |acc, o| {
            acc + self.space.output_geometry(o).unwrap().size.w
        });

        let max_h_output = self
            .space
            .outputs()
            .max_by_key(|o| self.space.output_geometry(o).unwrap().size.h)
            .unwrap();

        let max_y = self.space.output_geometry(max_h_output).unwrap().size.h;

        let mut pointer_location = (evt.x_transformed(max_x), evt.y_transformed(max_y)).into();

        // clamp to screen limits
        pointer_location = self.clamp_coords(pointer_location);

        let pointer = self.pointer.clone();
        let under = if self.hover_snap_picker(pointer_location) {
            None
        } else {
            self.surface_under(pointer_location)
        };

        self.follow_pointer_focus(pointer_location, &under, serial);
        pointer.motion(
            self,
            under,
            &MotionEvent {
                location: pointer_location,
                serial,
                time: evt.time_msec(),
            },
        );
        pointer.frame(self);
    }

    fn on_tablet_tool_axis<B: InputBackend>(&mut self, evt: B::TabletToolAxisEvent) {
        let tablet_seat = self.seat.tablet_seat();

        if let Some(pointer_location) = self.touch_location_transformed(&evt) {
            let pointer = self.pointer.clone();
            let under = self.surface_under(pointer_location);
            let tablet = tablet_seat.get_tablet(&TabletDescriptor::from(&evt.device()));
            let tool = tablet_seat.get_tool(&evt.tool());

            pointer.motion(
                self,
                under.clone(),
                &MotionEvent {
                    location: pointer_location,
                    serial: SCOUNTER.next_serial(),
                    time: self.clock.now().as_millis(),
                },
            );

            if let (Some(tablet), Some(tool)) = (tablet, tool) {
                if evt.pressure_has_changed() {
                    tool.pressure(evt.pressure());
                }
                if evt.distance_has_changed() {
                    tool.distance(evt.distance());
                }
                if evt.tilt_has_changed() {
                    tool.tilt(evt.tilt());
                }
                if evt.slider_has_changed() {
                    tool.slider_position(evt.slider_position());
                }
                if evt.rotation_has_changed() {
                    tool.rotation(evt.rotation());
                }
                if evt.wheel_has_changed() {
                    tool.wheel(evt.wheel_delta(), evt.wheel_delta_discrete());
                }

                tool.motion(
                    pointer_location,
                    under.and_then(|(f, loc)| f.wl_surface().map(|s| (s.into_owned(), loc))),
                    &tablet,
                    SCOUNTER.next_serial(),
                    evt.time_msec(),
                );
            }

            pointer.frame(self);
        }
    }

    fn on_tablet_tool_proximity<B: InputBackend>(
        &mut self,
        dh: &DisplayHandle,
        evt: B::TabletToolProximityEvent,
    ) {
        let tablet_seat = self.seat.tablet_seat();

        if let Some(pointer_location) = self.touch_location_transformed(&evt) {
            let tool = evt.tool();
            tablet_seat.add_tool::<Self>(self, dh, &tool);

            let pointer = self.pointer.clone();
            let under = self.surface_under(pointer_location);
            let tablet = tablet_seat.get_tablet(&TabletDescriptor::from(&evt.device()));
            let tool = tablet_seat.get_tool(&tool);

            pointer.motion(
                self,
                under.clone(),
                &MotionEvent {
                    location: pointer_location,
                    serial: SCOUNTER.next_serial(),
                    time: evt.time_msec(),
                },
            );
            pointer.frame(self);

            if let (Some(under), Some(tablet), Some(tool)) = (
                under.and_then(|(f, loc)| f.wl_surface().map(|s| (s.into_owned(), loc))),
                tablet,
                tool,
            ) {
                match evt.state() {
                    ProximityState::In => tool.proximity_in(
                        pointer_location,
                        under,
                        &tablet,
                        SCOUNTER.next_serial(),
                        evt.time_msec(),
                    ),
                    ProximityState::Out => tool.proximity_out(evt.time_msec()),
                }
            }
        }
    }

    fn on_tablet_tool_tip<B: InputBackend>(&mut self, evt: B::TabletToolTipEvent) {
        let tool = self.seat.tablet_seat().get_tool(&evt.tool());

        if let Some(tool) = tool {
            match evt.tip_state() {
                TabletToolTipState::Down => {
                    let serial = SCOUNTER.next_serial();
                    tool.tip_down(serial, evt.time_msec());

                    // change the keyboard focus
                    self.update_keyboard_focus(self.pointer.current_location(), serial);
                }
                TabletToolTipState::Up => {
                    tool.tip_up(evt.time_msec());
                }
            }
        }
    }

    fn on_tablet_button<B: InputBackend>(&mut self, evt: B::TabletToolButtonEvent) {
        let tool = self.seat.tablet_seat().get_tool(&evt.tool());

        if let Some(tool) = tool {
            tool.button(
                evt.button(),
                evt.button_state(),
                SCOUNTER.next_serial(),
                evt.time_msec(),
            );
        }
    }

    fn on_gesture_swipe_begin<B: InputBackend>(&mut self, evt: B::GestureSwipeBeginEvent) {
        let serial = SCOUNTER.next_serial();
        let pointer = self.pointer.clone();
        pointer.gesture_swipe_begin(
            self,
            &GestureSwipeBeginEvent {
                serial,
                time: evt.time_msec(),
                fingers: evt.fingers(),
            },
        );
    }

    fn on_gesture_swipe_update<B: InputBackend>(&mut self, evt: B::GestureSwipeUpdateEvent) {
        let pointer = self.pointer.clone();
        pointer.gesture_swipe_update(
            self,
            &GestureSwipeUpdateEvent {
                time: evt.time_msec(),
                delta: evt.delta(),
            },
        );
    }

    fn on_gesture_swipe_end<B: InputBackend>(&mut self, evt: B::GestureSwipeEndEvent) {
        let serial = SCOUNTER.next_serial();
        let pointer = self.pointer.clone();
        pointer.gesture_swipe_end(
            self,
            &GestureSwipeEndEvent {
                serial,
                time: evt.time_msec(),
                cancelled: evt.cancelled(),
            },
        );
    }

    fn on_gesture_pinch_begin<B: InputBackend>(&mut self, evt: B::GesturePinchBeginEvent) {
        let serial = SCOUNTER.next_serial();
        let pointer = self.pointer.clone();
        pointer.gesture_pinch_begin(
            self,
            &GesturePinchBeginEvent {
                serial,
                time: evt.time_msec(),
                fingers: evt.fingers(),
            },
        );
    }

    fn on_gesture_pinch_update<B: InputBackend>(&mut self, evt: B::GesturePinchUpdateEvent) {
        let pointer = self.pointer.clone();
        pointer.gesture_pinch_update(
            self,
            &GesturePinchUpdateEvent {
                time: evt.time_msec(),
                delta: evt.delta(),
                scale: evt.scale(),
                rotation: evt.rotation(),
            },
        );
    }

    fn on_gesture_pinch_end<B: InputBackend>(&mut self, evt: B::GesturePinchEndEvent) {
        let serial = SCOUNTER.next_serial();
        let pointer = self.pointer.clone();
        pointer.gesture_pinch_end(
            self,
            &GesturePinchEndEvent {
                serial,
                time: evt.time_msec(),
                cancelled: evt.cancelled(),
            },
        );
    }

    fn on_gesture_hold_begin<B: InputBackend>(&mut self, evt: B::GestureHoldBeginEvent) {
        let serial = SCOUNTER.next_serial();
        let pointer = self.pointer.clone();
        pointer.gesture_hold_begin(
            self,
            &GestureHoldBeginEvent {
                serial,
                time: evt.time_msec(),
                fingers: evt.fingers(),
            },
        );
    }

    fn on_gesture_hold_end<B: InputBackend>(&mut self, evt: B::GestureHoldEndEvent) {
        let serial = SCOUNTER.next_serial();
        let pointer = self.pointer.clone();
        pointer.gesture_hold_end(
            self,
            &GestureHoldEndEvent {
                serial,
                time: evt.time_msec(),
                cancelled: evt.cancelled(),
            },
        );
    }

    fn touch_location_transformed<B: InputBackend, E: AbsolutePositionEvent<B>>(
        &self,
        evt: &E,
    ) -> Option<Point<f64, Logical>> {
        let output = self
            .space
            .outputs()
            .find(|output| output.name().starts_with("eDP"))
            .or_else(|| self.space.outputs().next());

        let output = output?;
        let output_geometry = self.space.output_geometry(output)?;

        let transform = output.current_transform();
        let size = transform.invert().transform_size(output_geometry.size);
        Some(
            transform.transform_point_in(evt.position_transformed(size), &size.to_f64())
                + output_geometry.loc.to_f64(),
        )
    }

    fn on_touch_down<B: InputBackend>(&mut self, evt: B::TouchDownEvent) {
        let Some(handle) = self.seat.get_touch() else {
            return;
        };

        let Some(touch_location) = self.touch_location_transformed(&evt) else {
            return;
        };

        let serial = SCOUNTER.next_serial();
        self.update_keyboard_focus(touch_location, serial);

        let under = self.surface_under(touch_location);
        handle.down(
            self,
            under,
            &DownEvent {
                slot: evt.slot(),
                location: touch_location,
                serial,
                time: evt.time_msec(),
            },
        );
    }
    fn on_touch_up<B: InputBackend>(&mut self, evt: B::TouchUpEvent) {
        let Some(handle) = self.seat.get_touch() else {
            return;
        };
        let serial = SCOUNTER.next_serial();
        handle.up(
            self,
            &UpEvent {
                slot: evt.slot(),
                serial,
                time: evt.time_msec(),
            },
        )
    }
    fn on_touch_motion<B: InputBackend>(&mut self, evt: B::TouchMotionEvent) {
        let Some(handle) = self.seat.get_touch() else {
            return;
        };
        let Some(touch_location) = self.touch_location_transformed(&evt) else {
            return;
        };

        let under = self.surface_under(touch_location);
        handle.motion(
            self,
            under,
            &smithay::input::touch::MotionEvent {
                slot: evt.slot(),
                location: touch_location,
                time: evt.time_msec(),
            },
        );
    }
    fn on_touch_frame<B: InputBackend>(&mut self, _evt: B::TouchFrameEvent) {
        let Some(handle) = self.seat.get_touch() else {
            return;
        };
        handle.frame(self);
    }
    fn on_touch_cancel<B: InputBackend>(&mut self, _evt: B::TouchCancelEvent) {
        let Some(handle) = self.seat.get_touch() else {
            return;
        };
        handle.cancel(self);
    }

}

impl<BackendData: Backend> AnvilState<BackendData> {
    // No desktop hit testing, constraints, gestures, drag grabs or snap
    // controls run on this path. Absolute events use the named nested output
    // or the bounding rectangle of the native monitor arrangement.
    fn lock_pointer_event<B: InputBackend>(&mut self, event: InputEvent<B>, output_name: Option<&str>) {
        if !crate::lock::secure() { return; }
        let pointer = self.pointer.clone();
        let current = pointer.current_location();
        let (position, time) = match &event {
            InputEvent::PointerMotion { event } => (current + event.delta(), event.time_msec()),
            InputEvent::PointerMotionAbsolute { event } => {
                let Some(area) = self.space.outputs()
                    .filter(|o| output_name.is_none_or(|name| o.name() == name))
                    .filter_map(|o| self.space.output_geometry(o))
                    .filter(|r| !r.is_empty())
                    .reduce(|a, b| a.merge(b)) else { return };
                (event.position_transformed(area.size) + area.loc.to_f64(), event.time_msec())
            }
            InputEvent::PointerButton { event } => (current, event.time_msec()),
            InputEvent::PointerAxis { event } => (current, event.time_msec()),
            _ => return,
        };
        let location = self.clamp_coords(position);
        let hit = self.space.outputs().find_map(|output| {
            let rect = self.space.output_geometry(output)?;
            if !rect.to_f64().contains(location) { return None; }
            let lock = crate::lock::surface(output)?;
            let target = PointerFocusTarget::from(lock.wl_surface().clone());
            Some((target, rect.loc.to_f64()))
        });
        // Only a click grab originating on a live lock surface may continue.
        if let Some(grab) = pointer.grab_start_data() {
            if !grab.focus.as_ref().is_some_and(|(focus, _)| crate::lock::owns_pointer(focus)) {
                self.reset_lock_pointer();
            }
        }
        let serial = SCOUNTER.next_serial();
        pointer.motion(self, hit, &MotionEvent { location, serial, time });
        let Some(target) = pointer.current_focus().filter(crate::lock::owns_pointer) else {
            pointer.frame(self);
            return;
        };
        match event {
            InputEvent::PointerButton { event } => {
                self.taps = ModifierTaps::Idle;
                let state = event.state();
                let button = event.button_code();
                if track_button(&mut self.pointer_buttons, button, state) {
                    if state == input::ButtonState::Pressed {
                        self.focus_lock_pointer(&target);
                    }
                    pointer.button(self, &ButtonEvent { button, state, serial: SCOUNTER.next_serial(), time });
                }
            }
            InputEvent::PointerAxis { event } => return self.on_pointer_axis::<B>(event),
            _ => (),
        }
        pointer.frame(self);
    }

    fn clamp_coords(&self, pos: Point<f64, Logical>) -> Point<f64, Logical> {
        // Preserve the position on every valid output, including gaps in
        // virtual monitor layouts. Outside an edge pick the nearest display.
        let distance = |p: Point<f64, Logical>| (p.x - pos.x).powi(2) + (p.y - pos.y).powi(2);
        self.space
            .outputs()
            .filter_map(|o| self.space.output_geometry(o))
            .filter(|g| !g.is_empty())
            .map(|g| clamp_to_output(pos, g))
            .min_by(|a, b| distance(*a).total_cmp(&distance(*b)))
            .unwrap_or(pos)
    }
}

// The pointer hit test rounds to integer coordinates. Rectangles exclude
// their right and bottom edge, so x == width would send a pointer leave as
// the user pushes into the Show Desktop button at the very last pixel.
fn clamp_to_output(pos: Point<f64, Logical>, area: Rectangle<i32, Logical>) -> Point<f64, Logical> {
    let axis = |p: f64, start: i32, length: i32| {
        p.clamp(start as f64, (start + (length - 1).max(0)) as f64)
    };
    (
        axis(pos.x, area.loc.x, area.size.w),
        axis(pos.y, area.loc.y, area.size.h),
    )
        .into()
}

/// Possible results of a keyboard action
#[allow(dead_code)] // some of these are only read if udev is enabled
#[derive(Debug)]
enum KeyAction {
    Lock,
    MoveDisplay(bool),
    Peek,
    Zoom(i8),
    RestoreAll,
    KeepActive,
    DeskChange(bool),
    RotateTasks,
    Panel(u8),
    Desk(u8),
    Neighbor(bool),
    DeskLane(bool),
    Minimize,
    Cycle(bool),
    Overview,
    ShowDesktop,
    Close,
    Files,
    Photos,
    Settings,
    Snap(&'static str),
    Screenshot,
    Snip,
    Media(&'static str, &'static [&'static str]),
    /// Trigger a vt-switch
    VtSwitch(i32),
    Terminal,
    /// Switch the current screen
    Screen(usize),
    ScaleUp,
    ScaleDown,
    TogglePreview,
    RotateOutput,
    ToggleTint,
    ToggleDecorations,
    /// Do nothing more
    None,
}

// The shell sends a complete set as one datagram. Each position maps to one
// built-in action. A dash leaves the Super+letter slot unassigned. The action
// table cannot run commands, change VT bindings or override recovery shortcuts.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct InputPreferences {
    keys: [u8; 16],
    pub(crate) edge_snap: bool,
    pub(crate) accent: u32,
    follow_pointer: bool,
    pub(crate) smart_language: bool,
}

impl Default for InputPreferences {
    fn default() -> Self {
        Self {
            keys: *b"EIDRAMVNB-------",
            edge_snap: true,
            accent: 0x2aabee,
            follow_pointer: false,
            smart_language: true,
        }
    }
}

impl InputPreferences {
    pub(crate) fn parse(payload: &[u8]) -> Option<Self> {
        // Old shells provide only shortcuts and pointer options.
        let (payload, smart_language) = match payload {
            [rest @ .., flag @ (b'0' | b'1')] if rest.len() == 24 => (rest, *flag == b'1'),
            _ => (payload, Self::default().smart_language),
        };
        let (payload, accent) = match payload.len() {
            18 => (payload, Self::default().accent),
            24 if payload[18..].iter().all(u8::is_ascii_hexdigit) => {
                let rgb = std::str::from_utf8(&payload[18..]).ok()?;
                (&payload[..18], u32::from_str_radix(rgb, 16).ok()?)
            }
            _ => return None,
        };
        let [letters @ .., edge @ (b'0' | b'1'), follow @ (b'0' | b'1')] = payload else {
            return None;
        };
        let keys: [u8; 16] = letters.try_into().ok()?;
        for (i, &key) in keys.iter().enumerate() {
            if key != b'-' && (!key.is_ascii_uppercase() || key == b'S' || keys[..i].contains(&key))
            {
                return None;
            }
        }
        Some(Self {
            keys,
            edge_snap: *edge == b'1',
            accent,
            follow_pointer: *follow == b'1',
            smart_language,
        })
    }

    fn letter(&self, mods: ModifiersState, raw: u32) -> Option<KeyAction> {
        if !mods.logo || mods.ctrl || mods.alt || mods.shift {
            return None;
        }
        let key = u8::try_from(raw).ok()?.to_ascii_uppercase();
        if !key.is_ascii_uppercase() {
            return None;
        }
        // Accept older preference packets with a user-assigned Z, but
        // keep the built-in Snap Layouts shortcut reachable.
        if key == b'L' { return Some(KeyAction::Lock); }
        if key == b'Z' {
            return Some(KeyAction::Snap("layouts"));
        }
        if key == b'S' {
            return Some(KeyAction::Panel(b'L'));
        }
        let Some(slot) = self.keys.iter().position(|k| *k == key) else {
            return Some(match key {
                b'W' | b'K' | b'P' | b'X' => KeyAction::Panel(key.to_ascii_lowercase()),
                b'Q' => KeyAction::Panel(b'L'),
                b'G' => KeyAction::Snip,
                b'U' => KeyAction::Panel(b'u'),
                b'H' => KeyAction::Panel(b'h'),
                b'T' => KeyAction::RotateTasks,
                _ => return None,
            });
        };
        Some(match slot {
            0 => KeyAction::Files,
            1 => KeyAction::Settings,
            2 => KeyAction::ShowDesktop,
            3 => KeyAction::Panel(b'R'),
            4 => KeyAction::Panel(b'A'),
            5 => KeyAction::Minimize,
            6 => KeyAction::Panel(b'V'),
            7 => KeyAction::Panel(b'N'),
            8 => KeyAction::Panel(b'B'),
            9 => KeyAction::Close,
            10 => KeyAction::Terminal,
            11 => KeyAction::Overview,
            12 => KeyAction::Snip,
            13 => KeyAction::Neighbor(false),
            14 => KeyAction::Neighbor(true),
            15 => KeyAction::Photos,
            _ => return None,
        })
    }
}

// Match letters in the Latin group without altering typed text.
// Preserve modified symbols such as Ctrl+Alt+Fn for VT switching.
fn binding_for_key(
    mods: ModifiersState,
    handle: smithay::input::keyboard::KeysymHandle<'_>,
    prefs: &InputPreferences,
) -> Option<KeyAction> {
    let sym = handle.modified_sym();
    let mut binding = sym;
    if (mods.logo || (mods.ctrl && mods.alt))
        && !(xkb::KEY_XF86Switch_VT_1..=xkb::KEY_XF86Switch_VT_12).contains(&sym.raw())
    {
        let raw = handle.raw_latin_sym_or_raw_current_sym().unwrap_or(sym);
        if !mods.shift || (mods.logo && (matches!(raw, Keysym::s | Keysym::e | Keysym::m | Keysym::equal)
            || (xkb::KEY_0..=xkb::KEY_9).contains(&raw.raw()))) {
            binding = raw;
        }
    }
    prefs
        .letter(mods, binding.raw())
        .or_else(|| process_keyboard_shortcut(mods, binding))
}

fn process_keyboard_shortcut(modifiers: ModifiersState, keysym: Keysym) -> Option<KeyAction> {
    match keysym.raw() {
        xkb::KEY_XF86AudioRaiseVolume => {
            return Some(KeyAction::Media(
                "wpctl",
                &["set-volume", "-l", "1.0", "@DEFAULT_AUDIO_SINK@", "5%+"],
            ))
        }
        xkb::KEY_XF86AudioLowerVolume => {
            return Some(KeyAction::Media(
                "wpctl",
                &["set-volume", "@DEFAULT_AUDIO_SINK@", "5%-"],
            ))
        }
        xkb::KEY_XF86AudioMute => {
            return Some(KeyAction::Media(
                "wpctl",
                &["set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"],
            ))
        }
        xkb::KEY_XF86AudioMicMute => {
            return Some(KeyAction::Media(
                "wpctl",
                &["set-mute", "@DEFAULT_AUDIO_SOURCE@", "toggle"],
            ))
        }
        xkb::KEY_XF86MonBrightnessUp => {
            return Some(KeyAction::Media(
                "brightnessctl",
                &["-c", "backlight", "set", "+5%"],
            ))
        }
        xkb::KEY_XF86MonBrightnessDown => {
            return Some(KeyAction::Media(
                "brightnessctl",
                &["-c", "backlight", "set", "5%-"],
            ))
        }
        _ => (),
    }
    let ctrl_alt = modifiers.ctrl && modifiers.alt;
    if modifiers.ctrl && !modifiers.logo && !modifiers.alt && keysym == Keysym::Escape {
        return Some(KeyAction::Panel(if modifiers.shift { b't' } else { b'L' }));
    }
    if modifiers.alt && !modifiers.ctrl && !modifiers.logo && keysym == Keysym::Escape {
        return Some(KeyAction::RotateTasks);
    }
    if modifiers.logo && !modifiers.alt {
        if modifiers.ctrl && !modifiers.shift {
            match keysym {
                Keysym::k => return Some(KeyAction::Panel(0xb1)),
                Keysym::d => return Some(KeyAction::DeskChange(true)),
                Keysym::F4 => return Some(KeyAction::DeskChange(false)),
                _ if (xkb::KEY_1..=xkb::KEY_9).contains(&keysym.raw()) =>
                    return Some(KeyAction::Desk((keysym.raw() - xkb::KEY_1 + 1) as u8)),
                _ => (),
            }
        } else if !modifiers.ctrl {
            match keysym {
                Keysym::Left | Keysym::Right if modifiers.shift =>
                    return Some(KeyAction::MoveDisplay(keysym == Keysym::Right)),
                Keysym::period | Keysym::semicolon if !modifiers.shift =>
                    return Some(KeyAction::Panel(b'e')),
                Keysym::comma if !modifiers.shift => return Some(KeyAction::Peek),
                Keysym::equal | Keysym::plus | Keysym::KP_Add => return Some(KeyAction::Zoom(1)),
                Keysym::minus | Keysym::KP_Subtract => return Some(KeyAction::Zoom(-1)),
                _ => (),
            }
            if (xkb::KEY_0..=xkb::KEY_9).contains(&keysym.raw()) {
                let index = ((keysym.raw() - xkb::KEY_0 + 9) % 10) as u8;
                return Some(KeyAction::Panel((if modifiers.shift { 0x90 } else { 0x80 }) + index));
            }
            match keysym {
                Keysym::Home => return Some(KeyAction::KeepActive),
                Keysym::Pause => return Some(KeyAction::Panel(b'j')),
                Keysym::m | Keysym::M if modifiers.shift => return Some(KeyAction::RestoreAll),
                _ => (),
            }
        }
    }
    if (modifiers.logo
        && (keysym == Keysym::Escape
            || (modifiers.shift && matches!(keysym, Keysym::e | Keysym::E))))
        || (ctrl_alt && keysym == Keysym::Delete)
    {
        Some(KeyAction::Panel(b'P'))
    } else if keysym == Keysym::Print {
        Some(KeyAction::Screenshot)
    } else if modifiers.logo && modifiers.shift && matches!(keysym, Keysym::s | Keysym::S) {
        Some(KeyAction::Snip)
    } else if modifiers.alt && keysym == Keysym::F4 {
        Some(KeyAction::Close)
    } else if (modifiers.logo || ctrl_alt) && keysym == Keysym::Tab {
        Some(KeyAction::Overview)
    } else if (modifiers.alt || modifiers.iso_level3_shift)
        && !modifiers.ctrl
        && matches!(keysym, Keysym::Tab | Keysym::ISO_Left_Tab)
    {
        Some(KeyAction::Cycle(modifiers.shift))
    } else if modifiers.logo && modifiers.ctrl && matches!(keysym, Keysym::Left | Keysym::Right) {
        Some(KeyAction::Neighbor(keysym == Keysym::Right))
    } else if modifiers.logo && keysym == Keysym::Left {
        Some(KeyAction::Snap("left"))
    } else if modifiers.logo && keysym == Keysym::Right {
        Some(KeyAction::Snap("right"))
    } else if modifiers.logo && keysym == Keysym::Up {
        Some(KeyAction::Snap("maximize"))
    } else if modifiers.logo && keysym == Keysym::Down {
        Some(KeyAction::Snap("down"))
    } else if (xkb::KEY_XF86Switch_VT_1..=xkb::KEY_XF86Switch_VT_12).contains(&keysym.raw()) {
        // VTSwitch
        Some(KeyAction::VtSwitch(
            (keysym.raw() - xkb::KEY_XF86Switch_VT_1 + 1) as i32,
        ))
    } else if (modifiers.logo && keysym == Keysym::Return) || (ctrl_alt && keysym == Keysym::t) {
        Some(KeyAction::Terminal)
    } else if modifiers.logo && modifiers.alt && keysym == Keysym::minus {
        Some(KeyAction::ScaleDown)
    } else if modifiers.logo && modifiers.shift && keysym == Keysym::P {
        Some(KeyAction::ScaleUp)
    } else if modifiers.logo && modifiers.shift && keysym == Keysym::W {
        Some(KeyAction::TogglePreview)
    } else if modifiers.logo && modifiers.shift && keysym == Keysym::R {
        Some(KeyAction::RotateOutput)
    } else if modifiers.logo && modifiers.shift && keysym == Keysym::T {
        Some(KeyAction::ToggleTint)
    } else if modifiers.logo && modifiers.shift && keysym == Keysym::D {
        Some(KeyAction::ToggleDecorations)
    } else {
        None
    }
}

#[cfg(test)]
mod shortcut_tests {
    use super::*;
    use smithay::{
        input::{SeatHandler, SeatState},
        reexports::wayland_server::protocol::wl_surface::WlSurface,
    };
    use xkbcommon::xkb::Keycode;

    struct TestSeat(SeatState<Self>);
    impl SeatHandler for TestSeat {
        type KeyboardFocus = WlSurface;
        type PointerFocus = WlSurface;
        type TouchFocus = WlSurface;
        fn seat_state(&mut self) -> &mut SeatState<Self> {
            &mut self.0
        }
    }

    #[test]
    fn pointer_release_cannot_cross_the_lock_boundary() {
        use input::ButtonState::{Pressed, Released};
        let mut buttons = vec![];
        assert!(track_button(&mut buttons, 0x110, Pressed));
        buttons.clear(); // lock or unlock
        assert!(!track_button(&mut buttons, 0x110, Released));
        assert!(track_button(&mut buttons, 0x110, Pressed));
        assert!(track_button(&mut buttons, 0x111, Pressed));
        assert!(track_button(&mut buttons, 0x110, Released));
        assert!(track_button(&mut buttons, 0x111, Released));
        assert!(buttons.is_empty());
    }

    #[test]
    fn corner_pointer_never_leaves_the_output() {
        let mut p = (1919.7, 1080.).into();
        let output = Rectangle::new((0, 0).into(), (1920, 1080).into());
        for _ in 0..12 {
            p = clamp_to_output(p + Point::from((7., 1.)), output);
            assert_eq!(p.to_i32_round(), (1919, 1079).into());
            assert!(output.contains(p.to_i32_round()));
        }
        let left = Rectangle::new((-1200, 0).into(), (1200, 800).into());
        assert_eq!(clamp_to_output((9., 912.).into(), left), (-1., 799.).into());
    }

    #[test]
    fn input_updates_validate_the_whole_packet() {
        let packet = b"EIDRAMVNB-------10";
        assert_eq!(
            InputPreferences::parse(packet),
            Some(InputPreferences::default())
        );
        let custom = InputPreferences::parse(b"FIDRAMVNBQTOLJKP01").unwrap();
        assert!(custom.follow_pointer && !custom.edge_snap);
        assert!(!InputPreferences::parse(b"EIDRAMVNB-------10ab090f0").unwrap().smart_language);
        assert!(InputPreferences::parse(b"EIDRAMVNB-------10ab090f1").unwrap().smart_language);
        assert!(InputPreferences::parse(b"EIDRAMVNB-------10ab090f2").is_none());
        assert!(InputPreferences::parse(b"----------------00").is_some());
        assert_eq!(
            InputPreferences::parse(b"EIDRAMVNB-------10ab090f")
                .unwrap()
                .accent,
            0xab090f
        );
        assert!(InputPreferences::parse(b"EIDRAMVNB-------10ab09#f").is_none());
        for n in 0..packet.len() {
            assert!(InputPreferences::parse(&packet[..n]).is_none());
        }
        for bad in [
            &b"SIDRAMVNBQ------10"[..], // Win+S is a fixed launcher shortcut.
            b"EEDRAMVNBQ------10",
            b"1IDRAMVNBQ------10",
            b"eIDRAMVNBQ------10",
            b"EIDRAMVNB-------02",
            b"EIDRAMVNB-------10!",
        ] {
            assert!(InputPreferences::parse(bad).is_none());
        }
    }

    #[test]
    fn physical_shortcuts_in_both_layouts() {
        let mut state = TestSeat(SeatState::new());
        let keyboard = state
            .0
            .new_seat("test")
            .add_keyboard(crate::state::keyboard_config(), 500, 25)
            .unwrap();
        // XKB keycodes go through the same keymap and modifier handling as a real seat.
        let mut dispatch = |keys: &[u32], prefs: &InputPreferences| {
            let mut action = None;
            for &code in keys {
                action = keyboard
                    .input_intercept(
                        &mut state,
                        Keycode::new(code),
                        KeyState::Pressed,
                        |_, mods, handle| binding_for_key(*mods, handle, prefs),
                    )
                    .0;
            }
            for &code in keys.iter().rev() {
                keyboard.input_intercept(
                    &mut state,
                    Keycode::new(code),
                    KeyState::Released,
                    |_, _, _| (),
                );
            }
            action
        };
        let default = InputPreferences::default();
        let custom = InputPreferences::parse(b"FIDRAMVNBQTOLJKP01").unwrap();
        for group in [0, 1] {
            assert_eq!(keyboard.modifier_state().serialized.layout_effective, group);
            let mut remap = |key| dispatch(&[133, key], &custom);
            assert!(remap(26).is_none()); // The original Super+E is now free.
            assert!(matches!(remap(41), Some(KeyAction::Files)));
            assert!(matches!(remap(28), Some(KeyAction::Terminal)));
            assert!(matches!(remap(32), Some(KeyAction::Overview)));
            assert!(matches!(remap(46), Some(KeyAction::Lock)));
            assert!(matches!(remap(44), Some(KeyAction::Neighbor(false))));
            assert!(matches!(remap(45), Some(KeyAction::Neighbor(true))));
            assert!(matches!(remap(33), Some(KeyAction::Photos)));
            assert!(matches!(remap(39), Some(KeyAction::Panel(b'L'))));
            assert!(dispatch(&[37, 41], &custom).is_none()); // Ctrl+F is not consumed.
            assert!(matches!(
                dispatch(&[133, 50, 39], &custom),
                Some(KeyAction::Snip)
            ));
            let legacy = InputPreferences::parse(b"ZIDRAMVNBQTOLJKP01").unwrap();
            assert!(matches!(
                dispatch(&[133, 52], &legacy),
                Some(KeyAction::Snap("layouts"))
            ));
            let mut chord = |keys: &[u32]| dispatch(keys, &default);
            assert!(chord(&[39]).is_none()); // normal typing
            assert!(matches!(chord(&[107]), Some(KeyAction::Screenshot))); // Print
            assert!(matches!(chord(&[133, 50, 39]), Some(KeyAction::Snip))); // Super Shift S
            assert!(matches!(chord(&[133, 26]), Some(KeyAction::Files)));
            assert!(matches!(chord(&[133, 39]), Some(KeyAction::Panel(b'L'))));
            assert!(matches!(chord(&[133, 55]), Some(KeyAction::Panel(b'V'))));
            assert!(matches!(chord(&[133, 37, 45]), Some(KeyAction::Panel(0xb1))));
            assert!(matches!(chord(&[133, 57]), Some(KeyAction::Panel(b'N'))));
            assert!(matches!(chord(&[133, 56]), Some(KeyAction::Panel(b'B'))));
            assert!(chord(&[37, 57]).is_none());
            assert!(chord(&[37, 56]).is_none());
            assert!(chord(&[37, 55]).is_none()); // Ctrl+V belongs to the client
            assert!(chord(&[133, 50, 55]).is_none());
            assert!(matches!(chord(&[133, 40]), Some(KeyAction::ShowDesktop)));
            assert!(matches!(
                chord(&[133, 111]),
                Some(KeyAction::Snap("maximize"))
            ));
            assert!(matches!(chord(&[133, 116]), Some(KeyAction::Snap("down"))));
            assert!(matches!(
                chord(&[133, 37, 113]),
                Some(KeyAction::Neighbor(false))
            ));
            assert!(matches!(
                chord(&[37, 133, 114]),
                Some(KeyAction::Neighbor(true))
            ));
            assert!(matches!(chord(&[133, 114]), Some(KeyAction::Snap("right"))));
            assert!(matches!(
                chord(&[133, 52]),
                Some(KeyAction::Snap("layouts"))
            ));
            assert!(chord(&[52]).is_none());
            assert!(matches!(chord(&[64, 23]), Some(KeyAction::Cycle(false))));
            assert!(matches!(chord(&[108, 23]), Some(KeyAction::Cycle(false))));
            assert!(matches!(chord(&[133, 23]), Some(KeyAction::Overview)));
            assert!(matches!(chord(&[37, 64, 23]), Some(KeyAction::Overview)));
            assert!(matches!(chord(&[64, 50, 23]), Some(KeyAction::Cycle(true))));
            assert!(matches!(chord(&[50, 64, 23]), Some(KeyAction::Cycle(true))));
            assert!(chord(&[37, 23]).is_none()); // Ctrl+Tab stays with the client
            assert_eq!(keyboard.modifier_state().serialized.layout_effective, group);
            assert!(matches!(chord(&[133, 36]), Some(KeyAction::Terminal)));
            assert!(matches!(chord(&[37, 64, 28]), Some(KeyAction::Terminal))); // Ctrl Alt T
            for keys in [
                &[37u32, 64, 119][..],
                &[133, 9],
                &[133, 50, 9],
                &[133, 50, 26],
            ] {
                assert!(
                    matches!(chord(keys), Some(KeyAction::Panel(b'P'))),
                    "power menu {keys:?}"
                );
            }
            assert!(matches!(chord(&[37, 64, 69]), Some(KeyAction::VtSwitch(3))));
            assert!(matches!(chord(&[123]), Some(KeyAction::Media("wpctl", _))));
            assert!(matches!(chord(&[133,46]),Some(KeyAction::Lock)));
            assert!(chord(&[37,46]).is_none());
            assert!(matches!(chord(&[133,27]),Some(KeyAction::Panel(b'R'))));
            assert!(matches!(chord(&[133,24]),Some(KeyAction::Panel(b'L'))));
            assert!(matches!(chord(&[133,33]),Some(KeyAction::Panel(b'p'))));
            assert!(matches!(chord(&[133,25]),Some(KeyAction::Panel(b'w'))));
            assert!(matches!(chord(&[133,50,58]),Some(KeyAction::RestoreAll)));
            assert!(matches!(chord(&[133,43]),Some(KeyAction::Panel(b'h'))));
            assert!(matches!(chord(&[133,30]),Some(KeyAction::Panel(b'u'))));
            assert!(matches!(chord(&[133,60]),Some(KeyAction::Panel(b'e'))));
            assert!(matches!(chord(&[133,59]),Some(KeyAction::Peek)));
            assert!(matches!(chord(&[133,21]),Some(KeyAction::Zoom(1))));
            assert!(matches!(chord(&[133,20]),Some(KeyAction::Zoom(-1))));
            assert!(matches!(chord(&[133,50,113]),Some(KeyAction::MoveDisplay(false))));
            assert!(matches!(chord(&[133,50,114]),Some(KeyAction::MoveDisplay(true))));
            assert!(matches!(chord(&[133,37,18]),Some(KeyAction::Desk(9))));
            assert!(matches!(chord(&[133,37,40]),Some(KeyAction::DeskChange(true))));
            assert!(matches!(chord(&[133,37,70]),Some(KeyAction::DeskChange(false))));
            assert!(matches!(chord(&[37,50,9]),Some(KeyAction::Panel(b't'))));
            assert!(matches!(chord(&[133,10]),Some(KeyAction::Panel(0x80))));
            assert!(matches!(chord(&[133,50,19]),Some(KeyAction::Panel(0x99))));
            assert!(matches!(chord(&[133,37,13]),Some(KeyAction::Desk(4))));
            chord(&[133, 65]); // Super Space
        }
    }

    #[test]
    fn tap_shortcuts_ignore_other_chords() {
        let mut state = TestSeat(SeatState::new());
        let keyboard = state
            .0
            .new_seat("test")
            .add_keyboard(crate::state::keyboard_config(), 500, 25)
            .unwrap();
        let mut tap = ModifierTaps::Idle;
        let mut chord = |keys: &[u32]| {
            let mut action = ModifierTaps::Idle;
            for (code, down) in keys
                .iter()
                .map(|k| (k, KeyState::Pressed))
                .chain(keys.iter().rev().map(|k| (k, KeyState::Released)))
            {
                let t = keyboard
                    .input_intercept(&mut state, Keycode::new(*code), down, |_, m, h| {
                        tap.update(h.modified_sym(), *m, down)
                    })
                    .0;
                if t != ModifierTaps::Idle {
                    action = t;
                    if t == ModifierTaps::Layout {
                        keyboard.with_xkb_state(&mut state, |mut xkb| xkb.cycle_next_layout());
                    }
                }
            }
            (
                action,
                keyboard.modifier_state().serialized.layout_effective,
            )
        };
        use ModifierTaps::*;
        assert_eq!(chord(&[133]), (Start, 0));
        assert_eq!(chord(&[134]), (Start, 0));
        assert_eq!(chord(&[133, 65]), (Idle, 1));
        assert_eq!(chord(&[133, 39]), (Idle, 1));
        assert_eq!(chord(&[64, 50, 23]), (Idle, 1));
        assert_eq!(chord(&[64, 50]), (Layout, 0));
        assert_eq!(chord(&[50, 64]), (Layout, 1));
    }
}
