//! A single window outline shared by its client buffers and server title bar.
//! Work in element-local pixels, just like RenderElement::draw's damage. This
//! also works for solid parts and for reduced glass passes, without sampling
//! the desktop or changing the client's buffers, size or input coordinates.
use smithay::utils::{Physical, Rectangle, Size};

type Rect = Rectangle<i32, Physical>;
type Extent = Size<i32, Physical>;
const LEVELS: usize = 8;

#[derive(Clone, Copy, Debug, PartialEq)]
pub(super) struct Clip {
    frame: Rect,
    part: Extent,
    radius: f64,
}

impl Clip {
    pub fn new(mut frame: Rect, part: Rect, radius: f64) -> Option<Self> {
        if radius <= 0. || part.is_empty() || frame.is_empty() {
            return None;
        }
        frame.loc -= part.loc;
        let radius = radius.min(f64::from(frame.size.w.min(frame.size.h)) * 0.5);
        let clip = Self {
            frame,
            part: part.size,
            radius,
        };
        // Most subsurfaces and nearly all caption glyphs are interior.
        clip.touches_corner(Rect::from_size(part.size))
            .then_some(clip)
    }

    fn touches_corner(self, rect: Rect) -> bool {
        let Some(area) = self.frame.intersection(rect) else {
            return false;
        };
        let d = self.radius.ceil() as i32;
        let offset = area.loc - self.frame.loc;
        (offset.x < d || offset.x + area.size.w > self.frame.size.w - d)
            && (offset.y < d || offset.y + area.size.h > self.frame.size.h - d)
    }

    // Only the center may occlude other clients. Never discard the pixels
    // under an antialiased edge or a transparent corner.
    pub fn opaque_center(self) -> Rect {
        let mut center = self.frame;
        let inset = self.radius.ceil() as i32;
        center.loc.x += inset;
        center.size.w = (center.size.w - 2 * inset).max(0);
        center
    }

    fn scaled(self, size: Extent) -> Self {
        if self.part == size {
            return self;
        }
        let sx = f64::from(size.w) / f64::from(self.part.w);
        let sy = f64::from(size.h) / f64::from(self.part.h);
        Self {
            frame: self.frame.to_f64().upscale((sx, sy)).to_i32_round(),
            part: size,
            radius: self.radius * sx.min(sy),
        }
    }

