# Contributing to Luma

Use the [Arch installation guide](README.md#installation) for dependencies. Include a reproduction case for bug fixes.

## Eclipse desktop

- `compositor/` contains the Rust compositor based on Smithay 0.7.0 and Anvil. Preserve [Smithay’s MIT notice](compositor/LICENSE.smithay) when updating upstream code.
- `desktop/` contains the Qt 6 layer-shell desktop, taskbar, launcher, Files, Settings and wallpaper generator.
- `scripts/` handles staging, session tests and optional system installation.

Run the tests with Python 3 and headless Weston. Check keyboard shortcuts, window placement and workspace switching in the nested compositor. Use a temporary folder for file operations. Skip system-wide installation for routine development.

```sh
scripts/build-session.sh
scripts/test-session.sh build-session/stage
build-session/stage/bin/luma-compositor --winit
```

Use wl-paste when available to verify clipboard bytes against the test PNG. Check region selection, cancellation and repeated pasting into a temporary folder. Confirm that repeated clicks at the last physical pixel restore the same windows on each desktop.

Use only synthetic clipboard data in a separate Wayland session. Test text and image restoration after switching focus, file copies, pinned and unpinned entries, and the pause control. Check right-click menus at screen edges. Wlr data control protocol definitions in `desktop/wlr-data-control-unstable-v1.xml` come from wlr-protocols with their license in the file. Keep local font files out of source archives.

Report the backend tested and clearly distinguish a nested run from a native `--tty-udev` login. Redact paths, app identifiers and wireless network names from shared logs and screenshots.
