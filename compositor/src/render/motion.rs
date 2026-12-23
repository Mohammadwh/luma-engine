//! A short-lived presentation transform. Input, the real client geometry and its
//! protocol state always stay under the control of the window manager.
use super::{
    corners::Clip,
    material::{self, Backdrop, GlassRenderer, Material, MotionElement, Paint, Source},
    OutputRenderElements as Out,
};
use crate::{
    effects::Effects,
    session::tasks,
    render::shader,
    shell::{FullscreenSurface, WindowElement, WindowRenderElement},
    state::{AnvilState, Backend},
};
use smithay::{
    backend::renderer::{
        element::{
            solid::SolidColorRenderElement,
            surface::{WaylandSurfaceRenderElement, WaylandSurfaceTexture},
            texture::TextureRenderElement,
            utils::{Relocate, RelocateRenderElement, RescaleRenderElement},
            AsRenderElements, Element, Id, Kind, RenderElement, UnderlyingStorage, Wrap,
        },
        gles::{GlesTexProgram, GlesTexture},
        utils::Buffer as HeldBuffer,
        Color32F, ContextId, ImportAll, ImportMem, Renderer, Texture,
    },
    desktop::{
        layer_map_for_output, utils::with_surfaces_surface_tree, PopupManager,
        space::{Space, SpaceElement, SpaceRenderElements},
    },
    output::Output,
    utils::{Logical, Physical, Rectangle, Scale, Size, Transform},
    wayland::shell::wlr_layer::Layer,
};
use std::{
    cell::RefCell,
    collections::{HashMap, HashSet},
    time::{Duration, Instant},
};
type Rect = Rectangle<i32, Physical>;
type Extent = Size<i32, Physical>;
type SceneElement<R> = Out<R, WindowRenderElement<R>>;

#[derive(Default)]
struct FrameConfig {
    cfg: Effects,
    zoom: Option<(smithay::utils::Point<i32, Physical>, f64)>,
    accent: u32,
    desk: u8,
    hidden: HashSet<u32>,
    epoch: u64,
    fullscreen: bool,
    now: Option<Instant>,
}
pub(crate) fn prepare<B: Backend>(output: &Output, state: &AnvilState<B>) {
    let mut data = output
        .user_data()
        .get_or_insert(|| RefCell::new(FrameConfig::default()))
        .borrow_mut();
    let fullscreen = output
        .user_data()
        .get::<FullscreenSurface>()
        .and_then(|f| f.get())
        .is_some();
    if state.desk_number() != data.desk || data.fullscreen != fullscreen {
        data.epoch = data.epoch.wrapping_add(1);
    }
    data.zoom = if state.policy.zoom == 0 || crate::lock::active() {
        None
    } else {
        state.space.output_geometry(output).and_then(|geo| {
            let pos = state.pointer.current_location();
            if !geo.contains(pos.to_i32_floor()) { return None; }
            let origin = (pos - geo.loc.to_f64()).to_physical_precise_round(output.current_scale().fractional_scale());
            Some((origin, 1.0 + f64::from(state.policy.zoom) * 0.25))
        })
    };
    data.now = Some(Instant::now());
    data.desk = state.desk_number();
    data.fullscreen = fullscreen;
    data.cfg = state.effects;
    data.accent = state.input_preferences.accent;
    data.hidden.clear();
    if data.cfg.animations {
        data.hidden.extend(state.policy.minimized_ids());
    }
}

type Program = RefCell<Option<(ContextId<GlesTexture>, u64, Option<GlesTexProgram>)>>;

/// A failed candidate is remembered so it cannot trigger compilation on
/// every frame. A new GL context must never reuse the old context's handle.
fn update_program(
    slot: &mut Option<(ContextId<GlesTexture>, u64, Option<GlesTexProgram>)>,
    renderer: &mut impl GlassRenderer,
    candidate: &shader::Revision,
) -> bool {
    let context = renderer.gles().context_id();
    if let Some((id, revision, current)) = slot {
        if *id == context {
            if *revision == candidate.number { return false; }
            *revision = candidate.number;
            let Some(replacement) = material::compile_source(renderer, &candidate.source)
                else { return false; };
            *current = Some(replacement);
            return true;
        }
    }
    let initial = material::compile_source(renderer, &candidate.source)
        .or_else(|| if candidate.source != shader::BUILTIN { material::compile(renderer) } else { None });
    *slot = Some((context, candidate.number, initial));
    true
}

