#![warn(rust_2018_idioms)]
// If no backend is enabled, a large portion of the codebase is unused.
// So silence this useless warning for the CI.
#![cfg_attr(
    not(any(feature = "winit", feature = "x11", feature = "udev")),
    allow(dead_code, unused_imports)
)]

#[cfg(any(feature = "udev", feature = "xwayland"))]
pub mod cursor;
mod cursor_fx;
mod incidents;
pub use incidents::install_panic_hook;
pub mod drawing;
pub mod focus;
pub mod input_handler;
mod lock;
pub(crate) mod effects;
pub mod policy;
pub mod render;
mod recording;
pub mod screenshot;
pub mod session;
pub mod shell;
pub mod state;
mod switcher;
#[cfg(feature = "udev")]
pub mod udev;
#[cfg(feature = "winit")]
pub mod winit;
#[cfg(feature = "x11")]
pub mod x11;

pub use state::{AnvilState, ClientState};
