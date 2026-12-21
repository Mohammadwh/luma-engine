//! Taskbar IPC. IDs are local to this compositor instance. The shell can request
//! only a window that is still alive and belongs to the current workspace.
use crate::{shell::WindowElement, state::Backend, AnvilState};
use std::sync::atomic::{AtomicU32, Ordering};

struct TaskId(u32);
static SERIAL: AtomicU32 = AtomicU32::new(1);

pub(crate) fn id(window: &WindowElement) -> u32 {
    window
        .user_data()
        .insert_if_missing(|| TaskId(SERIAL.fetch_add(1, Ordering::Relaxed)));
    window.user_data().get::<TaskId>().unwrap().0
}

fn field(packet: &mut Vec<u8>, value: &str, max: usize) {
    let mut end = value.len().min(max);
    while !value.is_char_boundary(end) {
        end -= 1;
    }
    packet.push(end as u8);
    packet.extend_from_slice(&value.as_bytes()[..end]);
}

type Area = smithay::utils::Rectangle<i32, smithay::utils::Logical>;

fn strip(mut screen: Area, edge: u8, size: i32) -> Area {
    let (w, h) = (screen.size.w, screen.size.h);
    match edge {
        0 | 1 => {
            screen.size.h = size.min(h);
            if edge == 0 {
                screen.loc.y += h - screen.size.h;
            }
        }
        _ => {
            screen.size.w = size.min(w);
            if edge == 3 {
                screen.loc.x += w - screen.size.w;
            }
        }
    }
    screen
}

// Use the full output as the reference even while the panel is hidden.
// A snapped window merely touching a reserved edge must not trigger hiding.
pub(super) fn covered_edges<B: Backend>(state: &AnvilState<B>) -> Vec<u8> {
    let mut result = vec![b'H'];
    let fx = &state.effects;
    if !matches!(fx.bar_hide, 1 | 3) {
        return result;
    }
    let single = state.space.outputs().count() == 1;
    for output in state.space.outputs() {
        let Some(screen) = state.space.output_geometry(output) else {
            continue;
        };
        let edge = strip(screen, fx.bar_edge, fx.bar_height.into());
        if state.space.elements().any(|window| {
            let Some(frame) = state.space.element_geometry(window) else {
                return false;
            };
            if !frame.overlaps(screen) {
                return false;
            }
            window.maximized() || (fx.bar_hide == 3 && frame.overlaps(edge))
        }) {
            if single {
                result.push(b'*');
            } else {
                result.extend_from_slice(output.name().as_bytes());
            }
            result.push(b'\n');
        }
    }
    result
}

#[cfg(test)]
mod edge_tests {
    use super::*;
    #[test]
    fn all_edges_are_relative_to_their_own_output() {
        let screen = Area::new((-1920, 40).into(), (1920, 1080).into());
        let inside = Area::new((-1856, 104).into(), (1792, 952).into());
        for (edge, loc) in [
            (0, (-1920, 1056)),
            (1, (-1920, 40)),
            (2, (-1920, 40)),
            (3, (-64, 40)),
        ] {
            let bar = strip(screen, edge, 64);
            assert_eq!(bar.loc, loc.into());
            assert!(!inside.overlaps(bar));
            assert!(bar.overlaps(screen));
        }
    }
}

pub fn packet<B: Backend>(state: &AnvilState<B>) -> Vec<u8> {
    let mut out = vec![b'T'];
    let mut tasks = state.task_windows();
    tasks.sort_by_cached_key(|(w, _, _)| id(w));
    for (w, minimized, focused) in tasks {
        if out.len() > 32000 {
            break;
        }
        let Some((app, title)) = w.task_labels() else {
            continue;
        };
        out.extend_from_slice(&id(&w).to_be_bytes());
        out.push(u8::from(minimized) | (u8::from(focused) << 1));
        field(&mut out, &app, 128);
        field(&mut out, &title, 240);
    }
    out
}

pub fn action<B: Backend>(state: &mut AnvilState<B>, key: &[u8], close: bool) {
    let Ok(bytes) = <[u8; 4]>::try_from(key) else {
        return;
    };
    let requested = u32::from_be_bytes(bytes);
    let Some((w, _, _)) = state
        .task_windows()
        .into_iter()
        .find(|(w, _, _)| id(w) == requested)
    else {
        return;
    };
    if close {
        w.request_close();
    } else {
        state.activate_task(&w);
    }
}

// Window menus carry a task ID, never a title or a program name. The
// requested window must still be visible and focused when the shell replies.
pub fn take_menu<B: Backend>(state: &mut AnvilState<B>) -> Option<[u8; 14]> {
    let window = state.window_menu.take()?;
    if state.switcher_active() || state.active_window().as_ref() != Some(&window) {
        return None;
    }
    let pointer = state.pointer.current_location();
    let output = state.space.output_under(pointer).next()?;
    let point = pointer.to_i32_floor() - state.space.output_geometry(output)?.loc;
    let mut packet = [0; 14];
    packet[0] = b'M';
    packet[1] = u8::from(window.maximized());
    packet[2..6].copy_from_slice(&id(&window).to_be_bytes());
    packet[6..10].copy_from_slice(&point.x.to_be_bytes());
    packet[10..14].copy_from_slice(&point.y.to_be_bytes());
    Some(packet)
}

pub fn menu_action<B: Backend>(state: &mut AnvilState<B>, data: &[u8]) {
    let [action, bytes @ ..] = data else { return };
    let Ok(bytes) = <[u8; 4]>::try_from(bytes) else {
        return;
    };
    let requested = u32::from_be_bytes(bytes);
    let Some((window, _, _)) = state
        .task_windows()
        .into_iter()
        .find(|(w, minimized, focused)| *focused && !*minimized && id(w) == requested)
    else {
        return;
    };
    match action {
        b'x' => window.request_close(),
        b'm' => state.minimize(window),
        b'l' => state.apply_snap(&window, "left"),
        b'r' => state.apply_snap(&window, "right"),
        b'u' => state.apply_snap(&window, "maximize"),
        b'd' if window.maximized() => state.apply_snap(&window, "center"),
        _ => (),
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn bounded_unicode_titles() {
        let mut bytes = Vec::new();
        super::field(&mut bytes, "سلام", 5);
        assert_eq!(bytes[0], 4);
        assert_eq!(&bytes[1..], "سل".as_bytes());
    }
}