/// Compile once for each GL context and revision before binding a framebuffer.
pub(crate) fn prepare_shader<R: GlassRenderer>(output: &Output, renderer: &mut R) {
    let Some(data) = output.user_data().get::<RefCell<FrameConfig>>() else {
        return;
    };
    let frame = data.borrow();
    if frame.fullscreen || crate::lock::active() || (!frame.cfg.glass && frame.cfg.bar_finish != 3)
    {
        return;
    }
    drop(frame);
    let context = renderer.gles().context_id();
    let mut program = output
        .user_data()
        .get_or_insert(Program::default)
        .borrow_mut();
    let previous = program.as_ref().filter(|p| p.0 == context).map(|p| p.1);
    if let Some(candidate) = shader::changed(previous) {
        if update_program(&mut program, renderer, &candidate) {
            let mut frame = data.borrow_mut();
            frame.epoch = frame.epoch.wrapping_add(1);
        }
    }
}

#[derive(Clone, Copy, PartialEq)]
enum Event {
    Open,
    Close,
    Restore,
    Minimize,
    Switch,
    Resize,
}
#[derive(Clone, Copy)]
struct Transition {
    event: Event,
    style: u8,
    began: Instant,
    span: Duration,
    from: Rect,
    // Pixel geometry and alpha of the last frame seen before a reversal.
    handoff: Option<Pose>,
}
#[derive(Clone, Copy, Debug, PartialEq)]
struct Pose {
    rect: Rect,
    alpha: f32,
}

fn scaled(rect: Rect, x: f64, y: f64, dx: f64, dy: f64) -> Rect {
    let w = (rect.size.w as f64 * x).round().max(1.) as i32;
    let h = (rect.size.h as f64 * y).round().max(1.) as i32;
    Rect::new(
        (
            rect.loc.x + (rect.size.w - w) / 2 + dx.round() as i32,
            rect.loc.y + (rect.size.h - h) / 2 + dy.round() as i32,
        )
            .into(),
        (w, h).into(),
    )
}
fn lerp(a: Rect, b: Rect, q: f64) -> Rect {
    let f = |x: i32, y: i32| (x as f64 + (y as f64 - x as f64) * q).round() as i32;
    Rect::new(
        (f(a.loc.x, b.loc.x), f(a.loc.y, b.loc.y)).into(),
        (f(a.size.w, b.size.w).max(1), f(a.size.h, b.size.h).max(1)).into(),
    )
}
impl Event {
    fn style(self, cfg: &Effects) -> Option<u8> {
        let style = match self {
            Event::Open => cfg.window_open,
            Event::Close => cfg.window_close,
            Event::Restore | Event::Minimize => cfg.window_minimize,
            Event::Switch | Event::Resize => cfg.window_switch,
        };
        (cfg.animations && style != 0).then_some(style)
    }
}
impl Transition {
    fn new(event: Event, from: Rect, now: Instant, cfg: &Effects) -> Option<Self> {
        let style = event.style(cfg)?;
        let ms = match event {
            Event::Switch => 140,
            Event::Resize => 210,
            _ if style == 4 => 360,
            _ if style == 6 => 270,
            Event::Open if style == 7 => 285,
            Event::Close if style == 7 => 205,
            Event::Open if style == 8 => 220,
            Event::Close if style == 8 => 175,
            Event::Close => 165,
            _ => 215,
        };
        let span = Duration::from_millis(ms * 100 / cfg.motion_speed.max(1) as u64);
        Some(Self {
            event,
            style,
            began: now,
            span,
            from,
            handoff: None,
        })
    }
    fn resume(mut self, pose: Pose) -> Self {
        self.handoff = Some(pose);
        self
    }
    fn sample(&self, now: Instant, rect: Rect, extent: Extent, edge: u8) -> Option<Pose> {
        let t = now.saturating_duration_since(self.began).as_secs_f64() / self.span.as_secs_f64();
        if t >= 1. {
            return None;
        }
        let exiting = matches!(self.event, Event::Close | Event::Minimize);
        let progress = if self.style == 7 || self.style == 8 {
            // Smooth acceleration at the start and a zero-velocity landing.
            let f = if exiting { 1. - t } else { t };
            f * f * (3. - 2. * f)
        } else if exiting {
            1. - t * t
        } else {
            1. - (1. - t).powi(3)
        };
        // A quick restore should return from the visible frame, not jump
        // to a taskbar anchor that the minimize animation never reached.
        if let Some(start) = self.handoff.filter(|_| !exiting) {
            return Some(Pose {
                rect: lerp(start.rect, rect, progress),
                alpha: start.alpha + (1. - start.alpha) * progress as f32,
            });
        }
        let origin = self.handoff.unwrap_or(Pose { rect, alpha: 1. });
        let rect = origin.rect;
        let q = if self.style == 4 && !exiting {
            1. - (1. - t).powi(4) * (t * 9.).cos()
        } else {
            progress
        };
        let switch = self.event == Event::Switch;
        let alpha = if switch {
            0.82 + progress * 0.18
        } else if self.event == Event::Resize {
            1.
        } else if self.style == 7 || self.style == 8 {
            progress.max(0.01)
        } else {
            (progress * 1.4).clamp(0.01, 1.)
        };
        let d = (1. - q) * if switch { 0.22 } else { 1. };
        let (cx, cy) = (
            (rect.loc.x + rect.size.w / 2) as f64,
            (rect.loc.y + rect.size.h / 2) as f64,
        );
        let (x, y) = match edge {
            1 => (0., -1.),
            2 => (-1., 0.),
            3 => (1., 0.),
            _ => (0., 1.),
        };
        let rect = match (self.event, self.style) {
            (Event::Resize, _) => lerp(self.from, rect, q.clamp(0., 1.)),
            (_, 1) => rect,
            (_, 3) => scaled(rect, 1., 1., x * 66. * d, y * 66. * d),
            (_, 5) => scaled(rect, 1. - d.powi(4) * 0.97, (1. - d).powi(3), 0., 0.),
            (_, 6) => {
                let tx = (1. + x) * extent.w as f64 / 2.;
                let ty = (1. + y) * extent.h as f64 / 2.;
                let curve = d * (1. - d) * 0.55;
                scaled(
                    rect,
                    1. - 0.86 * d,
                    1. - 0.92 * d,
                    (tx - cx) * (d - curve * y.abs()),
                    (ty - cy) * (d - curve * x.abs()),
                )
            }
            // Lift rises from beneath the target and sinks on dismissal.
            // Scale travel with the window, capping it on tall displays.
            (_, 7) => {
                let travel = (rect.size.h as f64 * 0.13).clamp(20., 96.);
                let scale = 1. - d * 0.055;
                scaled(rect, scale, scale, 0., d * travel)
            }
            // Focus approaches from the viewer, the opposite of Zoom.
            (_, 8) => {
                let scale = 1. + d * 0.105;
                scaled(rect, scale, scale, 0., 0.)
            }
            _ => scaled(rect, 1. - 0.18 * d, 1. - 0.18 * d, 0., 0.),
        };
        Some(Pose {
            rect,
            alpha: (alpha as f32 * origin.alpha).max(0.0001),
        })
    }
}

