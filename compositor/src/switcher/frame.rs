//! Small cached ARGB frames for Alt+Tab. Use Pango's shaping and bidi support
//! for client titles, including Farsi. Never interpret titles as markup.
use super::Dimensions;
use std::{f64::consts::FRAC_PI_2 as Q, ffi::c_void};

type Ptr = *mut c_void;

// Bind the stable Linux runtime SONAMEs. Keep all native objects local to
// draw() and release them before returning the backing pixels to Smithay.
#[link(name = "libcairo.so.2", kind = "dylib", modifiers = "+verbatim")]
unsafe extern "C" {
    fn cairo_image_surface_create_for_data(
        data: *mut u8,
        format: i32,
        width: i32,
        height: i32,
        stride: i32,
    ) -> Ptr;
    fn cairo_create(surface: Ptr) -> Ptr;
    fn cairo_status(cr: Ptr) -> i32;
    fn cairo_scale(cr: Ptr, x: f64, y: f64);
    fn cairo_set_source_rgba(cr: Ptr, r: f64, g: f64, b: f64, a: f64);
    fn cairo_arc(cr: Ptr, x: f64, y: f64, radius: f64, from: f64, to: f64);
    fn cairo_fill(cr: Ptr);
    fn cairo_line_to(cr: Ptr, x: f64, y: f64);
    fn cairo_set_line_width(cr: Ptr, width: f64);
    fn cairo_stroke(cr: Ptr);
    fn cairo_pattern_create_linear(x0: f64, y0: f64, x1: f64, y1: f64) -> Ptr;
    fn cairo_pattern_add_color_stop_rgba(g: Ptr, stop: f64, r: f64, g_col: f64, b: f64, a: f64);
    fn cairo_pattern_destroy(g: Ptr);
    fn cairo_set_source(cr: Ptr, g: Ptr);
    fn cairo_move_to(cr: Ptr, x: f64, y: f64);
    fn cairo_destroy(cr: Ptr);
    fn cairo_surface_destroy(surface: Ptr);
}

#[link(
    name = "libpangocairo-1.0.so.0",
    kind = "dylib",
    modifiers = "+verbatim"
)]
unsafe extern "C" {
    fn pango_cairo_create_layout(cr: Ptr) -> Ptr;
    fn pango_cairo_show_layout(cr: Ptr, layout: Ptr);
}

#[link(name = "libpango-1.0.so.0", kind = "dylib", modifiers = "+verbatim")]
unsafe extern "C" {
    fn pango_layout_set_text(layout: Ptr, text: *const u8, len: i32);
    fn pango_layout_set_width(layout: Ptr, width: i32);
    fn pango_layout_set_ellipsize(layout: Ptr, mode: i32);
    fn pango_layout_set_alignment(layout: Ptr, align: i32);
    fn pango_layout_set_single_paragraph_mode(layout: Ptr, single: i32);
    fn pango_font_description_from_string(text: *const std::ffi::c_char) -> Ptr;
    fn pango_layout_set_font_description(layout: Ptr, font: Ptr);
    fn pango_font_description_free(font: Ptr);
}

#[link(name = "libgobject-2.0.so.0", kind = "dylib", modifiers = "+verbatim")]
unsafe extern "C" {
    fn g_object_unref(object: Ptr);
}

// SAFETY: cr must be a live cairo_t for the entire call.
unsafe fn rounded(cr: Ptr, x: f64, y: f64, w: f64, h: f64, r: f64, rgb: u32) {
    let channel = |shift: u32| ((rgb >> shift) & 255) as f64 / 255.0;
    unsafe {
        cairo_set_source_rgba(cr, channel(16), channel(8), channel(0), 1.0);
        path(cr, x, y, w, h, r);
    }
}

// SAFETY: cr must be live throughout, with the desired source set.
unsafe fn path(cr: Ptr, x: f64, y: f64, w: f64, h: f64, r: f64) {
    unsafe {
        cairo_arc(cr, x + w - r, y + r, r, -Q, 0.0);
        cairo_arc(cr, x + w - r, y + h - r, r, 0.0, Q);
        cairo_arc(cr, x + r, y + h - r, r, Q, Q * 2.0);
        cairo_arc(cr, x + r, y + r, r, Q * 2.0, Q * 3.0);
        cairo_fill(cr);
    }
}

