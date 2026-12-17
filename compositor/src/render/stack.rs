//! Build a reduced GPU-only copy in stacking order. Each pane gets only the
//! completed layers below it. Skip the whole pass on cursor-only frames.
use super::{
    material::{GlassRenderer, Sample},
    OutputRenderElements as Out,
};
use crate::shell::WindowRenderElement;
use smithay::{
    backend::{
        allocator::Fourcc,
        renderer::{
            element::{Element, Id, RenderElement},
            gles::{ffi, GlesRenderbuffer},
            utils::CommitCounter,
            Frame, ImportAll, ImportMem, Offscreen, Texture,
        },
    },
    utils::{Buffer, Physical, Rectangle, Scale, Size, Transform},
};
use std::collections::HashMap;
type Rect = Rectangle<i32, Physical>;
type Extent = Size<i32, Physical>;
type Item<R> = Out<R, WindowRenderElement<R>>;

#[derive(PartialEq, Clone)]
struct Stamp {
    id: Id,
    commit: CommitCounter,
    rect: Rect,
    src: Rectangle<f64, Buffer>,
    transform: Transform,
    alpha: f32,
}
struct Entry {
    lower: Vec<Stamp>,
    stamp: Stamp,
    sample: Sample,
    revision: CommitCounter,
    pane: super::material::Backdrop,
    color: [f32; 4],
    optics: [f32; 4],
}
#[derive(Default)]
pub(super) struct Cache {
    entries: HashMap<Id, Entry>,
    scratch: Option<GlesRenderbuffer>,
    serial: CommitCounter,
}
fn reduce(rect: Rect, full: Extent, small: Extent) -> Rect {
    let scale = |n: i32, d: i32, r: i32| (n as f64 * r as f64 / d as f64).round() as i32;
    let x = |v| scale(v, full.w, small.w);
    let y = |v| scale(v, full.h, small.h);
    let a = x(rect.loc.x);
    let b = y(rect.loc.y);
    Rect::new(
        (a, b).into(),
        (
            (x(rect.loc.x + rect.size.w) - a).max(1),
            (y(rect.loc.y + rect.size.h) - b).max(1),
        )
            .into(),
    )
}
fn grab<R: GlassRenderer>(frame: &mut R::Frame<'_, '_>, sample: &Sample, rect: Rect) -> bool {
    R::with_frame(frame, |f| {
        f.with_context(|gl| {
            let mut previous = 0;
            // SAFETY: the texture was created on this renderer, matches the
            // clipped source size and is never used as a draw target. A copied
            // region is not sampled until after the ordered GL copy. Restore
            // Smithay's binding. No CPU readback or untrusted texture handles.
            unsafe {
                gl.GetIntegerv(ffi::TEXTURE_BINDING_2D, &mut previous);
                gl.BindTexture(ffi::TEXTURE_2D, sample.texture.tex_id());
                for param in [ffi::TEXTURE_WRAP_S, ffi::TEXTURE_WRAP_T] {
                    gl.TexParameteri(ffi::TEXTURE_2D, param, ffi::CLAMP_TO_EDGE as i32);
                }
                for param in [ffi::TEXTURE_MIN_FILTER, ffi::TEXTURE_MAG_FILTER] {
                    gl.TexParameteri(ffi::TEXTURE_2D, param, ffi::LINEAR as i32);
                }
                gl.CopyTexSubImage2D(
                    ffi::TEXTURE_2D,
                    0,
                    0,
                    0,
                    rect.loc.x,
                    rect.loc.y,
                    rect.size.w,
                    rect.size.h,
                );
                gl.BindTexture(ffi::TEXTURE_2D, previous as u32);
                gl.GetError() == ffi::NO_ERROR
            }
        })
        .unwrap_or(false)
    })
}
impl Cache {
    pub(super) fn refresh<R: GlassRenderer + ImportAll + ImportMem>(
        &mut self,
        renderer: &mut R,
        items: &mut [Item<R>],
        extent: Extent,
        scale: Scale<f64>,
    ) where
        R::TextureId: Clone + 'static,
    {
        if !self.build(renderer, items, extent, scale) {
            self.entries.clear();
            self.scratch = None;
            for item in items {
                if let Out::Motion(e) = item {
                    e.material = None;
                    e.revision = None;
                }
            }
            tracing::warn!("Live glass unavailable, retaining regular surfaces");
        }
    }
    fn build<R: GlassRenderer + ImportAll + ImportMem>(
        &mut self,
        renderer: &mut R,
        items: &mut [Item<R>],
        extent: Extent,
        scale: Scale<f64>,
    ) -> bool
    where
        R::TextureId: Clone + 'static,
    {
        let count = items
            .iter()
            .filter(|e| matches!(e,Out::Motion(m) if m.material.is_some()))
            .count();
        if count == 0 || extent.is_empty() {
            self.entries.clear();
            self.scratch = None;
            return true;
        }
        // Bound both frame bandwidth and memory even with many stacked clients.
        let budget = 610000f64.min(9500000. / count as f64);
        let ratio = (budget / (extent.w as f64 * extent.h as f64))
            .sqrt()
            .min(0.5);
        let size: Extent = (
            ((extent.w as f64 * ratio).round() as i32).max(1),
            ((extent.h as f64 * ratio).round() as i32).max(1),
        )
            .into();
        let mut pending = HashMap::new();
        let mut stack: Vec<Stamp> = Vec::new();
        let mut old = std::mem::take(&mut self.entries);
        for (index, element) in items.iter_mut().enumerate().rev() {
            let mut stamp = Stamp {
                id: element.id().clone(),
                commit: element.current_commit(),
                rect: element.geometry(scale),
                src: element.src(),
                transform: element.transform(),
                alpha: element.alpha(),
            };
            if let Out::Motion(m) = element {
                if let Some(mat) = &mut m.material {
                    let Some(visible) = stamp.rect.intersection(Rect::from_size(extent)) else {
                        continue;
                    };
                    let Some(area) =
                        reduce(visible, extent, size).intersection(Rect::from_size(size))
                    else {
                        continue;
                    };
                    let crop = [
                        area.loc.x as f32 / size.w as f32,
                        area.loc.y as f32 / size.h as f32,
                        area.size.w as f32 / size.w as f32,
                        area.size.h as f32 / size.h as f32,
                    ];
                    let lower: Vec<_> = stack
                        .iter()
                        .filter(|s| s.rect.overlaps(visible))
                        .cloned()
                        .collect();
                    let previous = old.remove(&stamp.id);
                    let res = area.size.to_logical(1).to_buffer(1, Transform::Normal);
                    let dirty = previous.as_ref().is_none_or(|p| {
                        p.lower != lower || p.sample.crop != crop || p.sample.texture.size() != res
                    });
                    let changed = dirty
                        || previous.as_ref().is_none_or(|p| {
                            p.stamp != stamp
                                || p.pane != mat.background
                                || p.color != mat.color
                                || p.optics != mat.optics
                        });
                    let revision = if changed {
                        self.serial.increment();
                        self.serial
                    } else {
                        previous.as_ref().unwrap().revision
                    };
                    let texture = match previous {
                        Some(p) if p.sample.texture.size() == res => p.sample.texture,
                        _ => match renderer.gles().create_buffer(Fourcc::Abgr8888, res) {
                            Ok(t) => t,
                            Err(_) => return false,
                        },
                    };
                    mat.sample = Some(Sample {
                        texture: texture.clone(),
                        crop,
                    });
                    m.revision = Some(revision);
                    if dirty {
                        pending.insert(index, area);
                    }
                    self.entries.insert(
                        stamp.id.clone(),
                        Entry {
                            stamp: stamp.clone(),
                            lower,
                            revision,
                            sample: Sample { texture, crop },
                            color: mat.color,
                            pane: mat.background,
                            optics: mat.optics,
                        },
                    );
                    stamp.commit = revision;
                }
            }
            stack.push(stamp);
        }
        let Some(&last) = pending.keys().min() else {
            return true;
        };
        let pixels = size.to_logical(1).to_buffer(1, Transform::Normal);
        if self.scratch.as_ref().is_none_or(|t| t.size() != pixels) {
            self.scratch = renderer.create_buffer(Fourcc::Abgr8888, pixels).ok();
        }
        let Some(target) = &mut self.scratch else {
            return false;
        };
        let Ok(mut fb) = renderer.bind(target) else {
            return false;
        };
        let Ok(mut frame) = renderer.render(&mut fb, size, Transform::Normal) else {
            return false;
        };
        if frame
            .clear(crate::drawing::CLEAR_COLOR, &[Rect::from_size(size)])
            .is_err()
        {
            return false;
        }
        for (i, item) in items.iter().enumerate().rev() {
            if let Some(area) = pending.get(&i) {
                let Out::Motion(m) = item else {
                    return false;
                };
                let Some(sample) = m.material.as_ref().and_then(|m| m.sample.as_ref()) else {
                    return false;
                };
                if !grab::<R>(&mut frame, sample, *area) {
                    return false;
                }
            }
            if i == last {
                break;
            }
            let dst = reduce(item.geometry(scale), extent, size);
            if !dst.overlaps(Rect::from_size(size)) {
                continue;
            }
            if item
                .draw(
                    &mut frame,
                    item.src(),
                    dst,
                    &[Rect::from_size(dst.size)],
                    &[],
                )
                .is_err()
            {
                return false;
            }
        }
        frame.finish().is_ok()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::render::material::{Backdrop, Material, MotionElement, Source};
    use smithay::backend::{
        egl::{native::EGLSurfacelessDisplay, EGLContext, EGLDisplay},
        renderer::{
            element::{texture::TextureRenderElement, Kind},
            gles::GlesRenderer,
            Bind, ExportMem, Renderer,
        },
    };
    #[test]
    #[ignore = "requires surfaceless EGL (Mesa llvmpipe works)"]
    fn live_stack_reacts_to_lower_clients_but_preserves_ink_and_clear_pixels() {
        // SAFETY: the test thread exclusively owns this surfaceless context.
        let display = unsafe { EGLDisplay::new(EGLSurfacelessDisplay) }.unwrap();
        let context = EGLContext::new(&display).unwrap();
        let mut r = unsafe { GlesRenderer::new(context) }.unwrap();
        let shader = crate::render::material::compile(&mut r).expect("glass shader");
        let mut cache = Cache::default();
        let size: Extent = (96, 96).into();
        let ctx = r.context_id();
        let fmt = Fourcc::Abgr8888;
        let pixels = (96, 96).into();
        let mut target: GlesRenderbuffer = r.create_buffer(fmt, pixels).unwrap();
        let face = Id::new();
        let mut rev = None;
        let mut last = 0;
        let mut rear_id = Id::new();
        for (step, rgb) in [
            [210, 8, 8, 255],
            [8, 210, 8, 255],
            [8, 8, 210, 255],
            [184, 12, 8, 255],
            [184, 12, 8, 255],
        ]
        .iter()
        .enumerate()
        {
            let mut input = Vec::new();
            for _ in 0..96 {
                input.extend([0u8; 4].repeat(16));
                input.extend([15u8, 18, 22, 255].repeat(64));
                input.extend([255u8; 4].repeat(16));
            }
            let mk = |r: &mut GlesRenderer, id: Id, p: &[u8]| {
                TextureRenderElement::from_static_texture(
                    id,
                    ctx.clone(),
                    (0., 0.),
                    r.import_memory(p, fmt, pixels, false).unwrap(),
                    1,
                    Transform::Normal,
                    Some(1.),
                    None,
                    None,
                    None,
                    Kind::Unspecified,
                )
            };
            let mut low = rgb.repeat(96 * 96);
            // Use an opaque black reference. A transparent texel would
            // instead pick up the compositor's fallback clear color.
            low[96 * 48 * 4..].copy_from_slice(&[0u8, 0, 0, 255].repeat(96 * 48));
            if step < 4 {
                rear_id = Id::new();
            }
            let rear = mk(&mut r, rear_id.clone(), &low);
            let front = mk(&mut r, face.clone(), &input);
            let mat = Material {
                shader: shader.clone(),
                color: [0.3, 0.1, 0.7, 0.9],
                sample: None,
                background: Backdrop {
                    region: [0., 0., 1., 1.],
                    pane: [96., 96., 12., 1.],
                },
                optics: [0.3, 0.7, if step >= 3 { 0. } else { 1. }, 0.],
            };
            let mut items: Vec<Item<GlesRenderer>> = vec![
                Out::Motion(MotionElement::new(Source::Test(front), Some(mat))),
                Out::Card(rear),
            ];
            cache.refresh(&mut r, &mut items, size, 1.0.into());
            assert!(!cache.entries.is_empty());
            let next = items[0].current_commit();
            if step == 4 {
                assert_eq!(rev, Some(next), "identical lower stack was invalidated");
                assert!(items[0].damage_since(1.0.into(), rev).is_empty());
                continue;
            }
            assert_ne!(rev, Some(next));
            assert!(!items[0].damage_since(1.0.into(), rev).is_empty());
            rev = Some(next);
            let mut fb = r.bind(&mut target).unwrap();
            let damage = [Rect::from_size(size)];
            let mut frame = r.render(&mut fb, size, Transform::Normal).unwrap();
            frame.clear([0.; 4].into(), &damage).unwrap();
            for e in items.iter().rev() {
                e.draw(&mut frame, e.src(), damage[0], &damage, &[])
                    .unwrap();
            }
            let _ = frame.finish().unwrap();
            let map = r
                .copy_framebuffer(&fb, Rectangle::from_size(pixels), fmt)
                .unwrap();
            let data = r.map_texture(&map).unwrap();
            let read = |x: usize, y: usize| &data[(y * 96 + x) * 4..(y * 96 + x + 1) * 4];
            let top = read(48, 23);
            let lower = read(48, 76);
            let ch = step % 3;
            assert!(
                top[ch] > lower[ch] + 25,
                "source did not change: {top:?}, {lower:?}"
            );
            assert!(top[ch] > top[(ch + 1) % 3] + 22, "wrong layer: {top:?}");
            assert_eq!(read(6, 23), rgb, "transparent area tinted");
            assert_eq!(read(89, 23), [255; 4], "text tinted");
            if step == 0 {
                last = top[0];
            }
            if step == 3 {
                assert!(top[0] < last, "native and external strength");
            }
        }
    }
}
