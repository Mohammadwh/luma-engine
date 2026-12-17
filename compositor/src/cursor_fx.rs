//! Per-output, render-only pointer effects. Keep positions, never screenshots
//! or client buffers. The original cursor remains the only hardware cursor.
use crate::{
    drawing::PointerRenderElement, effects::Effects, render::CustomRenderElements,
    shell::FullscreenSurface,
};
use smithay::{
    backend::{
        allocator::Fourcc,
        renderer::{
            element::{
                memory::{MemoryRenderBuffer, MemoryRenderBufferRenderElement},
                surface::render_elements_from_surface_tree,
                Element, Id, Kind, RenderElement,
            },
            utils::CommitCounter,
            ImportAll, ImportMem, Renderer,
        },
    },
    input::pointer::CursorImageStatus,
    output::Output,
    utils::{Buffer, Logical, Physical, Point, Rectangle, Scale, Transform},
};
use std::{
    cell::RefCell,
    collections::VecDeque,
    time::{Duration, Instant},
};

type Position = Point<f64, Logical>;
const MAX_SAMPLES: usize = 48;
const MAX_TRAVEL: f64 = 360.;
const MAX_COPIES: usize = 16;

// The copies need identities independent of the live pointer. Otherwise
// damage tracking can leave its last, faint copy behind after motion stops.
// Never expose scanout storage or claim opaque regions for the copies.
pub struct Ghost<R: Renderer>(Id, PointerRenderElement<R>);
impl<R: Renderer + ImportAll + ImportMem> Element for Ghost<R>
where
    R::TextureId: 'static,
{
    fn id(&self) -> &Id {
        &self.0
    }
    fn current_commit(&self) -> CommitCounter {
        self.1.current_commit()
    }
    fn src(&self) -> Rectangle<f64, Buffer> {
        self.1.src()
    }
    fn geometry(&self, scale: Scale<f64>) -> Rectangle<i32, Physical> {
        self.1.geometry(scale)
    }
    fn transform(&self) -> Transform {
        self.1.transform()
    }
    fn alpha(&self) -> f32 {
        self.1.alpha()
    }
}
impl<R: Renderer + ImportAll + ImportMem> RenderElement<R> for Ghost<R>
where
    R::TextureId: 'static,
{
    fn draw(
        &self,
        frame: &mut R::Frame<'_, '_>,
        src: Rectangle<f64, Buffer>,
        dst: Rectangle<i32, Physical>,
        damage: &[Rectangle<i32, Physical>],
        opaque: &[Rectangle<i32, Physical>],
    ) -> Result<(), R::Error> {
        self.1.draw(frame, src, dst, damage, opaque)
    }
}

#[derive(Copy, Clone)]
struct Sample {
    pos: Position,
    time: Instant,
}
#[derive(Default)]
struct History {
    // Newest first. last_frame tracks idle frames separately from the last
    // movement so that a small movement after a pause doesn't revive a trail.
    points: VecDeque<Sample>,
    last_frame: Option<Instant>,
}
#[derive(Copy, Clone)]
struct Knot {
    pos: Position,
    travel: f64,
    weight: f64,
}
#[derive(Default)]
struct Trail {
    history: History,
    #[cfg(all(feature = "winit", any(feature = "udev", feature = "xwayland")))]
    theme: Option<crate::cursor::Cursor>,
}

fn mix(a: Position, b: Position, t: f64) -> Position {
    (a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t).into()
}
fn distance(a: Position, b: Position) -> f64 {
    (a.x - b.x).hypot(a.y - b.y)
}