pub(super) fn draw(
    size: Dimensions,
    density: i32,
    title: &str,
    app: &str,
    selected: bool,
    minimized: bool,
    desktop: Option<bool>,
) -> Option<Vec<u8>> {
    let min_width = if desktop.is_some() { 26 } else { 40 };
    if !(1..=3).contains(&density) || !(min_width..=400).contains(&size.w) || !(80..=300).contains(&size.h)
    {
        return None;
    }
    let (width, height) = (size.w * density, size.h * density);
    let mut pixels = vec![0u8; (width * height * 4) as usize];
    let (w, h) = (size.w as f64, size.h as f64);
    let colors = [0x8851c9, 0x4768c4, 0x167e86, 0x9b437d, 0x5549bb, 0x35718f];
    let badge = app
        .rsplit('.')
        .next()
        .unwrap_or(app)
        .trim_start_matches("luma-");
    let color = match desktop {
        Some(true) => 0x814ed6,
        Some(false) => 0x484261,
        None => colors[badge.bytes().map(usize::from).sum::<usize>() % colors.len()],
    };
    let initial = badge
        .chars()
        .chain(title.chars())
        .find(|c| c.is_alphanumeric())
        .unwrap_or('•')
        .to_uppercase()
        .take(1)
        .collect::<String>();
    let title: String = title
        .chars()
        .filter(|c| !c.is_control())
        .take(256)
        .collect();
    let border = if selected { 3.0 } else { 1.0 };
    // SAFETY: Cairo borrows these tightly packed ARGB32 bytes only until
    // both the context and surface are destroyed below. Pango copies bounded
    // UTF-8 input of explicit length. Cairo's error objects can be destroyed
    // and queried like normal objects. No raw pointer escapes this scope.
    unsafe {
        let surface =
            cairo_image_surface_create_for_data(pixels.as_mut_ptr(), 0, width, height, width * 4);
        let cr = cairo_create(surface);
        cairo_scale(cr, density as f64, density as f64);
        rounded(
            cr,
            0.0,
            0.0,
            w,
            h,
            14.0,
            if selected { 0xb998ff } else { 0x69657e },
        );
        rounded(
            cr,
            border,
            border,
            w - 2.0 * border,
            h - 2.0 * border,
            14.0 - border,
            if selected { 0x383052 } else { 0x222033 },
        );
        rounded(cr, 9.0, 38.0, w - 18.0, h - 48.0, 5.0, 0x141224);
        let badge_x = if desktop.is_some() && w < 118.0 {
            (w - 21.0) * 0.5
        } else {
            13.0
        };
        rounded(cr, badge_x, 10.0, 21.0, 21.0, 6.0, color);
        if desktop == Some(true) {
            rounded(cr, w * 0.35, h - 6.0, w * 0.3, 3.0, 1.5, 0xc095ff);
        }
        if minimized {
            rounded(cr, w - 28.0, 22.0, 13.0, 2.0, 1.0, 0xd7d1ef);
        }
        let layout = pango_cairo_create_layout(cr);
        if !layout.is_null() {
            let font = pango_font_description_from_string(
                c"Segoe UI,Selawik,Inter,Noto Sans Arabic UI,Sans Medium 14px".as_ptr(),
            );
            if !font.is_null() {
                pango_layout_set_font_description(layout, font);
                pango_font_description_free(font);
            }
            pango_layout_set_single_paragraph_mode(layout, 1);
            pango_layout_set_ellipsize(layout, 3); // PANGO_ELLIPSIZE_END
            cairo_set_source_rgba(cr, 0.98, 0.97, 1.0, 1.0);
            let remaining = (size.w - if minimized { 80 } else { 58 }).max(1);
            for (text, x, span, align) in [(&initial, badge_x, 21, 1), (&title, 43.0, remaining, 0)]
            {
                if align == 0 && desktop.is_some() && w < 118.0 {
                    continue;
                }
                pango_layout_set_width(layout, span * 1024);
                pango_layout_set_alignment(layout, align);
                pango_layout_set_text(layout, text.as_ptr(), text.len() as i32);
                cairo_move_to(cr, x, 12.0);
                pango_cairo_show_layout(cr, layout);
            }
            g_object_unref(layout);
        }
        let ok = cairo_status(cr) == 0;
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        if desktop.is_some() {
            // Use a small, cached Eclipse backdrop without reading private wallpapers.
            let inset = 11 * density;
            let top = 40 * density;
            let inner = width - 2 * inset;
            for y in top..height - 12 * density {
                let v = (y - top) as f64 / inner as f64;
                for x in inset..width - inset {
                    let u = (x - inset) as f64 / inner as f64 - 0.5;
                    let d = (u * u + (v + 0.29).powi(2)).sqrt() - 0.40;
                    let glow = (-d.abs() * if d < 0.0 { 120.0 } else { 19.0 }).exp();
                    let light = (-d.abs() * 185.0).exp();
                    let halo = (-(v - 0.24).powi(2) * 8.0 - u * u * 5.0).exp();
                    let rgb = if d < 0.0 {
                        [7., 5., 17.]
                    } else {
                        [21. + 28. * halo, 15. + 14. * halo, 56. + 49. * halo]
                    };
                    let mut channels = [0u8; 4];
                    for (idx, amount) in [125., 64., 144.].into_iter().enumerate() {
                        channels[2 - idx] = (rgb[idx] + amount * glow + 118. * light) as u8;
                    }
                    channels[3] = 255;
                    let n = 4 * (y * width + x) as usize;
                    pixels[n..n + 4].copy_from_slice(&u32::from_le_bytes(channels).to_ne_bytes());
                }
            }
        }
        ok.then_some(pixels)
    }
}

