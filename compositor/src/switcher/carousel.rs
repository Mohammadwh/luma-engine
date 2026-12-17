//! Geometry shared by live surface placement and hit testing. Logical slots
//! recycle at the two ends instead of panning an arbitrarily wide desktop.
use super::{Dimensions, Rect};
use smithay::utils::{user_data::UserDataMap, Logical, Point};
use std::time::{Duration, Instant};

#[derive(Clone, Copy, Debug)]
pub(super) struct Tile {
    pub index: usize,
    pub frame: Rect,
    pub preview: Rect,
    pub close: Option<Rect>,
    pub alpha: f32,
}

#[derive(Clone, Copy)]
struct Slot {
    index: usize,
    distance: f64,
}

fn slots(selected: usize, count: usize) -> Vec<Slot> {
    if count == 0 {
        return vec![];
    }
    // With an even number of cards, show the antipode only once.
    let mut result = Vec::with_capacity(5);
    result.push(Slot {
        index: selected,
        distance: 0.,
    });
    for step in 1..=2 {
        if count < step * 2 {
            break;
        }
        if count != 2 * step || selected >= step {
            result.push(Slot {
                index: (selected + count - step) % count,
                distance: -(step as f64),
            });
        }
        if count != 2 * step || selected < step {
            result.push(Slot {
                index: (selected + step) % count,
                distance: step as f64,
            });
        }
    }
    result
}

fn ease(start: Instant, now: Instant, duration: Duration) -> f64 {
    if duration.is_zero() {
        return 1.;
    }
    let t = (now.saturating_duration_since(start).as_secs_f64() / duration.as_secs_f64()).min(1.);
    1. - (1. - t).powi(3)
}

pub(super) struct Carousel {
    pub accent: u32,
    pub panel: UserDataMap,
    size: u8,
    duration: Duration,
    opened: Instant,
    changed: Instant,
    previous: Vec<Slot>,
    // Hit the exact submitted geometry. Do not extrapolate the animation
    // between a mouse button event and the next displayed frame.
    last: Vec<Tile>,
}

pub(super) struct Scene {
    pub intrinsic: Dimensions,
    pub panel: Rect,
    pub panel_size: Dimensions,
    pub alpha: f32,
}

impl Carousel {
    pub fn new(accent: u32, size: u8, motion_ms: u16) -> Self {
        let opened = Instant::now();
        Self {
            accent,
            size: size.clamp(60, 140),
            panel: UserDataMap::new(),
            duration: Duration::from_millis(u64::from(motion_ms.min(350))),
            opened,
            changed: opened,
            previous: Vec::new(),
            last: Vec::new(),
        }
    }

    pub fn hit(&self, pos: Point<i32, Logical>) -> Option<(usize, bool)> {
        self.last
            .iter()
            .find(|t| t.frame.contains(pos) && t.alpha > 0.1)
            .map(|t| (t.index, t.close.is_some_and(|r| r.contains(pos))))
    }

    pub fn visible(&self) -> &[Tile] {
        &self.last
    }

    // Continue from the interpolated state if another key is pressed
    // before the previous spring settles.
    pub fn start_navigation(&mut self, selected: usize, count: usize) {
        let now = Instant::now();
        self.previous = self.positions(selected, count, now);
        self.changed = now;
    }

    pub fn removed(&mut self, index: usize) {
        self.previous.retain(|s| s.index != index);
        for s in &mut self.previous {
            if s.index > index {
                s.index -= 1;
            }
        }
        self.last.clear();
    }

    fn positions(&self, selected: usize, count: usize, now: Instant) -> Vec<Slot> {
        let mut next = slots(selected, count);
        let t = ease(self.changed, now, self.duration);
        if t >= 1. || self.previous.is_empty() {
            return next;
        }
        for slot in &mut next {
            let from = self
                .previous
                .iter()
                .find(|s| s.index == slot.index)
                .map(|s| s.distance)
                .filter(|old| (old - slot.distance).abs() <= 2.)
                .unwrap_or_else(|| slot.distance.signum() * 3.);
            if from * slot.distance < 0. && (from - slot.distance).abs() > 1.5 {
                // Recycle a wrapped side card at zero opacity, so a third
                // window never races across the current selection.
                slot.distance = if t < 0.5 {
                    from + (3. * from.signum() - from) * (2. * t)
                } else {
                    slot.distance + (3. * slot.distance.signum() - slot.distance) * (2. - 2. * t)
                };
            } else {
                slot.distance += (from - slot.distance) * (1. - t);
            }
        }
        // Fade departing cards out beyond the last slot. Bound this even
        // under high-frequency wheel input and quick changes of direction.
        for old in &self.previous {
            if next.len() == 7 {
                break;
            }
            if old.index < count && !next.iter().any(|s| s.index == old.index) {
                next.push(Slot {
                    index: old.index,
                    distance: old.distance + (old.distance.signum() * 3. - old.distance) * t,
                });
            }
        }
        next.sort_by(|a, b| a.distance.abs().total_cmp(&b.distance.abs()));
        next
    }