impl History {
    fn update(&mut self, pos: Position, now: Instant, duration: Duration) -> Vec<Knot> {
        let previous = self.last_frame.replace(now).unwrap_or(now);
        if now.saturating_duration_since(previous) > duration
            || self
                .points
                .front()
                .is_some_and(|p| distance(p.pos, pos) > MAX_TRAVEL * 1.6)
        {
            // Discard output changes, suspend/resume and pointer warps.
            self.points.clear();
        }
        if self.points.is_empty() {
            self.points.push_front(Sample { pos, time: now });
            return Vec::new();
        }
        if self.points[0].pos != pos {
            if now.saturating_duration_since(self.points[0].time) >= duration {
                self.points.truncate(1);
            }
            if self.points.len() == 1 {
                self.points[0].time = previous;
            }
            self.points.push_front(Sample { pos, time: now });
            self.points.truncate(MAX_SAMPLES);
        }
        if self.points.len() < 2 {
            return Vec::new();
        }
        if now.saturating_duration_since(self.points[0].time) >= duration {
            self.points.truncate(1);
            return Vec::new();
        }
        let age = |p: Sample| {
            now.saturating_duration_since(p.time).as_secs_f64() / duration.as_secs_f64()
        };
        let mut knots = vec![Knot {
            pos,
            travel: 0.,
            weight: 1. - age(self.points[0]),
        }];
        let mut travel = 0.;
        let mut elapsed = 0.;
        // Continue just to the expiration boundary, rather than cutting off
        // a whole segment at once on a slow or uneven refresh rate.
        for i in 1..self.points.len() {
            let (a, b) = (self.points[i - 1], self.points[i]);
            let span = distance(a.pos, b.pos);
            let mut f = ((MAX_TRAVEL - travel) / span).min(1.);
            if age(b) >= 1. {
                f = f.min((1. - age(a)) / (age(b) - age(a)));
            }
            travel += span * f;
            elapsed += a.time.saturating_duration_since(b.time).as_secs_f64() * f;
            let freshness = (1. - age(a) - (age(b) - age(a)) * f).max(0.);
            knots.push(Knot {
                pos: mix(a.pos, b.pos, f),
                travel,
                weight: freshness * (1. - travel / MAX_TRAVEL),
            });
            if age(b) >= 1. || travel >= MAX_TRAVEL {
                self.points.truncate(i + 1);
                break;
            }
        }
        let speed = travel / elapsed.max(0.001);
        if travel < 3.0 || speed < 85.0 {
            return Vec::new();
        }
        for k in &mut knots {
            k.weight *= ((speed - 85.) / 400.).min(1.);
        }
        knots
    }
}

fn copies(path: &[Knot], strength: f64, mut emit: impl FnMut(Position, f32)) {
    let travel = path.last().unwrap().travel;
    let count = ((travel / 4.).ceil() as usize).clamp(1, MAX_COPIES);
    let mut i = 1;
    for j in 1..=count {
        let d = travel * j as f64 / (count + 1) as f64;
        while i + 1 < path.len() && path[i].travel < d {
            i += 1
        }
        let (a, b) = (path[i - 1], path[i]);
        let f = (d - a.travel) / (b.travel - a.travel);
        let weight = a.weight + (b.weight - a.weight) * f;
        let alpha = strength * weight * (1. - 0.7 * d / travel) * 0.49;
        if alpha > 0.01 {
            emit(mix(a.pos, b.pos, f), alpha as f32)
        }
    }
}

