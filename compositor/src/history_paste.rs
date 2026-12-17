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

    pub fn accept(&mut self) {
        if self.target.is_some() {
            self.deadline = Some(Instant::now() + Duration::from_millis(450));
        }
    }

    pub fn dispatch<B: Backend>(&mut self, state: &mut AnvilState<B>) {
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
