//! Private shell protocol. Only the shell sees app IDs. No titles, file
//! arguments or process command lines are included in a saved arrangement.
use super::*;
use crate::session::tasks;
use crate::shell::snap::configure_profile;

const MAX_WINDOWS: usize = 64;

// Store fractions of the *work area* using 16 bits per coordinate so a
// panel on another edge, hotplugged monitor or scale change remains usable.
fn fraction(n: i32, span: i32) -> u16 {
    (65535. * f64::from(n) / f64::from(span.max(1))).round().clamp(0., 65535.) as u16
}

fn expand(value: u16, span: i32) -> i32 {
    (f64::from(value) * f64::from(span) / 65535.).round() as i32
}

fn frame(area: Rect, v: [u16; 4]) -> Rect {
    let x = area.loc.x + expand(v[0], area.size.w);
    let y = area.loc.y + expand(v[1], area.size.h);
    let w = expand(v[2], area.size.w).max(1);
    let h = expand(v[3], area.size.h).max(1);
    Rect::new((x, y).into(), (w, h).into())
}

struct Placement<'a> {
    id: u32,
    desk: u8,
    flags: u8,
    geom: [u16; 4],
    output: &'a str,
}

fn decode(bytes: &[u8]) -> Option<Placement<'_>> {
    let id = u32::from_be_bytes(bytes.get(..4)?.try_into().ok()?);
    let &[desk, flags, x, xx, y, yy, w, ww, h, hh] = bytes.get(4..14)? else { return None };
    let geom = [[x, xx], [y, yy], [w, ww], [h, hh]].map(u16::from_be_bytes);
    if id == 0 || !(1..=9).contains(&desk) || flags > 3 ||
        geom[2] == 0 || geom[3] == 0 || bytes.len() > 14 + 128 {
        return None;
    }
    Some(Placement { id, desk, flags, geom, output: std::str::from_utf8(&bytes[14..]).ok()? })
}

impl<B: Backend> AnvilState<B> {
    fn collect_windows(&self, out: &mut Vec<u8>) {
        out.push(self.desk_number());
        let count = out.len();
        out.push(0);
        let mapped = self.space.elements().filter_map(|w| {
            Some((w, self.space.element_location(w)?, self.desk_number(), false))
        });
        let parked = self.policy.hidden.iter().map(|h| (&h.window, h.location, h.desk, h.minimized));
        let mut windows: Vec<_> = mapped.chain(parked)
            .filter(|(w, ..)| w.is_task() && !w.is_drop_shelf()).collect();
        // Task IDs are stable within a session even after a profile changes
        // stacking order. This also gives multiple windows of one app slots.
        windows.sort_by_key(|(window, ..)| tasks::id(window));
        for (window, loc, desk, minimized) in windows {
            let Some(app) = app_id(window) else { continue };
            if app.len() > 192 || app.chars().any(char::is_control) { continue; }
            let size = window.geometry().size;
            if size.w <= 0 || size.h <= 0 { continue; }
            let bounds = Rect::new(loc, size);
            let Some((area, output)) = self.space.outputs().filter_map(|o| {
                Some((work_area(&self.space, o)?, o.name()))
            }).max_by_key(|(area, _)| area.intersection(bounds)
                .map_or(0, |r| i64::from(r.size.w) * i64::from(r.size.h))) else { continue };
            if usize::from(out[count]) >= MAX_WINDOWS {
                out[count] = 255; // signal truncation, never silently save a partial layout
                break;
            }
            let output = if output.len() <= 128 { output.as_str() } else { "" };
            out[count] += 1;
            out.extend_from_slice(&tasks::id(window).to_be_bytes());
            out.push(desk);
            out.push(u8::from(minimized) | (u8::from(window.maximized()) << 1));
            for n in [
                fraction(loc.x - area.loc.x, area.size.w),
                fraction(loc.y - area.loc.y, area.size.h),
                fraction(size.w, area.size.w).max(1),
                fraction(size.h, area.size.h).max(1)
            ] {
                out.extend_from_slice(&n.to_be_bytes());
            }
            out.push(output.len() as u8);
            out.extend_from_slice(output.as_bytes());
            out.push(app.len() as u8);
            out.extend_from_slice(app.as_bytes());
        }
    }

    fn ensure_desks(&mut self, desk: u8) {
        while self.desk_count() < desk {
            self.policy.shown_desktop.push(vec![]);
        }
    }

    fn place_profile(&mut self, request: Placement<'_>) -> Option<()> {
        let area = self.space.outputs()
            .find(|o| o.name() == request.output)
            .or_else(|| self.space.outputs().next())
            .and_then(|o| work_area(&self.space, o))?;
        let window = self.space.elements().chain(self.policy.hidden.iter().map(|item| &item.window))
            .find(|w| w.is_task() && tasks::id(w) == request.id)?.clone();
        // Do not break a game's exclusive/fullscreen state.
        if self.policy.hidden.iter().any(|h| h.window == window && h.fullscreen.is_some())
            || self.space.outputs().any(|o| o.user_data().get::<FullscreenSurface>()
                .and_then(|s| s.get()).as_ref() == Some(&window)) {
            return None;
        }
        let loc = configure_profile(&window, frame(area, request.geom), area, request.flags & 2 != 0)?;
        self.ensure_desks(request.desk);
        self.policy.hidden.retain(|h| h.window != window);
        for stack in &mut self.policy.shown_desktop {
            stack.retain(|w| *w != window);
        }
        let minimized = request.flags & 1 != 0;
        if request.desk == self.desk_number() && !minimized {
            self.space.map_element(window, loc, false);
        } else {
            let focused = self.active_window().as_ref() == Some(&window);
            window.set_activate(false);
            self.space.unmap_elem(&window);
            self.policy.hidden.push(Hidden {
                window, location: loc, desk: request.desk, minimized, fullscreen: None,
            });
            if focused { self.focus_top(); }
        }
        Some(())
    }

    pub(crate) fn workspace_profile(&mut self, data: &[u8]) -> Option<Vec<u8>> {
        let mut reply = vec![b'~'];
        reply.extend_from_slice(data.get(..5)?); // opcode + opaque request token
        let payload = &data[5..];
        match data[0] {
            b'Q' if payload.is_empty() => self.collect_windows(&mut reply),
            b'P' => {
                self.peek(false);
                reply.push(u8::from(decode(payload).and_then(|req| self.place_profile(req)).is_some()));
            }
            b'D' if payload.len() == 1 && (1..=9).contains(&payload[0]) => {
                self.ensure_desks(payload[0]);
                self.switch_desk(payload[0]);
                reply.push(1);
            }
            _ => return None,
        }
        Some(reply)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn negative_origin_and_changed_screen() {
        let area = Rect::new((-2560, 52).into(), (2560, 1440).into());
        let v = [fraction(960, 1920), 0, fraction(960, 1920), 65535];
        assert_eq!(frame(area, v), Rect::new((-1280, 52).into(), (1280, 1440).into()));
    }
    #[test]
    fn reject_bad_placements() {
        let mut data = vec![0,0,0,1,4,0,0,0,0,0,255,255,255,255];
        assert!(decode(&data).is_some());
        assert!(decode(&data[..13]).is_none());
        data[4] = 10;
        assert!(decode(&data).is_none());
        data[4] = 1;
        data[5] = 4;
        assert!(decode(&data).is_none());
    }
}
