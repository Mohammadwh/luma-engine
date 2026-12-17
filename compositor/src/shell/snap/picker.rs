//! Output-local Snap Layouts. A pointer or touch grab owns a drag preview.
//! For Super+Z each output gets a chooser, with a single active selection.
use super::*;
use crate::{
    render::OutputRenderElements,
    shell::WindowRenderElement,
    switcher::{cached_card, frame},
};
use smithay::{
    backend::renderer::{
        element::{
            solid::{SolidColorBuffer, SolidColorRenderElement},
            Kind,
        },
        ImportAll, ImportMem, Renderer,
    },
    output::Output,
    utils::user_data::UserDataMap,
};

use Target::*;
const PRESETS: &[&[Target]] = &[
    &[Left, Right],
    &[WideLeft, NarrowRight],
    &[Left, TopRight, BottomRight],
    &[First, Middle, Last],
    &[TopLeft, TopRight, BottomLeft, BottomRight],
    &[Maximize],
];
pub(super) const REACH: i32 = 124;

struct Strip {
    rect: Rect,
    zones: Vec<(Rect, Target)>,
}

impl Strip {
    fn new(area: Rect) -> Option<Self> {
        if area.size.w < 240 || area.size.h < REACH {
            return None;
        }
        let gap = (area.size.w / 48).clamp(6, 16);
        let n = PRESETS.len() as i32;
        let w = ((area.size.w - 24 - (n + 1) * gap) / n).min(92);
        let h = (w * 2 / 3).max(36);
        let width = n * (w + gap) + gap;
        let rect = Rect::new(
            area.loc + Point::from(((area.size.w - width) / 2, 14)),
            (width, h + 2 * gap).into(),
        );
        let mut zones = Vec::new();
        for (i, targets) in PRESETS.iter().enumerate() {
            let card = Rect::new((gap + i as i32 * (w + gap), gap).into(), (w, h).into());
            zones.extend(targets.iter().map(|t| (t.zone(card), *t)));
        }
        Some(Self { rect, zones })
    }

    fn hit(&self, pos: Cursor) -> Option<usize> {
        let p = (pos - self.rect.loc.to_f64()).to_i32_floor();
        self.zones.iter().position(|(r, _)| r.contains(p))
    }
}

#[derive(Default)]
struct Overlay(RefCell<Option<Picker>>);

fn overlay(output: &Output) -> &RefCell<Option<Picker>> {
    &output.user_data().get_or_insert(Overlay::default).0
}

struct Picker {
    window: WindowElement,
    accent: u32,
    screen: Rect,
    area: Rect,
    keyboard: bool,
    strip: Option<Strip>,
    selected: Option<usize>,
    cache: UserDataMap,
    preview: Option<Rect>,
    parts: Vec<(Point<i32, Logical>, SolidColorBuffer)>,
}

impl Picker {
    fn new(
        window: &WindowElement,
        screen: Rect,
        area: Rect,
        keyboard: bool,
        strip: Option<Strip>,
        accent: u32,
    ) -> Self {
        Self {
            window: window.clone(),
            accent,
            screen,
            area,
            keyboard,
            strip,
            selected: None,
            cache: UserDataMap::new(),
            preview: None,
            parts: Vec::new(),
        }
    }

    fn valid(&self, space: &Space<WindowElement>, output: &Output) -> bool {
        self.window.alive()
            && space.element_location(&self.window).is_some()
            && space.output_geometry(output) == Some(self.screen)
            && work_area(space, output) == Some(self.area)
    }

    fn target(&self) -> Option<Target> {
        self.strip.as_ref()?.zones.get(self.selected?).map(|z| z.1)
    }

    fn hit(&self, pos: Cursor) -> Option<usize> {
        self.strip.as_ref()?.hit(pos)
    }

    fn update(&mut self, selected: Option<usize>, edge: Option<Target>) -> Option<Target> {
        self.selected = selected;
        let target = self.target().or(edge);
        let rect = target.and_then(|target| {
            let min = resizable_minimum(&self.window)?;
            let header = self.window.geometry().size.h - self.window.0.geometry().size.h;
            let mut rect = layout(self.area, target, header, None, min);
            rect.size.h += header;
            Some(rect)
        });
        if self.preview == rect {
            return target;
        }
        self.preview = rect;
        self.parts.clear();
        if let Some(rect) = rect {
            // Premultiplied colors. Keep stable element IDs until the target
            // actually changes, even during high-rate pointer motion.
            let origin = rect.loc - self.screen.loc;
            let (w, h) = (rect.size.w, rect.size.h);
            let mut add = |x, y, w, h, color: [f32; 4]| {
                if w > 0 && h > 0 {
                    self.parts.push((
                        origin + Point::from((x, y)),
                        SolidColorBuffer::new((w, h), color),
                    ));
                }
            };
            let rgb = self.accent;
            let [r, g, b] = [16, 8, 0].map(|shift| ((rgb >> shift) & 255u32) as f32 / 255.0);
            let accent = [0.36 + 0.62 * r, 0.36 + 0.62 * g, 0.36 + 0.62 * b, 0.98];
            add(0, 0, w, 2, accent);
            add(0, h - 2, w, 2, accent);
            add(0, 2, 2, h - 4, accent);
            add(w - 2, 2, 2, h - 4, accent);
            add(
                2,
                2,
                w - 4,
                h - 4,
                [0.035 + 0.22 * r, 0.035 + 0.22 * g, 0.035 + 0.22 * b, 0.26],
            );
        }
        target
    }
}

