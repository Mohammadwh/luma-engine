//! Use the current GPU's frame for the optional low-resolution scene pass.
//! No window content or GL handles leave the compositor.
use super::{corners::Clip, WindowRenderElement};
use smithay::{
    backend::renderer::{
        element::{
            solid::SolidColorRenderElement,
            surface::{WaylandSurfaceRenderElement, WaylandSurfaceTexture},
            texture::TextureRenderElement,
            utils::{RelocateRenderElement, RescaleRenderElement},
            Element, Id, RenderElement,
        },
        gles::{
            ffi, GlesFrame, GlesRenderbuffer, GlesRenderer, GlesTexProgram, GlesTexture, Uniform,
            UniformName, UniformType,
        },
        utils::{CommitCounter, DamageSet, OpaqueRegions},
        Color32F, Frame, ImportAll, ImportMem, Offscreen, Renderer, RendererSuper,
    },
    utils::{Buffer, Physical, Rectangle, Scale, Transform},
};

pub trait GlassRenderer: Renderer + Offscreen<GlesRenderbuffer> {
    fn gles(&mut self) -> &mut GlesRenderer;
    fn with_frame<T>(
        frame: &mut Self::Frame<'_, '_>,
        f: impl FnOnce(&mut GlesFrame<'_, '_>) -> T,
    ) -> T;
}

impl GlassRenderer for GlesRenderer {
    fn gles(&mut self) -> &mut GlesRenderer {
        self
    }
    fn with_frame<T>(
        frame: &mut Self::Frame<'_, '_>,
        f: impl FnOnce(&mut GlesFrame<'_, '_>) -> T,
    ) -> T {
        f(frame)
    }
}
#[cfg(feature = "udev")]
impl GlassRenderer for crate::udev::UdevRenderer<'_> {
    fn gles(&mut self) -> &mut GlesRenderer {
        self.as_mut()
    }
    fn with_frame<T>(
        frame: &mut Self::Frame<'_, '_>,
        f: impl FnOnce(&mut GlesFrame<'_, '_>) -> T,
    ) -> T {
        f(frame.as_mut())
    }
}
pub(super) fn compile(renderer: &mut impl GlassRenderer) -> Option<GlesTexProgram> {
    compile_source(renderer, super::shader::BUILTIN)
}

pub(super) fn compile_source(renderer: &mut impl GlassRenderer, source: &str) -> Option<GlesTexProgram> {
    renderer
        .gles()
        .compile_custom_texture_shader(
            source,
            &[
                UniformName::new("liquid", UniformType::_4f),
                UniformName::new("region", UniformType::_4f),
                UniformName::new("pane", UniformType::_4f),
                UniformName::new("optics", UniformType::_3f),
                UniformName::new("behind", UniformType::_1i),
                UniformName::new("crop", UniformType::_4f),
                UniformName::new("uvX", UniformType::_3f),
                UniformName::new("uvY", UniformType::_3f),
            ],
        )
        .map_err(|err| tracing::warn!(?err, "Rejected glass shader, retaining previous rendering"))
        .ok()
}

#[derive(Clone, Copy, PartialEq)]
pub(super) struct Backdrop {
    pub region: [f32; 4],
    pub pane: [f32; 4],
}
#[derive(Clone)]
pub(super) struct Sample {
    pub texture: GlesTexture,
    pub crop: [f32; 4],
}
pub(super) struct Material {
    pub shader: GlesTexProgram,
    pub color: [f32; 4],
    pub background: Backdrop,
    pub optics: [f32; 3],
    pub sample: Option<Sample>,
}

