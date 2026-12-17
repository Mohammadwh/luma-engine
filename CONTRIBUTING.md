# Contributing to Luma

Choose the [Eclipse session build](README.md#build-and-run) or the [Studio build](README.md#build-studio) for the area you change. Include a reproduction case for bug fixes.

## Eclipse 0.5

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

## Studio 0.2 code map

| Area | Source | Responsibility |
| --- | --- | --- |
| Settings | `src/Config.*` | Validate TOML, watch edits and preserve a valid snapshot |
| Geometry | `src/Layout.*` | Compute logical rectangles shared by the UI and CLI |
| Session | `src/Runtime.*` | Read Hyprland events and publish aggregate state |
| Window control | `src/Windows.*`, `src/HyprIPC.*` | Check targets, calculate placement and send addressed commands through local IPC |
| Panel plugins | `src/Plugins.*`, `plugins/` | Validate [JSON manifests](docs/plugins.md) and render plain text |
| Entry points | `src/main.cpp` | Parse CLI options, expose Qt objects and render Studio |
| Desktop | `qml/`, `assets/` | Render the preview using bundled resources |
| External widgets | `widgets/` | Integrate through the documented CLI |

### Studio checks

1. Run the build and test commands below. For changes to QML, inspect all three layouts and the Windows and Plugins pages. Check navigation with Ctrl+1 through Ctrl+3.
2. Keep tests independent of the user's real compositor. Use temporary configuration directories and mock sockets. Test recovery from invalid settings as well as successful updates.
3. Document changes to configuration keys or JSON fields. Keep the example file and tests in sync. Describe migration steps when a previously valid file changes meaning.
4. Exclude build output, personal dotfiles, screenshots with private data and credentials. Share reproduction steps and a short description of any remaining limitations.

```sh
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
for mode in classic floating tiling
do
  ./build/luma --config build/review.toml --set layout="$mode"
  ./build/luma --config build/review.toml --render "build/$mode.png"
done
for page in windows plugins
do
  ./build/luma --config build/review.toml --render-page "$page" --render "build/$page.png"
done
```

Use mock compositor data for automated tests. For a manual Hyprland 0.57.2 check, select a disposable test window in Studio, snap it left and verify **Undo**. Test that changing the preview layout leaves live windows alone. Never issue live window actions in CI. Keep window titles out of output and redact application identifiers from shared logs and screenshots.
