//! An accepted history entry can paste once into the original window.
//! The clipboard contents never enter the desktop control socket.
use crate::{
    focus::KeyboardFocusTarget, policy::app_id, shell::WindowElement, state::Backend, AnvilState,
};
use smithay::{
    backend::input::KeyState,
    input::keyboard::FilterResult,
    utils::{IsAlive, SERIAL_COUNTER},
};
use std::time::{Duration, Instant};

#[derive(Default)]
pub(super) struct Paste {
    target: Option<WindowElement>,
    deadline: Option<Instant>,
    correction: Option<(u32, Instant)>,
}

fn manual_paste(id: &str) -> bool {
    // Terminal paste conventions vary and a paste may run a command.
    let id = id.to_ascii_lowercase();
    [
        "kitty",
        "foot",
        "terminal",
        "konsole",
        "ghostty",
        "alacritty",
        "wezterm",
        "xterm",
        "ptyxis",
    ]
    .iter()
    .any(|term| id.contains(term))
}

impl Paste {
    pub fn open<B: Backend>(&mut self, state: &AnvilState<B>) {
        *self = Self::default();
        let Some(kb) = state.seat.get_keyboard() else {
            return;
        };
        let target = match kb.current_focus() {
            Some(KeyboardFocusTarget::Window(w)) => WindowElement(w),
            Some(KeyboardFocusTarget::LayerSurface(_)) => {
                let Some(window) = state.last_focused_visible() else {
                    return;
                };
                window
            }
            _ => return,
        };
        if !manual_paste(&app_id(&target).unwrap_or_default()) {
            self.target = Some(target);
        }
    }

    pub fn request_fix<B: Backend>(&mut self, state: &AnvilState<B>) -> u32 {
        *self = Self::default();
        let serial = state.current_selection;
        if serial == 0 || state.lock_starting() || state.switcher_active() {
            return 0;
        }
        let Some(kb) = state.seat.get_keyboard() else { return 0 };
        let Some(KeyboardFocusTarget::Window(w)) = kb.current_focus() else { return 0 };
        let target = WindowElement(w);
        let Some(id) = app_id(&target) else { return 0 };
        let lower = id.to_ascii_lowercase();
        if kb.is_grabbed() || manual_paste(&lower)
            || ["keepass", "1password", "bitwarden", "polkit", "luma-auth", "password"]
                .iter().any(|word| lower.contains(word))
        {
            return 0;
        }
        self.target = Some(target);
        self.correction = Some((serial, Instant::now() + Duration::from_millis(1200)));
        serial
    }

    pub fn accept_fix(&mut self, serial: u32) {
        if self.correction.is_some_and(|(id, until)| serial == id && Instant::now() < until) {
            self.deadline = Some(Instant::now() + Duration::from_millis(450));
        }
    }

    pub fn accept(&mut self) {
        if self.target.is_some() && self.correction.is_none() {
            self.deadline = Some(Instant::now() + Duration::from_millis(450));
        }
    }

    pub fn dispatch<B: Backend>(&mut self, state: &mut AnvilState<B>) {
        if self.correction.is_some_and(|(id, until)| {
            state.current_selection != id || Instant::now() >= until || state.lock_starting()
        }) {
            *self = Self::default();
            return;
        }
        let Some(deadline) = self.deadline else {
            return;
        };
        let Some(target) = self.target.as_ref() else {
            return;
        };
        if Instant::now() >= deadline
            || !target.alive()
            || state.space.element_location(target).is_none()
            || state.switcher_active()
        {
            *self = Self::default();
            return;
        }
        let Some(kb) = state.seat.get_keyboard() else {
            return;
        };
        match kb.current_focus() {
            Some(KeyboardFocusTarget::LayerSurface(_)) | None => return,
            Some(KeyboardFocusTarget::Window(w)) if w == target.0 => (),
            _ => {
                *self = Self::default();
                return;
            }
        }
        // Wait for the shell to relinquish the seat and for the physical
        // shortcut keys to come up. Never release a key held by the user.
        if kb.is_grabbed() || !kb.pressed_keys().is_empty() {
            return;
        }
        *self = Self::default();
        for (code, action) in [
            (37u32, KeyState::Pressed),
            (55, KeyState::Pressed),
            (55, KeyState::Released),
            (37, KeyState::Released),
        ] {
            let now = state.clock.now().as_millis();
            kb.input::<(), _>(
                state,
                code.into(),
                action,
                SERIAL_COUNTER.next_serial(),
                now,
                |_, _, _| FilterResult::Forward,
            );
        }
    }
}
#[cfg(test)]
mod tests {
    #[test]
    fn paste_is_manual_in_terminals() {
        for id in [
            "kitty",
            "org.kde.konsole",
            "org.gnome.Terminal",
            "com.mitchellh.ghostty",
        ] {
            assert!(super::manual_paste(id));
        }
        assert!(!super::manual_paste("luma-files"));
    }
}