impl<B: Backend> AnvilState<B> {
    pub(crate) fn clear_snap_preview(&self) {
        for output in self.space.outputs() {
            if let Some(slot) = output.user_data().get::<Overlay>() {
                slot.0.take();
            }
        }
    }

    pub(super) fn drag_snap_preview(
        &self,
        window: &WindowElement,
        screen: Rect,
        area: Rect,
        pos: Cursor,
        menu: bool,
        edge: Option<Target>,
    ) -> Option<Target> {
        let mut target = None;
        for output in self.space.outputs() {
            let mut slot = overlay(output).borrow_mut();
            if self.space.output_geometry(output) != Some(screen) || (!menu && edge.is_none()) {
                *slot = None;
                continue;
            }
            if slot.as_ref().is_some_and(|p| {
                p.window != *window || p.keyboard || p.area != area || p.screen != screen
            }) {
                *slot = None;
            }
            let p = slot.get_or_insert_with(|| {
                Picker::new(
                    window,
                    screen,
                    area,
                    false,
                    None,
                    self.input_preferences.accent,
                )
            });
            if menu && p.strip.is_none() {
                p.strip = Strip::new(area);
            } else if !menu {
                p.strip = None;
            }
            target = p.update(p.hit(pos), edge);
        }
        target
    }

    pub(super) fn show_snap_picker(&self, window: &WindowElement) {
        if self.pointer.is_grabbed() || resizable_minimum(window).is_none() {
            return;
        }
        let active = self.window_area(window);
        for output in self.space.outputs() {
            let (Some(screen), Some(area)) = (
                self.space.output_geometry(output),
                work_area(&self.space, output),
            ) else {
                continue;
            };
            let Some(strip) = Strip::new(area) else {
                continue;
            };
            let mut picker = Picker::new(
                window,
                screen,
                area,
                true,
                Some(strip),
                self.input_preferences.accent,
            );
            if Some(area) == active {
                picker.update(Some(0), None);
            }
            *overlay(output).borrow_mut() = Some(picker);
        }
    }

    pub(crate) fn snap_picker_active(&self) -> bool {
        let mut active = false;
        for output in self.space.outputs() {
            let Some(slot) = output.user_data().get::<Overlay>() else {
                continue;
            };
            let mut slot = slot.0.borrow_mut();
            if let Some(p) = slot.as_ref().filter(|p| p.keyboard) {
                if p.valid(&self.space, output) {
                    active = true;
                } else {
                    *slot = None;
                }
            }
        }
        active
    }

    pub(crate) fn hover_snap_picker(&self, pos: Cursor) -> bool {
        if !self.snap_picker_active() {
            return false;
        }
        for output in self.space.outputs() {
            if let Some(p) = overlay(output).borrow_mut().as_mut() {
                p.update(p.hit(pos), None);
            }
        }
        true
    }

    pub(crate) fn step_snap_picker(&self, reverse: bool) {
        let selected = self.space.outputs().find(|o| {
            overlay(o)
                .borrow()
                .as_ref()
                .is_some_and(|p| p.selected.is_some())
        });
        let output =
            selected.or_else(|| self.space.outputs().find(|o| overlay(o).borrow().is_some()));
        if let Some(output) = output {
            let mut slot = overlay(output).borrow_mut();
            let Some(p) = slot.as_mut() else { return };
            let Some(strip) = p.strip.as_ref() else {
                return;
            };
            let index = crate::switcher::step(p.selected, reverse, strip.zones.len());
            p.update(Some(index), None);
        }
    }

    pub(crate) fn finish_snap_picker(&mut self, commit: bool) {
        let choice = self.space.outputs().find_map(|o| {
            let slot = o.user_data().get::<Overlay>()?.0.borrow();
            let p = slot.as_ref().filter(|p| p.keyboard)?;
            Some((p.window.clone(), p.target()?, p.area))
        });
        self.clear_snap_preview();
        if let Some((window, target, area)) = choice.filter(|_| commit) {
            self.place_in_area(&window, target, area, None);
        }
    }
}