#[derive(Default)]
struct Binding {
    active: i32,
    old: i32,
}
fn begin(frame: &mut GlesFrame<'_, '_>, mat: &Material) -> Option<Binding> {
    let sample = mat.sample.as_ref()?;
    let mut saved = Binding::default();
    let mut viewport = [0i32; 4];
    // SAFETY: these are two private unit-1 bindings in the same current
    // context. Smithay samples clients on unit 0. Restore both on all exits.
    frame
        .with_context(|gl| unsafe {
            gl.GetIntegerv(ffi::VIEWPORT, viewport.as_mut_ptr());
            gl.GetIntegerv(ffi::ACTIVE_TEXTURE, &mut saved.active);
            gl.ActiveTexture(ffi::TEXTURE1);
            gl.GetIntegerv(ffi::TEXTURE_BINDING_2D, &mut saved.old);
            gl.BindTexture(ffi::TEXTURE_2D, sample.texture.tex_id());
            gl.ActiveTexture(saved.active as u32);
        })
        .ok()?;
    // The output rotation is independent of a client's own buffer transform.
    // Invert Smithay's projected axes, including its GL origin conversion.
    let m = frame.transformation().matrix();
    let axis = |a: f32, b: f32| -> [f32; 3] {
        let x = a / viewport[2].max(1) as f32;
        let y = b / viewport[3].max(1) as f32;
        [
            x,
            y,
            0.5 * (1. - a - b) - x * viewport[0] as f32 - y * viewport[1] as f32,
        ]
    };
    frame.override_default_tex_program(
        mat.shader.clone(),
        vec![
            Uniform::new("liquid", mat.color),
            Uniform::new("region", mat.background.region),
            Uniform::new("pane", mat.background.pane),
            Uniform::new("optics", mat.optics),
            Uniform::new("behind", 1i32),
            Uniform::new("crop", sample.crop),
            Uniform::new("uvX", axis(m[0][0], -m[0][1])),
            Uniform::new("uvY", axis(-m[1][0], m[1][1])),
        ],
    );
    Some(saved)
}
fn end(frame: &mut GlesFrame<'_, '_>, saved: Binding) {
    frame.clear_tex_program_override();
    // SAFETY: restore exactly the unit and texture saved by begin().
    let _ = frame.with_context(|gl| unsafe {
        gl.ActiveTexture(ffi::TEXTURE1);
        gl.BindTexture(ffi::TEXTURE_2D, saved.old as u32);
        gl.ActiveTexture(saved.active as u32);
    });
}
type Setup<R> = fn(&mut <R as RendererSuper>::Frame<'_, '_>, &Material) -> Option<Binding>;
type Finish<R> = fn(&mut <R as RendererSuper>::Frame<'_, '_>, Binding);
pub(super) enum Source<R: Renderer> {
    Client(RelocateRenderElement<RescaleRenderElement<WindowRenderElement<R>>>),
    Layer(WaylandSurfaceRenderElement<R>),
    Snapshot(TextureRenderElement<R::TextureId>),
    Solid(SolidColorRenderElement),
}

// Smithay wrappers already know how to draw the interior. For edge pixels
// only, retain the original paint so we can multiply premultiplied alpha.
pub(super) enum Paint<T> {
    Texture(T),
    Solid(Color32F),
}

impl<T: Clone> Paint<T> {
    pub fn from_element<R>(element: &WindowRenderElement<R>) -> Self
    where
        R: Renderer<TextureId = T> + ImportAll + ImportMem,
        T: 'static,
    {
        match element {
            WindowRenderElement::Decoration(e) => Self::Solid(e.color()),
            WindowRenderElement::Window(e) => match e.texture() {
                WaylandSurfaceTexture::Texture(tex) => Self::Texture(tex.clone()),
                WaylandSurfaceTexture::SolidColor(color) => Self::Solid(*color * e.alpha()),
            },
            WindowRenderElement::_GenericCatcher(_) => unreachable!(),
        }
    }
}