// A single upload for each card shape. Live client buffers are composed by
// Smithay in front of this texture and never read back or stored in it.
fn material(size: Dimensions, density: i32, paint: impl FnOnce(Ptr, f64, f64)) -> Option<Vec<u8>> {
    if !(1..=3).contains(&density)
        || !(80..=2600).contains(&size.w)
        || !(64..=600).contains(&size.h)
    {
        return None;
    }
    let (width, height) = (size.w * density, size.h * density);
    let mut pixels = vec![0u8; (width * height * 4) as usize];
    // SAFETY: Cairo's context and ARGB backing store are local to this
    // function and the callback does not retain its arguments.
    unsafe {
        let surface =
            cairo_image_surface_create_for_data(pixels.as_mut_ptr(), 0, width, height, width * 4);
        let cr = cairo_create(surface);
        cairo_scale(cr, density as f64, density as f64);
        paint(cr, size.w as f64, size.h as f64);
        let ok = cairo_status(cr) == 0;
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        ok.then_some(pixels)
    }
}

fn blend(a: u32, b: u32, b_percent: u32) -> u32 {
    let mix = |shift: u32| {
        let (lo, hi) = ((a >> shift) & 255, (b >> shift) & 255);
        (((lo * (100 - b_percent) + hi * b_percent) / 100) & 255) << shift
    };
    mix(16) | mix(8) | mix(0)
}

// SAFETY: cr must be a live cairo_t. Cairo takes a copy of the gradient
// reference until the next source or context destruction.
unsafe fn wash(cr: Ptr, rect: [f64; 4], radius: f64, left: u32, right: u32, alpha: f64) {
    let [x, y, w, h] = rect;
    unsafe {
        let g = cairo_pattern_create_linear(x, y, x + w, y + h);
        for (i, color) in [left, right].into_iter().enumerate() {
            let c = |n: u32| ((color >> n) & 255) as f64 / 255.;
            cairo_pattern_add_color_stop_rgba(g, i as f64, c(16), c(8), c(0), alpha);
        }
        cairo_set_source(cr, g);
        path(cr, x, y, w, h, radius);
        cairo_pattern_destroy(g);
    }
}

pub(super) fn panel(size: Dimensions, density: i32, accent: u32) -> Option<Vec<u8>> {
    material(size, density, |cr, w, h| unsafe {
        wash(cr, [0., 0., w, h], 27., 0xc1cada, 0x556170, 0.36);
        wash(
            cr,
            [1., 1., w - 2., h - 2.],
            26.,
            blend(0x13151a, accent, 8),
            0x101217,
            0.82,
        );
    })
}