// A tapered, antialiased ribbon in logical pixels. Bound both dimensions by
// total trail length and keep the maximum coverage at bends to avoid seams.
fn ribbon(path: &[Knot], strength: f64, accent: u32) -> Option<(Position, MemoryRenderBuffer)> {
    let travel = path.last()?.travel;
    if travel < 9. || strength * path[0].weight < 0.015 {
        return None;
    }
    let (mut min, mut max) = (path[0].pos, path[0].pos);
    for k in path {
        min.x = min.x.min(k.pos.x);
        min.y = min.y.min(k.pos.y);
        max.x = max.x.max(k.pos.x);
        max.y = max.y.max(k.pos.y);
    }
    let start = Position::from((min.x.floor() - 9., min.y.floor() - 9.));
    let w = (max.x.ceil() + 9. - start.x) as i32;
    let h = (max.y.ceil() + 9. - start.y) as i32;
    let mut pixels = vec![0u8; w as usize * h as usize * 4];
    let tint = [0, 8, 16].map(|shift| 0.66 + 0.34 * ((accent >> shift) & 255u32) as f64 / 255.);
    let width = 1.5 + 5. * (travel / 120.).min(1.);
    let power = strength * 0.87 * ((travel - 9.) / 48.).min(1.);
    for pair in path.windows(2) {
        let (a, b) = (pair[0], pair[1]);
        let u = a.pos - start;
        let v = b.pos - start;
        let delta = v - u;
        let sq = delta.x * delta.x + delta.y * delta.y;
        if sq < 0.01 {
            continue;
        }
        for y in (u.y.min(v.y) - 8.) as i32..=(u.y.max(v.y) + 8.) as i32 {
            for x in (u.x.min(v.x) - 8.) as i32..=(u.x.max(v.x) + 8.) as i32 {
                let px = f64::from(x) + 0.5 - u.x;
                let py = f64::from(y) + 0.5 - u.y;
                let t = ((px * delta.x + py * delta.y) / sq).clamp(0., 1.);
                let d = (px - delta.x * t).powi(2) + (py - delta.y * t).powi(2);
                let taper = 1. - (a.travel + t * (b.travel - a.travel)) / travel;
                let radius = width * taper;
                if d > (radius + 1.).powi(2) {
                    continue;
                }
                let covered = (radius + 0.7 - d.sqrt()).clamp(0., 1.);
                let opacity =
                    power * covered * (a.weight + (b.weight - a.weight) * t) * taper.sqrt();
                let alpha = (255. * opacity) as u8;
                let at = ((y * w + x) * 4) as usize;
                if pixels[at + 3] < alpha {
                    pixels[at..at + 3].copy_from_slice(&tint.map(|c| (c * f64::from(alpha)) as u8));
                    pixels[at + 3] = alpha;
                }
            }
        }
    }
    Some((
        start,
        MemoryRenderBuffer::from_slice(
            &pixels,
            Fourcc::Argb8888,
            (w, h),
            1,
            Transform::Normal,
            None,
        ),
    ))
}