    pub fn scene(
        &mut self,
        area: Dimensions,
        selected: usize,
        count: usize,
        now: Instant,
    ) -> Scene {
        let zoom = self.size as f64 / 100.;
        let open = ease(self.opened, now, self.duration);
        let width = ((area.w as f64 * 0.28).clamp(344., 506.) * zoom).round() as i32;
        let w = width
            .min((area.h - 98).max(0) * 16 / 9)
            .min(area.w * 2 / 3)
            .max(130);
        let h = w * 9 / 16 + 78;
        let intrinsic = Dimensions::from((w, h));
        let (cx, cy) = (area.w as f64 / 2., area.h as f64 / 2.);
        let x_reach = (cx - 18. - w as f64 * 0.40).max(0.);
        let near = (w as f64 * 0.81).min(x_reach * if count > 3 { 0.66 } else { 1. });
        let far = (w as f64 * 1.39).min(x_reach);
        let panel_width = 2.
            * match count {
                0 | 1 => w as f64 * 0.5,
                2 | 3 => near + w as f64 * 0.41,
                _ => far + w as f64 * 0.34,
            };
        let pw = (panel_width.ceil() as i32 + 26).min(area.w - 4);
        let ph = (h + 30).min(area.h - 4);
        let panel_size = (pw, ph).into();

        self.last.clear();
        for slot in self.positions(selected, count, now) {
            let depth = slot.distance.abs();
            let slide = near * depth.min(1.) + (far - near) * (depth - 1.).clamp(0., 1.);
            let factor = (1. - 0.19 * depth.min(1.) - 0.14 * (depth - 1.).clamp(0., 1.))
                * (0.91 + 0.09 * open);
            let x = cx + slot.distance.signum() * slide * (0.88 + 0.12 * open);
            let y = cy + (1. - open) * 14. + depth.min(2.) * 3.;
            let frame = Rect::new(
                (
                    (x - w as f64 * factor * 0.5).round() as i32,
                    (y - h as f64 * factor * 0.5).round() as i32,
                )
                    .into(),
                intrinsic.to_f64().upscale(factor).to_i32_round(),
            );
            let scaled = |rect: Rect| {
                Rect::new(
                    frame.loc + rect.loc.to_f64().upscale(factor).to_i32_round(),
                    rect.size.to_f64().upscale(factor).to_i32_round(),
                )
            };
            let preview = scaled(Rect::new((18, 53).into(), (w - 36, h - 82).into()));
            let close = (slot.index == selected)
                .then(|| scaled(Rect::new((w - 48, 14).into(), (32, 32).into())));
            let alpha = (open * (3. - depth).clamp(0., 1.) * (1. - 0.115 * depth.min(2.))) as f32;
            self.last.push(Tile {
                index: slot.index,
                frame,
                preview,
                close,
                alpha,
            });
        }
        // Two and four windows have one more tile on one side. Fit the
        // panel to both edges without moving the centered active preview.
        // Keep the uploaded texture size fixed as the geometry animates.
        let mut left = area.w / 2;
        let mut right = left;
        for t in &self.last {
            left = left.min(t.frame.loc.x - 12);
            right = right.max(t.frame.loc.x + t.frame.size.w + 12);
        }
        let left = left.max(2);
        let right = right.min(area.w - 2);
        let panel = Rect::new((left, (area.h - ph) / 2).into(), (right - left, ph).into());
        Scene {
            intrinsic,
            panel,
            panel_size,
            alpha: open as f32,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn centered_frames_fit_at_every_scale_and_wrap_without_duplicates() {
        for area in [
            (240, 200),
            (380, 270),
            (800, 600),
            (1920, 1080),
            (3440, 1440),
        ] {
            let area = Dimensions::from(area);
            for size in [60, 100, 140] {
                for count in [1, 2, 3, 4, 5, 7, 50] {
                    for current in [0, count / 2, count - 1] {
                        let mut c = Carousel::new(0x676767, size, 0);
                        let s = c.scene(area, current, count, Instant::now());
                        assert_eq!(c.last.len(), count.min(5));
                        assert_eq!(s.panel.intersection(Rect::from_size(area)), Some(s.panel));
                        assert_eq!(
                            c.hit((area.w / 2, area.h / 2).into()),
                            Some((current, false))
                        );
                        for tile in &c.last {
                            assert_eq!(c.last.iter().filter(|t| t.index == tile.index).count(), 1);
                            assert_eq!(
                                tile.frame.intersection(Rect::from_size(area)),
                                Some(tile.frame),
                                "{tile:?} {area:?}"
                            );
                            assert_eq!(tile.frame.intersection(tile.preview), Some(tile.preview));
                            if let Some(close) = tile.close {
                                assert_eq!(
                                    c.hit(close.loc + Point::from((6, 6))),
                                    Some((current, true))
                                );
                            }
                        }
                    }
                }
            }
        }
    }

    #[test]
    fn short_transitions_remain_bounded_and_closing_rebases_indices() {
        let mut c = Carousel::new(0x226ccc, 100, 200);
        for i in 0..20 {
            c.start_navigation(i, 20);
            c.scene((1280, 720).into(), (i + 1) % 20, 20, Instant::now());
            assert!(c.last.len() <= 7);
        }
        c.removed(0);
        assert!(c.previous.iter().all(|s| s.index < 19));
        let now = Instant::now() + Duration::from_millis(400);
        c.scene((1280, 720).into(), 0, 19, now);
        assert_eq!(c.hit((640, 360).into()), Some((0, false)));
        assert_eq!(c.last[0].alpha, 1.);
    }
}