// Reuse already imported client textures for a closing window. Keep the
// corresponding buffer alive through the last draw. Never copy pixels to RAM.
enum Saved<T> {
    Texture {
        rect: Rect,
        texture: T,
        _buffer: HeldBuffer,
        source: Rectangle<f64, Logical>,
        transform: Transform,
        alpha: f32,
    },
    // Compositor-drawn title bars and single-pixel Wayland surfaces have
    // no GL texture to retain. Keep their fill geometry in stacking order.
    Solid(Rect, Color32F),
}
struct Ghost<T> {
    maximized: bool,
    id: u32,
    transition: Transition,
    drawn: Pose,
    parts: Vec<(Id, Saved<T>)>,
}
struct Track<T> {
    rect: Rect,
    maximized: bool,
    transition: Option<Transition>,
    drawn: Pose,
    saved: Vec<Saved<T>>,
}
struct Scene<T: Texture + 'static> {
    context: ContextId<T>,
    epoch: u64,
    extent: Extent,
    scale: Scale<f64>,
    tracks: HashMap<u32, Track<T>>,
    visible: HashSet<u32>,
    hidden: HashSet<u32>,
    top: Option<u32>,
    ghosts: Vec<Ghost<T>>,
    cache: super::stack::Cache,
}

// Fullscreen and lock both bypass compose(). Drop old client buffers and
// glass resources immediately, and never replay a hidden window on return.
pub(super) fn discard<T: Texture + 'static>(output: &Output) {
    if let Some(store) = output.user_data().get::<RefCell<Option<Scene<T>>>>() {
        *store.borrow_mut() = None;
    }
}

fn mapped_part(from: Rect, to: Rect, part: Rect) -> Rect {
    let x = to.size.w as f64 / from.size.w.max(1) as f64;
    let y = to.size.h as f64 / from.size.h.max(1) as f64;
    Rect::new(
        (
            to.loc.x + ((part.loc.x - from.loc.x) as f64 * x).round() as i32,
            to.loc.y + ((part.loc.y - from.loc.y) as f64 * y).round() as i32,
        )
            .into(),
        (
            (part.size.w as f64 * x).round().max(1.) as i32,
            (part.size.h as f64 * y).round().max(1.) as i32,
        )
            .into(),
    )
}

fn color(rgb: u32, strength: u8) -> [f32; 4] {
    let c = |s: u32| ((rgb >> s) & 255) as f32 / 255.;
    [c(16), c(8), c(0), strength as f32 / 100.]
}

// A clipped window has one continuous optical boundary. The input crop is
// clipped per output, but the lens is defined in the original window frame.
fn backdrop(rect: Rect, extent: Extent, scale: Scale<f64>, radius: u8) -> Backdrop {
    let width = extent.w as f32;
    let height = extent.h as f32;
    let w = rect.size.w as f32 / scale.x as f32;
    let h = rect.size.h as f32 / scale.y as f32;
    let radius = f32::from(radius).min(w.min(h) * 0.5);
    Backdrop {
        region: [
            rect.loc.x as f32 / width,
            rect.loc.y as f32 / height,
            rect.size.w as f32 / width,
            rect.size.h as f32 / height,
        ],
        pane: [w, h, radius, scale.x as f32],
    }
}

