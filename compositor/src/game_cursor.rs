//! Recover the Xwayland cursor after fullscreen mapping and task switches.
//! No cursor bitmap is copied. Xwayland resubmits the game's current sprite.
use crate::{focus::PointerFocusTarget, shell::FullscreenSurface, state::Backend, AnvilState};
use smithay::input::pointer::CursorImageStatus;
use std::time::{Duration, Instant};
use x11rb::{connection::Connection, protocol::xfixes::ConnectionExt};

#[derive(Default)]
pub(super) struct Recovery {
    target: Option<(u32, Instant)>,
    attempted: bool,
}
impl Recovery {
    fn due(&mut self, id: Option<u32>, visible: bool, now: Instant) -> bool {
        if self.target.map(|t| t.0) != id {
            self.target = id.map(|v| (v, now));
            self.attempted = false;
        }
        let Some((_, start)) = self.target else {
            return false;
        };
        if self.attempted || !visible || now.duration_since(start) < Duration::from_millis(120) {
            return false;
        }
        self.attempted = true;
        true
    }
    pub(super) fn tick<B: Backend>(&mut self, state: &AnvilState<B>) {
        let Some(display) = state.x11_display() else {
            return;
        };
        let id = match state.pointer.current_focus() {
            Some(PointerFocusTarget::X11Surface(x))
                if x.is_activated()
                    && x.is_fullscreen()
                    && state
                        .space
                        .output_under(state.pointer.current_location())
                        .any(|o| {
                            o.user_data()
                                .get::<FullscreenSurface>()
                                .and_then(FullscreenSurface::get)
                                .is_some_and(|w| w.0.x11_surface() == Some(&x))
                        }) =>
            {
                Some(x.window_id())
            }
            _ => None,
        };
        if !self.due(
            id,
            !matches!(state.cursor_status, CursorImageStatus::Hidden),
            Instant::now(),
        ) {
            return;
        }
        let Some(window) = id else { return };
        // Never block scan-out on X server round trips or a grabbed server.
        let _ = std::thread::Builder::new()
            .name("luma-cursor".into())
            .spawn(move || {
                if let Err(e) = refresh(display, window) {
                    tracing::debug!(%e,"Skipping X11 cursor refresh");
                }
            });
    }
}
fn refresh(display: u32, window: u32) -> Result<(), Box<dyn std::error::Error>> {
    use x11rb::protocol::xproto::ConnectionExt as _;
    let (conn, index) = x11rb::connect(Some(&format!(":{display}")))?;
    let root = conn.setup().roots[index].root;
    if conn.xfixes_query_version(4, 0)?.reply()?.major_version < 4 {
        return Ok(());
    }
    let pos = conn.query_pointer(window)?.reply()?;
    let geo = conn.get_geometry(window)?.reply()?;
    if !pos.same_screen
        || pos.win_x < 0
        || pos.win_y < 0
        || pos.win_x as u16 >= geo.width
        || pos.win_y as u16 >= geo.height
    {
        return Ok(());
    }
    let image = conn.xfixes_get_cursor_image()?.reply()?;
    if !image.cursor_image.iter().any(|v| v >> 24 != 0) {
        return Ok(());
    }
    // Hide is scoped to this temporary connection. Other clients' hide
    // requests remain in force, including software-cursor and FPS games.
    conn.xfixes_hide_cursor(root)?.check()?;
    std::thread::sleep(Duration::from_millis(60));
    conn.xfixes_show_cursor(root)?.check()?;
    tracing::info!("Fullscreen X11 cursor refreshed");
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn once_per_focus_and_never_while_hidden() {
        let mut r = Recovery::default();
        let t = Instant::now();
        let later = t + Duration::from_millis(180);
        assert!(!r.due(Some(3), true, t));
        assert!(!r.due(Some(3), false, later));
        assert!(r.due(Some(3), true, later));
        assert!(!r.due(Some(3), true, later));
        assert!(!r.due(None, true, later));
        assert!(!r.due(Some(3), true, later));
        assert!(r.due(Some(3), true, later + Duration::from_millis(180)));
    }
}
