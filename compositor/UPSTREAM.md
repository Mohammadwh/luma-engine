# Compositor sources

Luma 0.3.0 uses the [Smithay Anvil example at tag v0.7.0](https://github.com/Smithay/smithay/tree/v0.7.0/anvil) under [Smithay’s MIT license](LICENSE.smithay). The original attribution is preserved in that license and Cargo.toml. Upstream resources include cursor.rgba and numbers.png. The backdrop and taskbar icons in the separate desktop client are original to this project.

The source archive used for this port had SHA-256 `938fe52d5df1deada45525d3b908d3e71fa8d87cfd88bbe7b1f820e9805f31d9`. The Cargo manifest pins the compositor framework to Smithay 0.7.0. The DRM scanner uses smithay-drm-extras without the optional display-info dependency. Output labels use the DRM connector name.

Luma adds session startup and shell communication in session.rs, window policy in policy.rs, first-buffer placement, focus, keyboard shortcuts, workspace and minimize handling, shell work areas and nested output defaults. The default build enables only the Winit and native DRM backends. The optional upstream debugging and X11 code paths are untested.

Use the [session build instructions](../README.md#build-and-run) to build the compositor together with its sibling shell executable.
