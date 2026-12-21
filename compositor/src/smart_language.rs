//! Only app IDs and XKB layout group numbers are kept, for this session.
use crate::{
    focus::KeyboardFocusTarget, policy::app_id, shell::WindowElement,
    state::Backend, AnvilState,
};
use std::collections::HashMap;

#[derive(Default)]
pub(super) struct SmartLanguage {
    active: Option<WindowElement>,
    active_id: Option<String>,
    remembered: HashMap<String, u8>,
}

impl SmartLanguage {
    fn recall(&mut self, id: String, current: u8) -> u8 {
        if self.remembered.len() >= 256 && !self.remembered.contains_key(&id) {
            self.remembered.clear();
        }
        let default = if self.remembered.is_empty() { current } else { 0 };
        let group = *self.remembered.entry(id.clone()).or_insert(default);
        self.active_id = Some(id);
        group
    }

    fn remember(&mut self, current: u8) {
        if let Some(last) = self.active_id.as_ref().and_then(|k| self.remembered.get_mut(k)) {
            *last = current;
        }
    }

    pub(super) fn tick<B: Backend>(&mut self, state: &mut AnvilState<B>) {
        // Focus callbacks hold the Smithay keyboard mutex. Apply the layout
        // here, after input delivery, without re-entering that mutex.
        if !state.input_preferences.smart_language {
            if self.active.is_some() || !self.remembered.is_empty() {
                *self = Self::default();
            }
            return;
        }
        let Some(kb) = state.seat.get_keyboard() else { return };
        if kb.is_grabbed() || state.lock_starting() {
            return;
        }
        let Some(KeyboardFocusTarget::Window(window)) = kb.current_focus() else {
            // Short-lived shell menus don't need their own layout.
            return;
        };
        let current = kb.modifier_state().serialized.layout_effective as u8;
        let target = WindowElement(window);
        if self.active.as_ref() == Some(&target) {
            self.remember(current);
            return;
        }
        let Some(id) = app_id(&target).filter(|id| id.len() <= 256) else {
            self.active = None;
            self.active_id = None;
            return;
        };
        let desired = self.recall(id, current);
        self.active = Some(target);
        // At most four groups can be configured. Reordering or removing
        // layouts clears the map in the successful XKB configuration path.
        for _ in 0..3 {
            if kb.modifier_state().serialized.layout_effective as u8 == desired {
                break;
            }
            kb.with_xkb_state(state, |mut xkb| xkb.cycle_next_layout());
        }
    }
}

#[cfg(test)]
mod tests {
    use super::SmartLanguage;

    #[test]
    fn separate_apps_share_only_their_own_layout() {
        let mut memory = SmartLanguage::default();
        assert_eq!(memory.recall("editor".into(), 0), 0);
        memory.remember(1);
        assert_eq!(memory.recall("console".into(), 1), 0);
        memory.remember(2);
        assert_eq!(memory.recall("editor".into(), 2), 1);
        assert_eq!(memory.recall("console".into(), 1), 2);
        let mut reset = SmartLanguage::default();
        assert_eq!(reset.recall("editor".into(), 0), 0);
    }
}