// Unknown app IDs are external. Re-evaluate when drawing, since an XDG
// client can provide or change its app ID after the first commit.
fn luma_app(id: Option<&str>) -> bool {
    matches!(
        id,
        Some(
            "luma-settings"
                | "luma-files"
                | "luma-photos"
                | "luma-wallpaper"
                | "luma-file-chooser"
                | "luma-shell"
                | "luma-terminal"
        )
    )
}

fn window_radius(cfg: &Effects, maximized: bool) -> u8 {
    if maximized {
        0
    } else {
        cfg.radius
    }
}

// Smithay includes XDG popups in a window's render list. They have their
// own bounds, including any subsurfaces, and can cross the parent's edge.
fn popup_parts(window: &WindowElement) -> Vec<Id> {
    let mut ids = Vec::new();
    if let Some(top) = window.0.toplevel() {
        for (popup, _) in PopupManager::popups_for_surface(top.wl_surface()) {
            with_surfaces_surface_tree(popup.wl_surface(), |surface, _| {
                ids.push(Id::from(surface));
            });
        }
    }
    ids
}

pub(super) fn compose<R: GlassRenderer + ImportAll + ImportMem>(
    output: &Output,
    space: &Space<WindowElement>,
    renderer: &mut R,
    out: &mut Vec<SceneElement<R>>,
) -> bool
where
    R::TextureId: Clone + 'static,
{
    let Some(config) = output.user_data().get::<RefCell<FrameConfig>>() else {
        return false;
    };
    let frame = config.borrow();
    let cfg = &frame.cfg;
    let mut store = output
        .user_data()
        .get_or_insert(|| RefCell::new(None::<Scene<R::TextureId>>))
        .borrow_mut();
    if cfg.radius == 0 && !cfg.glass && cfg.bar_finish != 3 && !cfg.animations {
        *store = None;
        return false;
    }
    let Some(screen) = space.output_geometry(output) else {
        return false;
    };
    let scale: Scale<f64> = output.current_scale().fractional_scale().into();
    let extent = screen.size.to_physical_precise_round(scale);
    let now = frame.now.unwrap_or_else(Instant::now);
    let context = renderer.context_id();
    let reset = store.as_ref().is_none_or(|s| {
        s.context != context || s.epoch != frame.epoch || s.extent != extent || s.scale != scale
    });
    if reset {
        *store = Some(Scene {
            context,
            epoch: frame.epoch,
            extent,
            scale,
            tracks: HashMap::new(),
            visible: HashSet::new(),
            hidden: HashSet::new(),
            top: None,
            ghosts: Vec::new(),
            cache: Default::default(),
        })
    }
    let scene = store.as_mut().unwrap();
    let shader = output
        .user_data()
        .get::<Program>()
        .and_then(|slot| slot.borrow().as_ref().and_then(|p| p.2.clone()));
    let color = color(frame.accent, cfg.glass_strength);

    // Leave cursors, the switcher and the snap assistant out of the scene.
    let base = out.len();
    let material_for = |rect: Rect, radius: u8, layer: bool| {
        let background = backdrop(rect, extent, scale, radius);
        shader.as_ref().map(|shader| Material {
            shader: shader.clone(),
            background,
            color,
            sample: None,
            optics: [
                cfg.glass_frost as f32 * 0.01,
                cfg.glass_rim as f32 * 0.01,
                if layer { 1. } else { 0. },
            ],
        })
    };
    let mut lower = Vec::new();
    {
        let layers = layer_map_for_output(output);
        for layer in layers.layers().rev() {
            let Some(geo) = layers.layer_geometry(layer) else {
                continue;
            };
            let surfaces = AsRenderElements::<R>::render_elements::<WaylandSurfaceRenderElement<R>>(
                layer,
                renderer,
                geo.loc.to_physical_precise_round(scale),
                scale,
                1.0,
            );
            if matches!(layer.layer(), Layer::Bottom | Layer::Background) {
                lower.extend(surfaces);
            } else {
                let bar = layer.namespace() == "luma-bar";
                let glass = shader.is_some()
                    && ((bar && cfg.bar_finish == 3)
                        || (cfg.glass
                            && matches!(
                                layer.namespace(),
                                "luma-bar"
                                    | "luma-overlay"
                                    | "luma-previews"
                                    | "luma-notifications"
                            )));
                for e in surfaces {
                    let bounds = e.geometry(scale);
                    if glass && !bounds.is_empty() {
                        out.push(Out::Motion(MotionElement::new(
                            Source::Layer(e),
                            material_for(bounds, cfg.radius, true),
                        )));
                    } else {
                        out.push(Out::Space(SpaceRenderElements::Surface(e)));
                    }
                }
            }
        }
    }
    let mut visible = HashSet::new();
    let mut top = None;
    for w in space.elements().rev().filter(|w| w.is_task()) {
        // A new toplevel can exist for several frames before attaching
        // its first buffer. It has not yet appeared on any display.
        let Some(bounds) = space.element_bbox(w).filter(|r| !r.is_empty()) else {
            continue;
        };
        let id = tasks::id(w);
        if bounds.overlaps(screen) {
            top.get_or_insert(id);
        }
        visible.insert(id);
    }
    let switched = top != scene.top && scene.top.is_some_and(|id| visible.contains(&id));
    scene.top = top;
    scene.tracks.retain(|&id, track| {
        if visible.contains(&id) {
            return true;
        }
        let event = if frame.hidden.contains(&id) {
            Event::Minimize
        } else {
            Event::Close
        };
        if !track.saved.is_empty() {
            if let Some(transition) = Transition::new(event, track.rect, now, cfg) {
                scene.ghosts.push(Ghost {
                    maximized: track.maximized,
                    id,
                    transition: transition.resume(track.drawn),
                    drawn: track.drawn,
                    parts: track.saved.drain(..).map(|s| (Id::new(), s)).collect(),
                });
            }
        }
        false
    });
    let mut returning = HashMap::new();
    scene.ghosts.retain_mut(|ghost| {
        if ghost.transition.event.style(cfg).is_none() {
            return false;
        }
        let from = ghost.transition.from;
        let Some(pose) = ghost.transition.sample(now, from, extent, cfg.bar_edge) else {
            return false;
        };
        if visible.contains(&ghost.id) {
            returning.insert(ghost.id, ghost.drawn);
            return false;
        }
        ghost.drawn = pose;
        let radius = f64::from(window_radius(cfg, ghost.maximized)) * scale.x;
        for (id, part) in &ghost.parts {
            let (part_rect, texture, source, transform, alpha) = match part {
                Saved::Solid(bounds, color) => {
                    let rect = mapped_part(from, pose.rect, *bounds);
                    let color = *color * pose.alpha;
                    let solid = SolidColorRenderElement::new(
                        id.clone(),
                        rect,
                        0usize,
                        color,
                        Kind::Unspecified,
                    );
                    if let Some(clip) = Clip::new(pose.rect, rect, radius) {
                        let mut item = MotionElement::new(Source::Solid(solid), None);
                        item.corners = Some((clip, Paint::Solid(color)));
                        out.push(Out::Motion(item));
                    } else {
                        out.push(Out::Dim(solid));
                    }
                    continue;
                }
                Saved::Texture {
                    rect,
                    texture,
                    source,
                    transform,
                    alpha,
                    ..
                } => (*rect, texture, *source, *transform, *alpha),
            };
            let rect = mapped_part(from, pose.rect, part_rect);
            let size = rect.size.to_f64().to_logical(scale).to_i32_round();
            if size.is_empty() {
                continue;
            }
            let snapshot = TextureRenderElement::from_static_texture(
                id.clone(),
                renderer.context_id(),
                rect.loc.to_f64(),
                texture.clone(),
                1,
                transform,
                Some(pose.alpha * alpha),
                Some(source),
                Some(size),
                None,
                Kind::Unspecified,
            );
            if let Some(clip) = Clip::new(pose.rect, snapshot.geometry(scale), radius) {
                let mut item = MotionElement::new(Source::Snapshot(snapshot), None);
                item.corners = Some((clip, Paint::Texture(texture.clone())));
                out.push(Out::Motion(item));
            } else {
                out.push(Out::Card(snapshot));
            }
        }
        true
    });
    for window in space.elements().rev() {
        let Some(loc) = space.element_location(window) else {
            continue;
        };
        let id = tasks::id(window);
        if !space
            .element_bbox(window)
            .is_some_and(|r| r.overlaps(screen))
        {
            scene.tracks.remove(&id);
            continue;
        }
        let geo = window.geometry();
        let render_loc = (loc - screen.loc - geo.loc).to_physical_precise_round(scale);
        let rect = Rect::new(
            (loc - screen.loc).to_physical_precise_round(scale),
            geo.size.to_physical_precise_round(scale),
        );
        if !window.is_task() || rect.is_empty() {
            let normal = AsRenderElements::<R>::render_elements::<WindowRenderElement<R>>(
                window, renderer, render_loc, scale, 1.,
            );
            out.extend(normal.into_iter().map(|e| Out::Window(Wrap::from(e))));
            continue;
        }
        let max = window.maximized();
        let track = scene.tracks.entry(id).or_insert_with(|| {
            let event = if scene.hidden.contains(&id) {
                Event::Restore
            } else {
                Event::Open
            };
            Track {
                rect,
                maximized: max,
                // The task may have just crossed from a different output.
                // Animate only windows that were really absent last frame.
                transition: if reset || scene.visible.contains(&id) {
                    None
                } else {
                    Transition::new(event, rect, now, cfg)
                        .map(|t| returning.remove(&id).map_or(t, |pose| t.resume(pose)))
                },
                drawn: Pose { rect, alpha: 1. },
                saved: Vec::new(),
            }
        });
        if !cfg.animations
            || track
                .transition
                .is_some_and(|t| t.event.style(cfg).is_none())
        {
            track.transition = None;
        } else if max != track.maximized && track.rect != rect {
            track.transition = Transition::new(Event::Resize, track.rect, now, cfg);
        } else if switched && Some(id) == top && track.transition.is_none() {
            track.transition = Transition::new(Event::Switch, rect, now, cfg);
        }
        track.rect = rect;
        track.maximized = max;
        let pose = track
            .transition
            .and_then(|a| a.sample(now, rect, extent, cfg.bar_edge))
            .unwrap_or_else(|| {
                track.transition = None;
                Pose { rect, alpha: 1. }
            });
        track.drawn = pose;
        let glass =
            cfg.glass && shader.is_some() && luma_app(crate::policy::app_id(window).as_deref());
        let radius = window_radius(cfg, max);
        let alpha = pose.alpha;
        let elements = AsRenderElements::<R>::render_elements::<WindowRenderElement<R>>(
            window, renderer, render_loc, scale, alpha,
        );
        let k = Scale::from((
            pose.rect.size.w as f64 / rect.size.w as f64,
            pose.rect.size.h as f64 / rect.size.h as f64,
        ));
        track.saved.clear();
        let save = cfg.animations && (cfg.window_close != 0 || cfg.window_minimize != 0);
        // Server decorations consist of small bars and glyph strokes.
        // Their budget is separate so they cannot displace client content.
        let mut clients = 0;
        let mut decorations = 0;
        let popups = if radius != 0 || glass || save {
            popup_parts(window)
        } else {
            Vec::new()
        };
        for el in elements {
            if popups.contains(el.id()) {
                out.push(Out::Window(Wrap::from(el)));
                continue;
            }
            if save {
                match &el {
                    WindowRenderElement::Decoration(e) if decorations < 256 => {
                        decorations += 1;
                        track
                            .saved
                            .push(Saved::Solid(e.geometry(scale), e.color() * alpha.recip()));
                    }
                    WindowRenderElement::Window(e) if clients < 32 => {
                        clients += 1;
                        // Remove only the animation factor, preserving the
                        // surface's own alpha modifier during the exit.
                        let opacity = (e.alpha() / alpha).clamp(0., 1.);
                        match e.texture() {
                            WaylandSurfaceTexture::SolidColor(color) => {
                                track
                                    .saved
                                    .push(Saved::Solid(e.geometry(scale), *color * opacity));
                            }
                            WaylandSurfaceTexture::Texture(tex) => {
                                if let Some(UnderlyingStorage::Wayland(b)) =
                                    e.underlying_storage(renderer)
                                {
                                    track.saved.push(Saved::Texture {
                                        rect: e.geometry(scale),
                                        texture: tex.clone(),
                                        _buffer: b.clone(),
                                        source: e.src().to_logical(
                                            1.0,
                                            e.transform(),
                                            &tex.size().to_f64(),
                                        ),
                                        transform: e.transform(),
                                        alpha: opacity,
                                    });
                                }
                            }
                        }
                    }
                    _ => {}
                }
            }
            let bounds = mapped_part(rect, pose.rect, el.geometry(scale));
            let corners = Clip::new(pose.rect, bounds, f64::from(radius) * scale.x)
                .map(|clip| (clip, Paint::from_element(&el)));
            if corners.is_none() && !glass && track.transition.is_none() {
                out.push(Out::Window(Wrap::from(el)));
                continue;
            }
            let live = RelocateRenderElement::from_element(
                RescaleRenderElement::from_element(el, rect.loc, k),
                pose.rect.loc - rect.loc,
                Relocate::Relative,
            );
            if live.geometry(scale).is_empty() {
                continue;
            }
            let material = if glass && live.geometry(scale).overlaps(pose.rect) {
                material_for(pose.rect, radius, false)
            } else {
                None
            };
            let mut item = MotionElement::new(Source::Client(live), material);
            item.corners = corners;
            out.push(Out::Motion(item));
        }
    }
    scene.visible = visible;
    scene.hidden.clone_from(&frame.hidden);
    out.extend(
        lower
            .into_iter()
            .map(|s| Out::Space(SpaceRenderElements::Surface(s))),
    );
    scene
        .cache
        .refresh(renderer, &mut out[base..], extent, scale);
    true
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    #[ignore = "requires surfaceless EGL (Mesa llvmpipe works)"]
    fn shader_reloads_without_losing_the_previous_program() {
        use smithay::backend::{
            egl::{native::EGLSurfacelessDisplay, EGLContext, EGLDisplay},
            renderer::gles::GlesRenderer,
        };
        // SAFETY: this test is the sole owner of its surfaceless context.
        let display = unsafe { EGLDisplay::new(EGLSurfacelessDisplay) }.unwrap();
        let context = EGLContext::new(&display).unwrap();
        let mut renderer = unsafe { GlesRenderer::new(context) }.unwrap();
        let mut slot = None;
        let mut revision = shader::Revision {
            number: 1,
            source: format!("{}\n// valid candidate", shader::BUILTIN).into(),
        };
        assert!(update_program(&mut slot, &mut renderer, &revision));
        assert!(slot.as_ref().unwrap().2.is_some());
        assert!(!update_program(&mut slot, &mut renderer, &revision));
        revision.number += 1;
        revision.source = format!("{}\n#error invalid_shader", shader::BUILTIN).into();
        assert!(!update_program(&mut slot, &mut renderer, &revision));
        assert_eq!(slot.as_ref().unwrap().1, revision.number);
        assert!(slot.as_ref().unwrap().2.is_some());
        let mut fresh = None;
        assert!(update_program(&mut fresh, &mut renderer, &revision));
        assert!(fresh.as_ref().unwrap().2.is_some());
        revision.number += 1;
        revision.source = shader::BUILTIN.into();
        assert!(update_program(&mut slot, &mut renderer, &revision));
    }

    fn fixture() -> (Rect, Extent, Instant) {
        (
            Rect::new((42, 80).into(), (500, 300).into()),
            (1280, 720).into(),
            Instant::now(),
        )
    }

    #[test]
    fn only_luma_apps_receive_glass_and_all_windowed_clients_get_the_radius() {
        for app in [
            "luma-files",
            "luma-settings",
            "luma-wallpaper",
            "luma-photos",
            "luma-terminal",
            "luma-file-chooser",
            "luma-shell",
        ] {
            assert!(luma_app(Some(app)));
        }
        for app in [
            None,
            Some(""),
            Some("firefox"),
            Some("org.mozilla.firefox"),
            Some("Chromium"),
            Some("luma-other"),
        ] {
            assert!(!luma_app(app));
        }
        for glass in [false, true] {
            for radius in [0, 9, 18] {
                let cfg = Effects {
                    glass,
                    radius,
                    animations: false,
                    ..Effects::default()
                };
                assert_eq!(window_radius(&cfg, false), radius);
                assert_eq!(window_radius(&cfg, true), 0);
            }
        }
    }

    #[test]
    fn lens_uses_full_frame_with_fractional_scaling_and_clipping() {
        let rect = Rect::new((-125, 100).into(), (625, 375).into());
        let size = (1000, 800).into();
        let side = backdrop(rect, size, 1.25.into(), 18);
        assert_eq!(side.region, [-0.125, 0.125, 0.625, 0.46875]);
        assert_eq!(side.pane, [500., 300., 18., 1.25]);
        let maximized = backdrop(Rect::from_size(size), size, 1.25.into(), 0);
        assert_eq!(maximized.pane, [800., 640., 0., 1.25]);
    }

    #[test]
    fn every_style_settles_and_disabling_motion_is_immediate() {
        let (rect, extent, now) = fixture();
        for style in 0..=6 {
            let mut cfg = Effects {
                window_open: style,
                window_switch: style,
                window_close: style,
                window_minimize: style,
                ..Effects::default()
            };
            for event in [
                Event::Open,
                Event::Restore,
                Event::Close,
                Event::Minimize,
                Event::Resize,
                Event::Switch,
            ] {
                let t = Transition::new(event, rect, now, &cfg);
                if style == 0 {
                    assert!(t.is_none());
                    continue;
                }
                let t = t.unwrap();
                for ms in 0..t.span.as_millis() {
                    let pose = t
                        .sample(now + Duration::from_millis(ms as u64), rect, extent, 0)
                        .unwrap();
                    assert!(!pose.rect.is_empty());
                    assert!(pose.alpha > 0. && pose.alpha <= 1.);
                }
                assert!(t.sample(now + t.span, rect, extent, 0).is_none());
            }
            cfg.animations = false;
            assert!(Transition::new(Event::Open, rect, now, &cfg).is_none());
        }
    }

    #[test]
    fn lift_and_focus_have_distinct_open_and_close_paths() {
        let (rect, extent, now) = fixture();
        for style in [7, 8] {
            let mut cfg = Effects {
                window_open: style,
                window_close: style,
                ..Effects::default()
            };
            for event in [Event::Open, Event::Close] {
                let t = Transition::new(event, rect, now, &cfg).unwrap();
                let first = t.sample(now, rect, extent, 0).unwrap();
                let mid = t.sample(now + t.span / 2, rect, extent, 0).unwrap();
                let last = t
                    .sample(now + t.span - Duration::from_millis(1), rect, extent, 0)
                    .unwrap();
                let (far, near) = if event == Event::Open {
                    (first, last)
                } else {
                    (last, first)
                };
                assert_eq!(near.rect, rect);
                assert!(far.alpha < mid.alpha && mid.alpha < near.alpha);
                if style == 7 {
                    assert!(far.rect.loc.y > mid.rect.loc.y && mid.rect.loc.y > rect.loc.y);
                    assert!(far.rect.size.w < mid.rect.size.w && mid.rect.size.w < rect.size.w);
                } else {
                    assert!(far.rect.size.w > mid.rect.size.w && mid.rect.size.w > rect.size.w);
                    assert!(far.rect.loc.x < mid.rect.loc.x && mid.rect.loc.x < rect.loc.x);
                }
                assert!(t.sample(now + t.span, rect, extent, 0).is_none());
            }
            cfg.animations = false;
            assert!(Event::Close.style(&cfg).is_none());
            assert!(Event::Open.style(&cfg).is_none());
        }
    }

    #[test]
    fn close_during_open_keeps_the_last_visible_frame() {
        let (rect, extent, now) = fixture();
        for window_open in 1..=8 {
            for window_close in 1..=8 {
                let cfg = Effects {
                    window_open,
                    window_close,
                    ..Effects::default()
                };
                let open = Transition::new(Event::Open, rect, now, &cfg).unwrap();
                let next = now + Duration::from_millis(35);
                let initial = open.sample(next, rect, extent, 0).unwrap();
                let close = Transition::new(Event::Close, rect, next, &cfg)
                    .unwrap()
                    .resume(initial);
                assert_eq!(close.sample(next, rect, extent, 0), Some(initial));
                let mid = close
                    .sample(next + close.span / 2, rect, extent, 0)
                    .unwrap();
                assert!(mid.alpha <= initial.alpha);
            }
        }
    }

    #[test]
    fn immediate_restore_does_not_teleport_to_the_dock() {
        let (rect, extent, now) = fixture();
        let mut cfg = Effects::default();
        let minimize = Transition::new(Event::Minimize, rect, now, &cfg).unwrap();
        let next = now + minimize.span / 2;
        let initial = minimize.sample(next, rect, extent, 2).unwrap();
        let restore = Transition::new(Event::Restore, rect, next, &cfg)
            .unwrap()
            .resume(initial);
        assert_eq!(restore.sample(next, rect, extent, 2), Some(initial));
        let mid = restore
            .sample(next + restore.span / 2, rect, extent, 2)
            .unwrap();
        assert!(mid.rect.size.w > initial.rect.size.w && mid.rect.size.w < rect.size.w);
        cfg.window_minimize = 0;
        assert!(restore.event.style(&cfg).is_none());
    }

    #[test]
    fn restore_tracks_bar_and_speed() {
        let (rect, extent, now) = fixture();
        let mut cfg = Effects {
            window_minimize: 6,
            ..Effects::default()
        };
        let t = Transition::new(Event::Restore, rect, now, &cfg).unwrap();
        for (edge, center) in [
            (0, (640, 720)),
            (1, (640, 0)),
            (2, (0, 360)),
            (3, (1280, 360)),
        ] {
            let dest = t.sample(now, rect, extent, edge).unwrap().rect;
            assert_eq!(
                (dest.loc.x + dest.size.w / 2, dest.loc.y + dest.size.h / 2),
                center
            );
        }
        cfg.motion_speed = 200;
        let fast = Transition::new(Event::Restore, rect, now, &cfg).unwrap();
        assert_eq!(t.span, 2 * fast.span);
    }

    #[test]
    fn subwindows_move_together_and_use_current_accent() {
        let (rect, _, _) = fixture();
        let to = Rect::new((500, 400).into(), (250, 150).into());
        let small = Rect::new((82, 100).into(), (200, 100).into());
        assert_eq!(mapped_part(rect, to, rect), to);
        assert_eq!(
            mapped_part(rect, to, small),
            Rect::new((520, 410).into(), (100, 50).into())
        );
        assert_eq!(color(0x00ff00, 80), [0., 1., 0., 0.8]);
    }
}

// Keep the normal path allocation-free and avoid changing client sizes or
// input coordinates. The physical pointer is the fixed point of the zoom.
pub(crate) fn magnification(output: &Output) -> Option<(smithay::utils::Point<i32, Physical>, f64)> {
    output.user_data().get::<RefCell<FrameConfig>>()
        .and_then(|c| c.borrow().zoom)
        .filter(|_| !crate::lock::active())
}

pub(crate) fn magnify<R: Renderer + ImportAll + ImportMem>(
    elements: Vec<SceneElement<R>>,
    (origin, scale): (smithay::utils::Point<i32, Physical>, f64),
) -> Vec<RescaleRenderElement<SceneElement<R>>>
where R::TextureId: 'static {
    elements.into_iter().map(|e| RescaleRenderElement::from_element(e, origin, scale)).collect()
}