pub(super) fn carousel(
    size: Dimensions,
    density: i32,
    entry: &super::Entry,
    active: Option<(usize, usize)>,
    accent: u32,
) -> Option<Vec<u8>> {
    let badge = entry
        .app
        .rsplit('.')
        .find(|part| !part.eq_ignore_ascii_case("desktop"))
        .unwrap_or(&entry.app)
        .trim_start_matches("luma-");
    let app_colors = [0x8350c8, 0x3e68cf, 0x138782, 0xa13d68, 0x6854cd, 0xb95d27];
    let hash = badge.bytes().take(150).map(usize::from).sum::<usize>();
    let color = blend(app_colors[hash % app_colors.len()], accent, 26);
    let initial = badge
        .chars()
        .chain(entry.title.chars())
        .find(|c| c.is_alphanumeric())
        .unwrap_or('•')
        .to_uppercase()
        .take(1)
        .collect::<String>();
    let title: String = entry
        .title
        .chars()
        .take(256)
        .filter(|c| !c.is_control())
        .collect();
    let on = active.is_some();
    material(size, density, |cr, w, h| unsafe {
        let tint = blend(accent, 0xffffff, 46);
        for i in (1..=6).rev() {
            let d = f64::from(i);
            wash(
                cr,
                [8. - d, 11. - d * 0.32, w - 16. + 2. * d, h - 22. + 1.6 * d],
                16. + d,
                0x000000,
                0x000000,
                0.08,
            );
        }
        let edge = if on { 2. } else { 1. };
        wash(
            cr,
            [8., 7., w - 16., h - 22.],
            17.,
            if on { tint } else { 0x596271 },
            if on {
                blend(accent, 0xffffff, 16)
            } else {
                0x353942
            },
            1.,
        );
        wash(
            cr,
            [
                8. + edge,
                7. + edge,
                w - 16. - 2. * edge,
                h - 22. - 2. * edge,
            ],
            17. - edge,
            blend(0x17191d, color, if on { 28 } else { 11 }),
            0x121418,
            1.,
        );
        rounded(cr, 16., 51., w - 32., h - 78., 8., 0x0b0c10);
        wash(
            cr,
            [20., 17., 26., 26.],
            8.,
            blend(color, 0xffffff, 23),
            color,
            1.,
        );
        if on {
            rounded(cr, w - 46., 16., 28., 28., 14., 0x383b44);
            cairo_set_source_rgba(cr, 0.92, 0.94, 0.97, 1.);
            cairo_set_line_width(cr, 1.5);
            cairo_move_to(cr, w - 37., 25.);
            cairo_line_to(cr, w - 27., 35.);
            cairo_move_to(cr, w - 27., 25.);
            cairo_line_to(cr, w - 37., 35.);
            cairo_stroke(cr);
            rounded(cr, w * 0.5 - 17., h - 23., 34., 3., 1.5, tint);
        }
        let mut end = w - if on { 56. } else { 24. };
        let layout = pango_cairo_create_layout(cr);
        if layout.is_null() {
            return;
        }
        pango_layout_set_single_paragraph_mode(layout, 1);
        pango_layout_set_ellipsize(layout, 3);
        let text = |label: &str, x: f64, y: f64, span: f64, center: bool, small: bool| {
            let desc = if small {
                c"Segoe UI,Selawik,Inter,Sans Medium 12px"
            } else {
                c"Segoe UI,Selawik,Inter,Noto Sans Arabic UI,Sans Medium 15px"
            };
            let font = pango_font_description_from_string(desc.as_ptr());
            if !font.is_null() {
                pango_layout_set_font_description(layout, font);
                pango_font_description_free(font);
            }
            pango_layout_set_width(layout, (span.max(1.) * 1024.) as i32);
            pango_layout_set_alignment(layout, if center { 1 } else { 0 });
            pango_layout_set_text(layout, label.as_ptr(), label.len() as i32);
            cairo_set_source_rgba(cr, 0.98, 0.98, 1., if small { 0.75 } else { 1. });
            cairo_move_to(cr, x, y);
            pango_cairo_show_layout(cr, layout);
        };
        if let Some((idx, total)) = active.filter(|_| w >= 280.) {
            end -= 62.;
            text(
                &format!("{} / {}", idx + 1, total),
                end,
                23.,
                62.,
                true,
                true,
            );
        }
        if entry.minimized && w >= 170. {
            end -= 23.;
            rounded(cr, end + 6., 34., 12., 2., 1., 0xc3cbd5);
        }
        text(&initial, 20., 20., 26., true, false);
        text(&title, 56., 20., end - 56., false, false);
        g_object_unref(layout);
    })
}