pub(crate) fn clear(output: &Output) {
    if let Some(state) = output.user_data().get::<RefCell<Trail>>() {
        let mut state = state.borrow_mut();
        state.history.points.clear();
        state.history.last_frame = None;
    }
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn append<R: Renderer + ImportAll + ImportMem>(
    output: &Output,
    renderer: &mut R,
    elements: &mut Vec<CustomRenderElements<R>>,
    (effects, accent): (&Effects, u32),
    status: &CursorImageStatus,
    pos: Position,
    hotspot: Position,
    named: Option<&MemoryRenderBuffer>,
) where
    R::TextureId: Send + Clone + 'static,
{
    let mode = effects.cursor_mode;
    if mode == 0
        || effects.cursor_strength == 0
        || matches!(status, CursorImageStatus::Hidden)
        || !pos.x.is_finite()
        || !pos.y.is_finite()
        || output
            .user_data()
            .get::<FullscreenSurface>()
            .and_then(FullscreenSurface::get)
            .is_some()
    {
        clear(output);
        return;
    }
    let mut trail = output
        .user_data()
        .get_or_insert(RefCell::<Trail>::default)
        .borrow_mut();
    let duration = Duration::from_millis(u64::from(effects.cursor_duration.clamp(30, 300)));
    let path = trail.history.update(pos, Instant::now(), duration);
    if path.len() < 2 {
        return;
    }
    let strength = f64::from(effects.cursor_strength.min(100)) / 100.;
    let scale = Scale::from(output.current_scale().fractional_scale());
    if mode & 2 != 0 {
        let echo = |e| CustomRenderElements::Ghost(Ghost(Id::new(), e));
        let power = if mode == 3 { strength * 0.7 } else { strength };
        match status {
            CursorImageStatus::Named(_) => {
                // The nested backend delegates named pointers to its host. In
                // that case sample the local Xcursor theme for the echoes.
                #[cfg(all(feature = "winit", any(feature = "udev", feature = "xwayland")))]
                let fallback = if named.is_none() {
                    let theme = trail.theme.get_or_insert_with(crate::cursor::Cursor::load);
                    let (image, density) = theme.for_output(
                        status,
                        output.current_scale().integer_scale(),
                        Duration::ZERO,
                    );
                    Some((
                        MemoryRenderBuffer::from_slice(
                            &image.pixels_rgba,
                            Fourcc::Argb8888,
                            (image.width as i32, image.height as i32),
                            density,
                            Transform::Normal,
                            None,
                        ),
                        Position::from((image.xhot as f64, image.yhot as f64))
                            .downscale(density as f64),
                    ))
                } else {
                    None
                };
                #[cfg(all(feature = "winit", any(feature = "udev", feature = "xwayland")))]
                let (named, hotspot) = fallback
                    .as_ref()
                    .map(|(b, p)| (Some(b), *p))
                    .unwrap_or((named, hotspot));
                if let Some(buffer) = named {
                    copies(&path, power, |p, a| {
                        if let Ok(e) = MemoryRenderBufferRenderElement::from_buffer(
                            renderer,
                            (p - hotspot).to_physical(scale),
                            buffer,
                            Some(a),
                            None,
                            None,
                            Kind::Unspecified,
                        ) {
                            elements.push(echo(e.into()));
                        }
                    });
                }
            }
            CursorImageStatus::Surface(surface) => {
                // An app can provide an arbitrarily large surface tree. Do
                // not replicate unusual or oversized cursor trees.
                let small = elements.len() <= 4
                    && elements.iter().all(|e| {
                        let size = e.geometry(scale).size;
                        size.w <= 256 && size.h <= 256
                    });
                if small {
                    copies(&path, power, |p, a| {
                        let frames: Vec<PointerRenderElement<R>> =
                            render_elements_from_surface_tree(
                                renderer,
                                surface,
                                (p - hotspot).to_physical(scale).to_i32_round(),
                                scale,
                                a,
                                Kind::Unspecified,
                            );
                        elements.extend(frames.into_iter().map(echo));
                    });
                }
            }
            CursorImageStatus::Hidden => {}
        }
    }
    if mode & 1 != 0 {
        if let Some((start, buffer)) = ribbon(&path, strength, accent) {
            if let Ok(e) = MemoryRenderBufferRenderElement::from_buffer(
                renderer,
                start.to_physical(scale),
                &buffer,
                None,
                None,
                None,
                Kind::Unspecified,
            ) {
                elements.push(CustomRenderElements::Pointer(e.into()));
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    const D: Duration = Duration::from_millis(100);
    fn pos(x: f64) -> Position {
        (x, 30.).into()
    }

    #[test]
    fn pauses_warps_and_slow_precision_motion_leave_no_trail() {
        let start = Instant::now();
        let mut history = History::default();
        for i in 0..=50 {
            let at = start + Duration::from_millis(i * 10);
            assert!(history.update(pos(i as f64 * 0.2), at, D).is_empty());
        }
        let now = start + Duration::from_millis(510);
        assert!(history.update(pos(1400.), now, D).is_empty());
        let path = history.update(pos(1445.), now + Duration::from_millis(16), D);
        assert!(!path.is_empty());
        assert!(history
            .update(pos(1445.), now + Duration::from_millis(118), D)
            .is_empty());
        assert!(history
            .update(pos(1370.), now + Duration::from_secs(3), D)
            .is_empty());
    }

    #[test]
    fn echoes_fade_on_a_bounded_curved_path() {
        let start = Instant::now();
        let mut history = History::default();
        for i in 0..=100 {
            let now = start + Duration::from_millis(i);
            history.update((i as f64 * 5., (i as f64 * 0.1).sin() * 70.).into(), now, D);
        }
        let now = start + Duration::from_millis(101);
        let p = history.points[0].pos;
        let path = history.update(p, now, D);
        assert!(history.points.len() <= MAX_SAMPLES);
        assert!(path.last().unwrap().travel <= MAX_TRAVEL + 0.00001);
        let mut echoes = Vec::new();
        copies(&path, 1., |pt, a| echoes.push((pt, a)));
        assert!((2..=MAX_COPIES).contains(&echoes.len()));
        assert!(echoes.windows(2).all(|p| p[0].1 >= p[1].1));
        assert!(echoes
            .iter()
            .all(|(pt, a)| pt.y.abs() <= 70. && *a > 0. && *a < 1.));
        let path = history.update(p, now + Duration::from_millis(45), D);
        let mut fading = 0f32;
        copies(&path, 1., |_, a| fading = fading.max(a));
        assert!(fading > 0. && fading < echoes[0].1);
        assert!(history.update(p, now + D, D).is_empty());
    }

    #[test]
    #[ignore = "requires a surfaceless EGL display"]
    fn rendering_and_hiding_each_mode_clears_all_pixels() {
        use smithay::{
            backend::{
                egl::{native::EGLSurfacelessDisplay, EGLContext, EGLDisplay},
                renderer::{
                    damage::OutputDamageTracker,
                    gles::{GlesRenderbuffer, GlesRenderer},
                    Bind, ExportMem, Offscreen,
                },
            },
            output::{PhysicalProperties, Subpixel},
        };
        // SAFETY: Smithay owns the display, which never leaves this thread.
        let display = unsafe { EGLDisplay::new(EGLSurfacelessDisplay) }.unwrap();
        let context = EGLContext::new(&display).unwrap();
        let mut renderer = unsafe { GlesRenderer::new(context) }.unwrap();
        let out = Output::new(
            "test".into(),
            PhysicalProperties {
                size: (0, 0).into(),
                subpixel: Subpixel::Unknown,
                make: "Luma".into(),
                model: "test".into(),
            },
        );
        let mut target: GlesRenderbuffer = renderer
            .create_buffer(Fourcc::Abgr8888, (200, 64).into())
            .unwrap();
        let mut fb = renderer.bind(&mut target).unwrap();
        let shape = MemoryRenderBuffer::from_slice(
            &[255; 8 * 8 * 4],
            Fourcc::Argb8888,
            (8, 8),
            1,
            Transform::Normal,
            None,
        );
        for mode in 0..=3 {
            let mut tracker = OutputDamageTracker::new((200, 64), 1., Transform::Normal);
            let cfg = Effects {
                cursor_mode: mode,
                cursor_duration: 300,
                ..Default::default()
            };
            let mut items = vec![];
            let draw = |renderer: &mut GlesRenderer, items: &mut Vec<_>, status, x| {
                append(
                    &out,
                    renderer,
                    items,
                    (&cfg, 0x337788),
                    &status,
                    pos(x),
                    (2., 2.).into(),
                    Some(&shape),
                );
            };
            draw(
                &mut renderer,
                &mut items,
                CursorImageStatus::default_named(),
                10.,
            );
            assert!(items.is_empty());
            draw(
                &mut renderer,
                &mut items,
                CursorImageStatus::default_named(),
                165.,
            );
            assert_eq!(
                items
                    .iter()
                    .any(|i| matches!(i, CustomRenderElements::Ghost(_))),
                mode & 2 != 0
            );
            assert_eq!(
                items
                    .iter()
                    .any(|i| matches!(i, CustomRenderElements::Pointer(_))),
                mode & 1 != 0
            );
            for age in 0..2 {
                if age == 1 {
                    items.clear();
                    draw(&mut renderer, &mut items, CursorImageStatus::Hidden, 168.);
                    assert!(items.is_empty());
                }
                let _ = tracker
                    .render_output(&mut renderer, &mut fb, age, &items, [0.; 4])
                    .unwrap();
                let mapping = renderer
                    .copy_framebuffer(
                        &fb,
                        Rectangle::from_size((200, 64).into()),
                        Fourcc::Abgr8888,
                    )
                    .unwrap();
                let pixels = renderer.map_texture(&mapping).unwrap();
                let visible = pixels.chunks_exact(4).filter(|px| px[3] > 0).count();
                assert_eq!(visible > 0, age == 0 && mode != 0);
                assert!(pixels.chunks_exact(4).all(|px| px[3] < 255));
            }
        }
    }
}