pub struct MotionElement<R: Renderer> {
    source: Source<R>,
    pub(super) corners: Option<(Clip, Paint<R::TextureId>)>,
    pub(super) material: Option<Material>,
    pub(super) revision: Option<CommitCounter>,
    setup: Setup<R>,
    finish: Finish<R>,
}
impl<R: Renderer + ImportAll + ImportMem> MotionElement<R>
where
    R::TextureId: 'static,
{
    pub(super) fn new(source: Source<R>, material: Option<Material>) -> Self
    where
        R: GlassRenderer,
    {
        Self {
            source,
            corners: None,
            material,
            revision: None,
            setup: |frame, mat| R::with_frame(frame, |gles| begin(gles, mat)),
            finish: |frame, saved| R::with_frame(frame, |gles| end(gles, saved)),
        }
    }
    fn inner(&self) -> &dyn Element {
        match &self.source {
            Source::Client(e) => e,
            Source::Layer(e) => e,
            Source::Snapshot(e) => e,
            Source::Solid(e) => e,
        }
    }
}
impl<R: Renderer + ImportAll + ImportMem> std::fmt::Debug for MotionElement<R>
where
    R::TextureId: 'static,
{
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_tuple("Motion").field(self.inner().id()).finish()
    }
}
impl<R: Renderer + ImportAll + ImportMem> Element for MotionElement<R>
where
    R::TextureId: 'static,
{
    fn id(&self) -> &Id {
        self.inner().id()
    }
    fn current_commit(&self) -> CommitCounter {
        self.revision
            .unwrap_or_else(|| self.inner().current_commit())
    }
    fn src(&self) -> Rectangle<f64, Buffer> {
        self.inner().src()
    }
    fn transform(&self) -> Transform {
        self.inner().transform()
    }
    fn geometry(&self, scale: Scale<f64>) -> Rectangle<i32, Physical> {
        self.inner().geometry(scale)
    }
    fn damage_since(
        &self,
        scale: Scale<f64>,
        commit: Option<CommitCounter>,
    ) -> DamageSet<i32, Physical> {
        if let Some(rev) = self.revision {
            if commit == Some(rev) {
                return DamageSet::default();
            }
            return DamageSet::from_slice(&[Rectangle::from_size(self.geometry(scale).size)]);
        }
        self.inner().damage_since(scale, commit)
    }
    fn opaque_regions(&self, scale: Scale<f64>) -> OpaqueRegions<i32, Physical> {
        if self.material.is_some() {
            return OpaqueRegions::default();
        }
        let regions = self.inner().opaque_regions(scale);
        let Some((clip, _)) = &self.corners else {
            return regions;
        };
        let center = clip.opaque_center();
        regions
            .iter()
            .filter_map(|r| r.intersection(center))
            .collect()
    }
    fn alpha(&self) -> f32 {
        self.inner().alpha()
    }
}
impl<R: Renderer + ImportAll + ImportMem> RenderElement<R> for MotionElement<R>
where
    R::TextureId: 'static,
{
    fn draw(
        &self,
        frame: &mut R::Frame<'_, '_>,
        src: Rectangle<f64, Buffer>,
        dst: Rectangle<i32, Physical>,
        damage: &[Rectangle<i32, Physical>],
        _opaque: &[Rectangle<i32, Physical>],
    ) -> Result<(), R::Error> {
        let saved = self
            .material
            .as_ref()
            .and_then(|mat| (self.setup)(frame, mat));
        let mut draw = |damage: &[Rectangle<i32, Physical>], coverage: f32| {
            if let Some((_, paint)) = self.corners.as_ref().filter(|_| coverage < 1.) {
                return match paint {
                    Paint::Texture(tex) => frame.render_texture_from_to(
                        tex,
                        src,
                        dst,
                        damage,
                        &[],
                        self.transform(),
                        self.alpha() * coverage,
                    ),
                    Paint::Solid(color) => frame.draw_solid(dst, damage, *color * coverage),
                };
            }
            match &self.source {
                Source::Client(e) => e.draw(frame, src, dst, damage, &[]),
                Source::Layer(e) => e.draw(frame, src, dst, damage, &[]),
                Source::Snapshot(e) => RenderElement::<R>::draw(e, frame, src, dst, damage, &[]),
                Source::Solid(e) => RenderElement::<R>::draw(e, frame, src, dst, damage, &[]),
            }
        };
        let result = match &self.corners {
            Some((clip, _)) => clip.draw(dst.size, damage, draw),
            None => draw(damage, 1.),
        };
        if let Some(saved) = saved {
            (self.finish)(frame, saved);
        }
        result
    }
}