// SAFETY: cr is a live Cairo context for this label. Client titles are
// plain text (including RTL scripts), never interpreted as Pango markup.
unsafe fn snap_text(cr: Ptr, text: &str, x: f64, y: f64, width: f64, centered: bool, small: bool) {
    unsafe {
        let layout = pango_cairo_create_layout(cr);
        if layout.is_null() { return; }
        let desc = if small {
            c"Segoe UI,Inter,Noto Sans Arabic UI,Sans Medium 12px"
        } else {
            c"Segoe UI,Inter,Noto Sans Arabic UI,Sans Medium 14px"
        };
        let font = pango_font_description_from_string(desc.as_ptr());
        if !font.is_null() {
            pango_layout_set_font_description(layout, font);
            pango_font_description_free(font);
        }
        pango_layout_set_single_paragraph_mode(layout, 1);
        pango_layout_set_ellipsize(layout, 3);
        pango_layout_set_width(layout, (width.max(1.) * 1024.) as i32);
        pango_layout_set_alignment(layout, if centered { 1 } else { 0 });
        pango_layout_set_text(layout, text.as_ptr(), text.len() as i32);
        cairo_set_source_rgba(cr, 0.91, 0.95, 1., if small { 0.83 } else { 1. });
        cairo_move_to(cr, x, y);
        pango_cairo_show_layout(cr, layout);
        g_object_unref(layout);
    }
}

#[allow(clippy::too_many_arguments)]
pub(crate) fn snap_assist<'a>(
    size: Dimensions, density: i32, accent: u32, header: i32, row: i32,
    labels: impl Iterator<Item = &'a str>, first: usize, count: usize, selected: Option<usize>,
) -> Option<Vec<u8>> {
    material(size, density, |cr, w, h| unsafe {
        rounded(cr, 0., 0., w, h, 16., 0x647188);
        rounded(cr, 1., 1., w - 2., h - 2., 15., 0x141d2c);
        snap_text(cr, "Snap Assist", 16., 10., w - 99., false, false);
        let counter = format!("{} / {count}", selected.unwrap_or(first) + 1);
        snap_text(cr, &counter, w - 80., 12., 66., true, true);
        for (i, label) in labels.enumerate() {
            let y = (header + i as i32 * row) as f64;
            let active = selected == Some(first + i);
            let bg = if active { blend(0x25334a, accent, 45) } else { 0x1f2a3c };
            rounded(cr, 8., y + 1., w - 16., row as f64 - 3., 8., bg);
            if active {
                rounded(cr, 8., y + 10., 3., 21., 1.5, blend(accent, 0xffffff, 56));
            }
            snap_text(cr, label, 22., y + 11., w - 44., false, false);
        }
        snap_text(cr, "Space  Skip     ·     Esc  Finish", 6., h - 24., w - 12., true, true);
    })
}

