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
    &[NarrowLeft, WideRight],
    &[TopLeft, BottomLeft, Right],
    &[QuarterLeft, WideCenter, QuarterRight],
    &[Top, Bottom],
    &[Maximize],
];
pub(super) const REACH: i32 = 124;

struct Strip {
    rect: Rect,
    zones: Vec<(Rect, Target)>,
    cards: Vec<Rect>,
}

impl Strip {
    fn new(area: Rect) -> Option<Self> {
        if area.size.w < 240 || area.size.h < REACH {
            return None;
        }
        // Keep small displays usable instead of squeezing every card into
        // a single row. The bottom edge still fits within the drag reach.
        let compact = area.size.w < 640;
        let (columns, gap, h, height) = if compact {
            (5, 6, 24, 110)
        } else {
            (10, 10, 46, 98)
        };
        let w = ((area.size.w - 20 - (columns + 1) * gap) / columns).min(68);
        let width = columns * (w + gap) + gap;
        let rect = Rect::new(
            area.loc + Point::from(((area.size.w - width) / 2, 14)),
            (width, height).into(),
        );
        let mut zones = Vec::new();
        let mut cards = Vec::new();
        for (i, targets) in PRESETS.iter().enumerate() {
            let col = i as i32 % columns;
            let row = i as i32 / columns;
            let card = Rect::new(
                (gap + col * (w + gap), gap + row * 42).into(),
                (w, h).into(),
            );
            cards.push(card);
            zones.extend(targets.iter().map(|t| (t.zone(card), *t)));
        }
        Some(Self { rect, zones, cards })
    }

    // Left and Right occur in more than one layout. Preserve the identity
    // of the selected card rather than looking up a matching Target.
    fn group(&self, zone: usize) -> Option<&'static [Target]> {
        let mut end = 0;
        PRESETS.iter().copied().find(|group| {
            end += group.len();
            zone < end
        })
    }

    fn digit(&self, digit: usize, selected: Option<usize>) -> Option<usize> {
        let card = if digit == 0 { 9 } else { digit - 1 };
        let len = PRESETS.get(card)?.len();
        let start: usize = PRESETS[..card].iter().map(|g| g.len()).sum();
        match selected {
            Some(i) if (start..start + len).contains(&i) => Some(start + (i + 1 - start) % len),
            _ => Some(start),
        }
    }

    fn hit(&self, pos: Cursor) -> Option<usize> {
        let p = (pos - self.rect.loc.to_f64()).to_i32_floor();
        self.zones.iter().position(|(r, _)| r.contains(p))
    }
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub(crate) enum SnapChoice {
    Dismiss,
    Place,
    Fill,
    Space,
}

// Keep each sequence local to its output and the current workspace. The
// chooser contains labels only; no client screenshots are taken or retained.
struct Assist {
    remaining: Vec<Target>,
    placed: Vec<WindowElement>,
    candidates: Vec<(WindowElement, String)>,
    panel: Rect,
    page: usize,
    rows: usize,
}

const ROW: i32 = 42;
const HEAD: i32 = 38;
const FOOT: i32 = 30;

fn panel(area: Rect, zone: Rect, count: usize) -> Option<(Rect, usize)> {
    if count == 0 || area.size.h < HEAD + ROW + FOOT + 8 || area.size.w < 200 {
        return None;
    }
    let rows = count.min(((area.size.h - HEAD - FOOT - 8) / ROW).min(7) as usize);
    let size = Size::from((
        (zone.size.w - 16).clamp(238, 396).min(area.size.w - 8),
        HEAD + FOOT + rows as i32 * ROW,
    ));
    let origin = zone.loc + Point::from(((zone.size.w - size.w) / 2, (zone.size.h - size.h) / 2));
    Some((Rect::new(fit(origin, size, area), size), rows))
}

fn row_at(panel: Rect, pos: Cursor, page: usize, count: usize) -> Option<usize> {
    let local: Point<i32, Logical> = (pos - panel.loc.to_f64()).to_i32_floor();
    if local.x < 8
        || local.x >= panel.size.w - 8
        || local.y < HEAD
        || local.y >= panel.size.h - FOOT
    {
        return None;
    }
    let index = page + ((local.y - HEAD) / ROW) as usize;
    (index < count).then_some(index)
}