pub(crate) fn render<R>(
    output: &Output,
    space: &Space<WindowElement>,
    renderer: &mut R,
    elements: &mut Vec<OutputRenderElements<R, WindowRenderElement<R>>>,
) where
    R: Renderer + ImportAll + ImportMem,
    R::TextureId: Clone + 'static,
{
    let Some(slot) = output.user_data().get::<Overlay>() else {
        return;
    };
    let mut slot = slot.0.borrow_mut();
    let Some(p) = slot.as_ref() else { return };
    if !p.valid(space, output) {
        *slot = None;
        return;
    }
    let scale = output.current_scale().fractional_scale();
    if let Some(strip) = &p.strip {
        let mut rect = strip.rect;
        rect.loc -= p.screen.loc;
        if let Some(card) = cached_card(&p.cache, renderer, rect, scale, p.selected, |density| {
            frame::zones(
                rect.size,
                density,
                strip.zones.iter().map(|z| z.0),
                p.selected,
                p.accent,
            )
        }) {
            elements.push(OutputRenderElements::Card(card));
        }
    }
    for (location, buffer) in &p.parts {
        elements.push(OutputRenderElements::Dim(
            SolidColorRenderElement::from_buffer(
                buffer,
                location.to_physical_precise_round(scale),
                scale,
                1.0,
                Kind::Unspecified,
            ),
        ));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_preset_exactly_covers_odd_work_areas() {
        for (w, h) in [(319, 201), (1537, 859), (3441, 1373)] {
            let area = Rect::new((-w, 61).into(), (w, h).into());
            for preset in PRESETS {
                let mut zones = Vec::new();
                for target in *preset {
                    let mut frame = layout(area, *target, 32, None, Size::default());
                    frame.size.h += 32;
                    assert_eq!(frame, target.zone(area));
                    assert!(area.contains_rect(frame));
                    assert!(zones.iter().all(|prior| !frame.overlaps(*prior)));
                    zones.push(frame);
                }
                assert_eq!(
                    zones.iter().map(|z| z.size.w * z.size.h).sum::<i32>(),
                    w * h
                );
            }
        }
    }

    #[test]
    fn pointer_targets_agree_with_painted_cards_on_short_and_wide_monitors() {
        for (width, height) in [(240, 124), (640, 400), (1920, 1024), (3440, 1350)] {
            let area = Rect::new((-width, 56).into(), (width, height).into());
            let strip = Strip::new(area).unwrap();
            assert!(area.contains_rect(strip.rect));
            assert!(strip.rect.loc.y + strip.rect.size.h <= area.loc.y + REACH);
            assert_eq!(strip.hit(area.loc.to_f64()), None);
            assert_eq!(strip.zones.len(), 15);
            for (index, (zone, _)) in strip.zones.iter().enumerate() {
                let center =
                    strip.rect.loc + zone.loc + Point::from((zone.size.w / 2, zone.size.h / 2));
                assert_eq!(strip.hit(center.to_f64()), Some(index));
            }
            let render = |selected| {
                frame::zones(
                    strip.rect.size,
                    2,
                    strip.zones.iter().map(|z| z.0),
                    selected,
                    0x226ccc,
                )
                .unwrap()
            };
            let active = render(Some(0));
            assert_eq!(
                active.len(),
                (16 * strip.rect.size.w * strip.rect.size.h) as usize
            );
            assert_eq!(active[3], 0);
            assert_ne!(active, render(None));
            assert_ne!(active, render(Some(1)));
        }
    }

    #[test]
    fn standard_output_and_split_ratios() {
        let full = Rect::from_size((1920, 1023).into());
        let strip = Strip::new(full).unwrap();
        for (x, y, target) in [
            (664., 60., Left),
            (710., 60., Right),
            (792., 60., WideLeft),
            (922., 44., TopRight),
            (922., 72., BottomRight),
            (1014., 60., Middle),
            (1146., 75., BottomRight),
            (1230., 60., Maximize),
        ] {
            assert_eq!(strip.zones[strip.hit((x, y).into()).unwrap()].1, target);
        }
        assert_eq!(WideLeft.zone(full).size.w, 1248);
        assert_eq!(Middle.zone(full).loc.x, 640);
        let constrained = layout(full, BottomRight, 32, None, (1070, 680).into());
        assert_eq!(constrained.loc, (850, 311).into());
        assert_eq!(constrained.size, (1070, 680).into());
    }
}