// Logical rectangles are relative to the rounded panel, in the same order
// used for pointer hit tests and keyboard traversal.
pub(crate) fn zones(
    size: Dimensions,
    density: i32,
    cells: impl Iterator<Item = super::Rect>,
    cards: &[super::Rect],
    keyboard: bool,
    selected: Option<usize>,
    accent: u32,
) -> Option<Vec<u8>> {
    if !(1..=3).contains(&density)
        || !(120..=800).contains(&size.w)
        || !(40..=120).contains(&size.h)
    {
        return None;
    }
    let (width, height) = (size.w * density, size.h * density);
    let mut pixels = vec![0u8; (width * height * 4) as usize];
    let (w, h) = (size.w as f64, size.h as f64);
    // SAFETY: as in draw(), both Cairo objects are confined to this call and
    // released before the borrowed ARGB32 pixel storage moves.
    unsafe {
        let surface =
            cairo_image_surface_create_for_data(pixels.as_mut_ptr(), 0, width, height, width * 4);
        let cr = cairo_create(surface);
        cairo_scale(cr, density as f64, density as f64);
        rounded(cr, 0., 0., w, h, 15., 0x58637a);
        rounded(cr, 1., 1., w - 2., h - 2., 14., 0x172031);
        // Raise black and very dark accents enough to separate the selection.
        let tint = |n: u32| 62 + ((accent >> n) & 255) * 193 / 255;
        let highlight = (tint(16) << 16) | (tint(8) << 8) | tint(0);
        for (i, rect) in cells.enumerate() {
            let x = rect.loc.x as f64 + 1.5;
            let y = rect.loc.y as f64 + 1.5;
            let w = rect.size.w as f64 - 3.;
            let h = rect.size.h as f64 - 3.;
            let radius = (w.min(h) * 0.5).min(4.);
            if radius < 1. {
                continue;
            }
            let active = selected == Some(i);
            rounded(
                cr,
                x,
                y,
                w,
                h,
                radius,
                if active { 0xc7e5ff } else { 0x8490a6 },
            );
            rounded(
                cr,
                x + 1.,
                y + 1.,
                w - 2.,
                h - 2.,
                radius - 1.,
                if active { highlight } else { 0x354257 },
            );
        }
        if keyboard {
            for (i, card) in cards.iter().enumerate() {
                snap_text(cr, &((i + 1) % 10).to_string(), card.loc.x as f64,
                    (card.loc.y + card.size.h) as f64, card.size.w as f64, true, true);
            }
        }
        let hint = if !keyboard {
            "Drop to place"
        } else if w >= 530. {
            "Click or Enter  Place      ·      Shift + click or Space  Snap Assist      ·      Esc  Cancel"
        } else if w >= 350. {
            "Enter  Place     ·     Space  Snap Assist     ·     Esc  Cancel"
        } else {
            "Enter  Place    ·    Space  Fill"
        };
        snap_text(cr, hint, 8., h - 23., w - 16., true, true);
        let ok = cairo_status(cr) == 0;
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        ok.then_some(pixels)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn carousel_cards_keep_transparent_corners_and_use_the_current_accent() {
        let entry = super::super::Entry {
            window: None,
            desktop: None,
            app: "org.telegram.desktop".into(),
            title: "چت‌های اخیر".into(),
            minimized: true,
            cache: Default::default(),
        };
        let size = (420, 315).into();
        let active = carousel(size, 2, &entry, Some((1, 3)), 0x2277cc).unwrap();
        let red = carousel(size, 2, &entry, Some((1, 3)), 0xff2211).unwrap();
        let side = carousel(size, 2, &entry, None, 0x2277cc).unwrap();
        assert_eq!(active.len(), 840 * 630 * 4);
        assert_eq!(active[3], 0);
        let edge = (840 * 15 + 420) * 4;
        assert_eq!(active[edge + 3], 255);
        assert_ne!(active[edge], red[edge]);
        assert_ne!(active[edge], side[edge]);
        let backdrop = panel((2480, 410).into(), 1, 0x2277cc).unwrap();
        assert_eq!(backdrop[3], 0);
        assert!((1..255).contains(&backdrop[(2480 * 205 + 1240) * 4 + 3]));
    }
    #[test]
    fn overview_identifies_the_current_desktop_and_keyboard_selection() {
        for size in [(40, 80), (206, 148)] {
            let current = draw(size.into(), 1, "Desktop 1", "1", false, false, Some(true)).unwrap();
            let inactive =
                draw(size.into(), 1, "Desktop 1", "1", false, false, Some(false)).unwrap();
            let focus = draw(size.into(), 1, "Desktop 1", "1", true, false, Some(false)).unwrap();
            assert!(current != inactive && current != focus && inactive != focus);
        }
    }

    #[test]
    fn cards_are_transparent_at_corners_and_highlighted_when_selected() {
        let size = Dimensions::from((300, 204));
        let on = draw(size, 2, "پنجرهٔ اول", "luma-files", true, false, None).unwrap();
        let off = draw(size, 2, "پنجرهٔ اول", "luma-files", false, false, None).unwrap();
        assert_eq!(on.len(), 600 * 408 * 4);
        assert_eq!(on[3], 0);
        let edge = (600 * 2 + 300) * 4;
        assert_eq!(on[edge + 3], 255);
        assert_ne!(on[edge], off[edge]);
    }
}