impl Assist {
    fn hit(&self, pos: Cursor) -> Option<usize> {
        row_at(self.panel, pos, self.page, self.candidates.len())
    }
}

fn allows(
    size: Size<i32, Logical>,
    header: i32,
    min: Size<i32, Logical>,
    max: Size<i32, Logical>,
) -> bool {
    let in_range = |value: i32, lower: i32, upper: i32| {
        value > 0 && value >= lower && (upper <= 0 || value <= upper)
    };
    in_range(size.w, min.w, max.w) && in_range(size.h - header, min.h, max.h)
}

fn fits(window: &WindowElement, zone: Rect) -> bool {
    let Some(min) = resizable_minimum(window) else {
        return false;
    };
    let max = if let Some(top) = window.0.toplevel() {
        with_states(top.wl_surface(), |s| {
            s.cached_state
                .get::<SurfaceCachedState>()
                .current()
                .max_size
        })
    } else {
        #[cfg(feature = "xwayland")]
        {
            window
                .0
                .x11_surface()
                .and_then(|x| x.max_size())
                .unwrap_or_default()
        }
        #[cfg(not(feature = "xwayland"))]
        {
            Size::default()
        }
    };
    let header = window.geometry().size.h - window.0.geometry().size.h;
    allows(zone.size, header, min, max)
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
    last_digit: Option<usize>,
    assist: Option<Assist>,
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
            last_digit: None,
            assist: None,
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
            && self
                .assist
                .as_ref()
                .is_none_or(|a| a.candidates.iter().all(|(w, _)| w.alive()))
    }

    fn target(&self) -> Option<Target> {
        self.strip.as_ref()?.zones.get(self.selected?).map(|z| z.1)
    }

    fn hit(&self, pos: Cursor) -> Option<usize> {
        if let Some(a) = &self.assist {
            return a.hit(pos);
        }
        self.strip.as_ref()?.hit(pos)
    }

    fn update(&mut self, selected: Option<usize>, edge: Option<Target>) -> Option<Target> {
        self.selected = selected;
        self.last_digit = None;
        if let Some(a) = &mut self.assist {
            if let Some(i) = selected {
                a.page = i / a.rows * a.rows;
            }
            return None;
        }
        let target = self.target().or(edge);
        let rect = target.and_then(|target| {
            let min = resizable_minimum(&self.window)?;
            let header = self.window.geometry().size.h - self.window.0.geometry().size.h;
            let mut rect = layout(self.area, target, header, None, min);
            rect.size.h += header;
            Some(rect)
        });
        self.show_preview(rect);
        target
    }

    fn show_preview(&mut self, rect: Option<Rect>) {
        if self.preview == rect {
            return;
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

    fn navigate_snap_picker(&self, digit: Option<usize>, reverse: bool) {
        let selected = self.space.outputs().find(|o| {
            overlay(o)
                .borrow()
                .as_ref()
                .is_some_and(|p| p.selected.is_some())
        });
        let Some(output) =
            selected.or_else(|| self.space.outputs().find(|o| overlay(o).borrow().is_some()))
        else {
            return;
        };
        let mut slot = overlay(output).borrow_mut();
        let Some(p) = slot.as_mut() else { return };
        let index = if let Some(a) = &p.assist {
            if digit.is_some() {
                return;
            }
            crate::switcher::step(p.selected.or(Some(a.page)), reverse, a.candidates.len())
        } else if let Some(strip) = &p.strip {
            if let Some(number) = digit {
                let previous = p.selected.filter(|_| p.last_digit == digit);
                let Some(i) = strip.digit(number, previous) else {
                    return;
                };
                i
            } else {
                crate::switcher::step(p.selected, reverse, strip.zones.len())
            }
        } else {
            return;
        };
        p.update(Some(index), None);
        p.last_digit = digit;
    }

    pub(crate) fn snap_digit(&self, digit: usize) {
        self.navigate_snap_picker(Some(digit), false)
    }

    pub(crate) fn step_snap_picker(&self, reverse: bool) {
        self.navigate_snap_picker(None, reverse)
    }

    pub(crate) fn finish_snap_picker(&mut self, action: SnapChoice) {
        // Drop overlay borrows before calling focus_window or issuing client
        // configures. Either operation can re-enter input processing.
        let choice = self.space.outputs().find_map(|o| {
            let mut slot = o.user_data().get::<Overlay>()?.0.borrow_mut();
            let p = slot.as_ref().filter(|p| p.keyboard)?;
            if !p.valid(&self.space, o) || (p.selected.is_none() && p.assist.is_none()) {
                return None;
            }
            Some((o.clone(), slot.take()?))
        });
        self.clear_snap_preview();
        if action == SnapChoice::Dismiss || crate::lock::active() {
            return;
        }
        let Some((output, mut p)) = choice else {
            return;
        };
        let area = p.area;
        let (mut placed, mut remaining) = if let Some(mut a) = p.assist.take() {
            if action != SnapChoice::Space {
                let Some((task, _)) = p.selected.and_then(|i| a.candidates.get(i)) else {
                    return;
                };
                let target = a.remaining[0];
                if !fits(task, target.zone(area))
                    || !self.space.outputs_for_element(task).contains(&output)
                    || !self.place_in_area(task, target, area, None)
                {
                    return;
                }
                a.placed.push(task.clone());
            }
            a.remaining.remove(0);
            (a.placed, a.remaining)
        } else {
            let Some(target) = p.target() else { return };
            if !self.place_in_area(&p.window, target, area, None)
                || action == SnapChoice::Place
                || !fits(&p.window, target.zone(area))
            {
                return;
            }
            let Some(group) = p.strip.as_ref().and_then(|strip| strip.group(p.selected?)) else {
                return;
            };
            let left = group.iter().copied().filter(|t| *t != target).collect();
            (vec![p.window.clone()], left)
        };
        if remaining.is_empty() {
            return;
        }

        let tasks = self
            .switching_order()
            .into_iter()
            .filter(|(w, minimized, _)| {
                !*minimized
                    && !placed.contains(w)
                    && self.space.outputs_for_element(w).contains(&output)
            })
            .map(|(w, _, _)| w)
            .collect::<Vec<_>>();
        // Do not displace a window already occupying a destination. Track
        // explicit placements even before clients commit their resized buffers.
        for w in &tasks {
            let Some(loc) = self.space.element_location(w) else {
                continue;
            };
            let current = Rect::new(loc, w.geometry().size);
            if remaining.iter().any(|t| t.zone(area) == current) {
                placed.push(w.clone());
                remaining.retain(|t| t.zone(area) != current);
            }
        }
        while let Some(&target) = remaining.first() {
            let zone = target.zone(area);
            let candidates = tasks
                .iter()
                .filter(|w| !placed.contains(w) && fits(w, zone))
                .map(|w| {
                    let (app, title) = w.task_labels().unwrap_or_default();
                    let name = if title.trim().is_empty() { app } else { title };
                    let label: String =
                        name.chars().filter(|c| !c.is_control()).take(128).collect();
                    (
                        w.clone(),
                        if label.trim().is_empty() {
                            "Window".to_owned()
                        } else {
                            label
                        },
                    )
                })
                .collect::<Vec<_>>();
            let Some((panel, rows)) = panel(area, zone, candidates.len()) else {
                remaining.remove(0);
                continue;
            };
            let mut next = Picker::new(&p.window, p.screen, area, true, None, p.accent);
            next.show_preview(Some(zone));
            next.assist = Some(Assist {
                remaining,
                placed,
                candidates,
                panel,
                page: 0,
                rows,
            });
            next.selected = Some(0);
            *overlay(&output).borrow_mut() = Some(next);
            break;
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
    if let Some(a) = &p.assist {
        let mut rect = a.panel;
        rect.loc -= p.screen.loc;
        let key = p.selected.unwrap_or(a.candidates.len() + a.page);
        if let Some(card) = cached_card(&p.cache, renderer, rect, scale, Some(key), |density| {
            frame::snap_assist(
                rect.size,
                density,
                p.accent,
                HEAD,
                ROW,
                a.candidates
                    .iter()
                    .skip(a.page)
                    .take(a.rows)
                    .map(|(_, name)| name.as_str()),
                a.page,
                a.candidates.len(),
                p.selected,
            )
        }) {
            elements.push(OutputRenderElements::Card(card));
        }
    } else if let Some(strip) = &p.strip {
        let mut rect = strip.rect;
        rect.loc -= p.screen.loc;
        if let Some(card) = cached_card(&p.cache, renderer, rect, scale, p.selected, |density| {
            frame::zones(
                rect.size,
                density,
                strip.zones.iter().map(|z| z.0),
                &strip.cards,
                p.keyboard,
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
            assert_eq!(strip.zones.len(), 25);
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
                    &strip.cards,
                    true,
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
    fn digits_cycle_the_selected_layout_without_crossing_duplicate_zones() {
        let strip = Strip::new(Rect::from_size((1280, 720).into())).unwrap();
        for (idx, group) in PRESETS.iter().enumerate() {
            let digit = (idx + 1) % 10;
            let start = strip.digit(digit, None).unwrap();
            let mut zone = start;
            for &expected in *group {
                assert_eq!(strip.zones[zone].1, expected);
                assert_eq!(strip.group(zone), Some(*group));
                zone = strip.digit(digit, Some(zone)).unwrap();
            }
            assert_eq!(zone, start);
        }
        assert_eq!(strip.group(strip.zones.len()), None);
        assert_eq!(strip.digit(11, None), None);
    }

    #[test]
    fn assist_accounts_for_frame_and_constraints() {
        let panel = (720, 510).into();
        assert!(allows(panel, 30, (720, 480).into(), Size::default()));
        assert!(!allows(panel, 31, (720, 480).into(), Size::default()));
        assert!(!allows(panel, 30, (721, 240).into(), Size::default()));
        assert!(!allows(panel, 30, Size::default(), (640, 480).into()));
        assert!(allows(panel, 30, Size::default(), (0, 480).into()));
    }

    #[test]
    fn assist_rows_are_paginated_and_hit_tested_in_output_coordinates() {
        for size in [(240, 124), (1440, 900), (640, 380)] {
            let area = Rect::new((-size.0, 55).into(), size.into());
            for target in [Right, BottomLeft, QuarterLeft, WideCenter, Bottom] {
                let zone = target.zone(area);
                assert!(panel(area, zone, 0).is_none());
                let (rect, rows) = panel(area, zone, 15).unwrap();
                assert!(area.contains_rect(rect));
                assert!((1..=7).contains(&rows));
                let pos = |y| (rect.loc + Point::from((20, y))).to_f64();
                assert_eq!(row_at(rect, pos(HEAD - 1), 0, 15), None);
                assert_eq!(row_at(rect, pos(HEAD + 10), rows, 15), Some(rows));
                assert_eq!(row_at(rect, pos(rect.size.h - FOOT), rows, 15), None);
                assert_eq!(row_at(rect, pos(HEAD + ROW + 1), 14, 15), None);
                let image = frame::snap_assist(
                    rect.size,
                    2,
                    0x226ccc,
                    HEAD,
                    ROW,
                    ["تنظیمات"].into_iter(),
                    14,
                    15,
                    Some(14),
                )
                .unwrap();
                assert_eq!(image[3], 0);
                assert_eq!(image.len(), (rect.size.w * rect.size.h * 16) as usize);
            }
        }
    }

    #[test]
    fn standard_output_and_split_ratios() {
        let full = Rect::from_size((1920, 1023).into());
        let strip = Strip::new(full).unwrap();
        for (x, y, target) in [
            (585., 60., Left),
            (622., 60., Right),
            (665., 60., WideLeft),
            (782., 36., TopRight),
            (782., 60., BottomRight),
            (840., 60., Middle),
            (940., 60., BottomRight),
            (1300., 60., Maximize),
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