    /// Batch equal coverage into a single draw. The large interior is a
    /// rectangle; only the outer radius rows need circular spans.
    pub fn draw<E>(
        self,
        size: Extent,
        damage: &[Rect],
        mut draw: impl FnMut(&[Rect], f32) -> Result<(), E>,
    ) -> Result<(), E> {
        let clip = self.scaled(size);
        if !damage.iter().any(|&d| clip.touches_corner(d)) {
            return draw(damage, 1.);
        }
        let mut batches: [Vec<Rect>; LEVELS] = std::array::from_fn(|_| Vec::new());
        let frame = clip.frame;
        let (w, h) = (frame.size.w, frame.size.h);
        let r = clip.radius.min(f64::from(w.min(h)) * 0.5);
        let band = (r.ceil() as i32).min(h / 2);
        for dirty in damage {
            if !clip.touches_corner(*dirty) {
                batches[LEVELS - 1].push(*dirty);
                continue;
            }
            // XDG geometry excludes CSD shadows. Keep those margins exactly
            // as supplied by the app and mask only its visible frame.
            if !frame.contains_rect(*dirty) {
                batches[LEVELS - 1].extend(dirty.subtract_rect(frame));
            }
            let push = |batch: &mut Vec<Rect>, x: i32, y: i32, width: i32, height: i32| {
                let rect = Rect::new(
                    (frame.loc.x + x, frame.loc.y + y).into(),
                    (width, height).into(),
                );
                if !rect.is_empty() {
                    if let Some(span) = dirty.intersection(rect) {
                        batch.push(span);
                    }
                }
            };
            push(&mut batches[LEVELS - 1], 0, band, w, h - 2 * band);
            for row in 0..band {
                let dy = (r - row as f64 - 0.5).max(0.);
                // First fully covered pixel, measured from either side.
                let inset = |edge: f64| {
                    let dx = (edge.max(0.).powi(2) - dy * dy).max(0.).sqrt();
                    (r - dx - 0.5).ceil().max(0.) as i32
                };
                let inner = inset(r - 0.5);
                let outer = inset(r + 0.5);
                for y in [row, h - row - 1] {
                    push(&mut batches[LEVELS - 1], inner, y, w - 2 * inner, 1);
                    for x in outer..inner {
                        let dx = r - x as f64 - 0.5;
                        let coverage = (r + 0.5 - (dx * dx + dy * dy).sqrt()).clamp(0., 1.);
                        let level = (coverage * LEVELS as f64).round() as usize;
                        if level != 0 {
                            push(&mut batches[level - 1], x, y, 1, 1);
                            push(&mut batches[level - 1], w - x - 1, y, 1, 1);
                        }
                    }
                }
            }
        }
        for (i, batch) in batches.iter().enumerate() {
            if !batch.is_empty() {
                draw(batch, (i + 1) as f32 / LEVELS as f32)?;
            }
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn coverage(clip: Clip, size: Extent, dirty: Rect) -> Vec<f32> {
        let mut pixels = vec![0.; (size.w * size.h) as usize];
        clip.draw(size, &[dirty], |batch, alpha| {
            for span in batch {
                assert!(dirty.contains_rect(*span));
                for y in span.loc.y..span.loc.y + span.size.h {
                    for x in span.loc.x..span.loc.x + span.size.w {
                        let p = &mut pixels[(y * size.w + x) as usize];
                        assert_eq!(*p, 0., "overlapping spans at {x},{y}");
                        *p = alpha;
                    }
                }
            }
            Ok::<_, ()>(())
        })
        .unwrap();
        pixels
    }

    #[test]
    fn disabled_and_interior_elements_bypass_clipping() {
        let frame = Rect::from_size((300, 180).into());
        assert!(Clip::new(frame, frame, 0.).is_none());
        let glyph = Rect::new((145, 3).into(), (12, 12).into());
        assert!(Clip::new(frame, glyph, 18.).is_none());
    }

    #[test]
    fn one_outline_across_caption_content_and_csd_margins() {
        let frame = Rect::new((-50, 86).into(), (128, 100).into());
        let caption = Rect::new(frame.loc, (128, 32).into());
        let body = Rect::new((-50, 118).into(), (128, 68).into());
        let shadow = Rect::new((-59, 77).into(), (146, 118).into());
        let render = |part| {
            let clip = Clip::new(frame, part, 18.).unwrap();
            coverage(clip, part.size, Rect::from_size(part.size))
        };
        let mut combined = render(caption);
        combined.extend(render(body));
        assert_eq!(combined, render(frame));
        let csd = render(shadow);
        for y in 0..100 {
            assert_eq!(
                combined[y * 128..(y + 1) * 128],
                csd[(y + 9) * 146 + 9..(y + 9) * 146 + 137]
            );
        }
        assert_eq!(csd[0], 1.);
        assert_eq!(csd[9 * 146 + 8], 1.);
        assert_eq!(csd[9 * 146 + 9], 0.);
        for index in [0, 127, 99 * 128, 100 * 128 - 1] {
            assert_eq!(combined[index], 0.);
        }
        assert!(combined.iter().any(|&v| v > 0. && v < 1.));
        assert_eq!(combined[32 * 128], 1.);
    }

    #[test]
    fn scaled_clips_and_partial_damage_match_full_redraws() {
        let frame = Rect::from_size((96, 64).into());
        for radius in [1., 9., 11.25, 18., 22.5, 64.] {
            let clip = Clip::new(frame, frame, radius).unwrap();
            for size in [(48, 32), (96, 64), (192, 128)] {
                let full = Rect::from_size(size.into());
                let image = coverage(clip, full.size, full);
                let reference = Clip::new(full, full, radius * size.0 as f64 / 96.).unwrap();
                assert_eq!(image, coverage(reference, full.size, full));
                let dirty = Rect::new((3, 1).into(), (29, 23).into());
                let partial = coverage(clip, full.size, dirty);
                for (i, &v) in partial.iter().enumerate() {
                    let p = (i as i32 % size.0, i as i32 / size.0);
                    assert_eq!(v, if dirty.contains(p) { image[i] } else { 0. });
                }
            }
        }
    }
}
