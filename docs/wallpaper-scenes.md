# Interactive scenes in Luma 0.14

Open **Luma Wallpaper → Live Wallpaper → Web & Scene → Prism Tide**. Move the pointer across the preview, play music and click **React to system audio**. Choose **Set wallpaper** to use the same scene on the desktop. **Tidal Glass** demonstrates the Web audio callback. **Moonlit Pines** demonstrates the native 2D renderer.

## Projects

Open a local `project.json` (type `scene`), `scene.json` or indexed PKG. Keep the files together. Paths in a scene refer to its own archive or directory. A standalone mesh or shader belongs in a scene description. See [Prism Tide](../desktop/interactive/prism-tide/) for a working project.

```json
{
  "general": {"orthogonalprojection": {"width": 1920, "height": 1080}},
  "camera": {"eye": [0,0,5], "center": [0,0,0], "fov": 45, "parallax": 0.25},
  "light": {"direction": [0.6,1,0.8], "color": [1,1,1], "ambient": 0.25},
  "objects": [
    {"shader": "sky", "origin": [960,540,0], "size": [1920,1080]},
    {"model": "shape.glb", "spin": [0,12,0], "audio": {"band":"bass", "strength":0.15}}
  ]
}
```

Save the example as `scene.json`, provide a local `shape.glb` and put the following in `shaders/sky.frag`.

```glsl
void mainImage(out vec4 pixel, in vec2 point) {
    vec2 uv = point / iResolution.xy;
    float pulse = 0.5 + 0.5 * sin(iTime + uv.x * 4.0);
    pixel = vec4(0.03, 0.05 + 0.12 * uv.y, 0.12 + 0.15 * pulse, 1.0);
}
```

- Images use pixel coordinates from the bottom left. Meshes use right-handed model space. Use `origin`, `scale`, `angles` in degrees, and `spin` in degrees per second. The camera supports perspective, clipping planes, an up vector and pointer parallax.
- Static triangle geometry supports OBJ with MTL, glTF 2.0, GLB and selected MDLV layouts (0004, 0013, 0014, 0023). Supported materials include base color, textures and directional lighting. Package-specific model layouts can differ.
- For GLSL ES 3.00 use `shaders/name.vert` and `shaders/name.frag`. Either stage may use the default. Layers accept a material or an ordered pass list. Further passes process the previous result through texture zero. Single-pass Shadertoy `mainImage`, common legacy GLSL conventions, local includes, shader combos and uniform overrides are supported.
- Vertex inputs include `a_Position`, `a_Normal`, `a_TexCoord`. Declare uniforms as needed, including `g_ModelViewProjectionMatrix`, `g_Time`, `g_PointerPosition`, `g_Texture0` through `g_Texture9` and `g_AudioSpectrum16Left[16]` (also 32 or 64, Right or Average).
- The GPU path uses WebGL 2 in a dedicated offline document. Static scenes sleep between updates. Resource limits include 128 layers, 32 models, eight passes per layer, 10 texture slots and 48 MiB of prepared scene data. Switch to the native desktop session with a working graphics driver if 3D rendering is unavailable.

## Audio

Audio response is off by default. The switch also appears under **Settings → Personalization → Background**. This is a shared setting for compatible wallpapers. A playback monitor reads the default output using PipeWire Pulse or PulseAudio and `parec`. Luma does not open a microphone or write a recording. Each reactive surface receives a spectrum. Pausing the last active surface in a process stops its monitor.

For 2D and 3D scale, choose `bass`, `mid`, `treble` or `all` and a strength from 0 to 4. For a Web project register a callback once in the local page. Indices 0–63 are left, 64–127 right. Values range from 0 to 1.

```js
window.wallpaperRegisterAudioListener?.(bins => {
    const bass = Math.max(...bins.slice(0, 8), ...bins.slice(64, 72));
    document.documentElement.style.setProperty("--pulse", String(1 + 0.12 * bass));
});
```

## Compatibility and tests

Native 2D scenes keep numeric timelines, text, images and parallax. GPU scenes use static values for timeline and parent bindings. Mixed GPU text, SceneScript, particles, skeletal animation, morph targets, compressed meshes, full PBR, HLSL, compute shaders and proprietary engine effects are outside the current renderer. A partial preview reports skipped content. A public Steam listing alone does not provide the project files.

The regular build runs parser, texture, mesh and stereo analyzer tests. To add the WebGL playback test, configure the desktop CMake build with `-DLUMA_TEST_WEBGL=ON` on a WebGL 2 capable runner. Run `ctest -R ScenePlaybackTest --output-on-failure` from that build directory. To exercise shader rendering and rejection cases, load `SceneShaders.js` followed by `SceneShadersTest.js` in an isolated WebGL 2 page and call `runShaderTests()`.
