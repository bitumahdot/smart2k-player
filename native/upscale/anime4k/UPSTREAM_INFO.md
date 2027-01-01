# Upstream Anime4K Integration

- **Repository**: https://github.com/bloc97/Anime4K
- **Git URL**: https://github.com/bloc97/Anime4K.git
- **Pinned Commit**: `7684e9586f8dcc738af08a1cdceb024cc184f426` (2024-04-25, superset of `v4.0.1` release tag `4029bf701ecaa15f163cdc49cffe5501c1acf410`)
- **Upstream GLSL Count**: 49 `.glsl` files preserved verbatim under `upstream/glsl/`
- **Checksums**: Verified via `SHA256SUMS.txt` and `fetch_anime4k.sh`

## Licenses

- **47 shader files**: MIT License (`Copyright (c) 2019-2021 bloc97`), see `upstream/LICENSE` and inline file headers.
- **2 shader files** (`Anime4K_AutoDownscalePre_x2.glsl`, `Anime4K_AutoDownscalePre_x4.glsl`): Public Domain (The Unlicense), preserved inline.

## OpenGL ES 3.0 Compatibility Audit (Snapdragon 695 / Adreno 619)

All 49 upstream `.glsl` files use **mpv user-shader hook format**:
- Directives: `//!DESC`, `//!HOOK`, `//!BIND`, `//!SAVE`, `//!WIDTH`, `//!HEIGHT`, `//!WHEN`, `//!COMPONENTS`
- Helpers: `*_tex()`, `*_texOff()`, `*_pos`, `*_pt`, `*_size`, and entry point `vec4 hook()`
- Desktop-only GLSL features found: **0** (no `textureOffset`, `texelFetch`, `bitfield`, `fma`, `imageLoad/Store`, `layout(`, or `#version` directives).

### Required GLES 3.00 Adaptations (performed dynamically at load time in `anime4k_pipeline.cpp`, leaving `upstream/glsl/` untouched)

1. Prepend `#version 300 es`, `precision highp float;`, `precision highp int;`.
2. Map mpv bindings (`MAIN`, `HOOKED`, `NATIVE`, and intermediate `//!SAVE` textures like `conv2d_tf`, `STATSMAX`, `LINELUMA`) to `sampler2D` uniforms (`u_tex_*`, `u_size_*`, `u_pt_*`) and `#define` macros preserving exact sampling offsets.
3. Evaluate `//!WIDTH`, `//!HEIGHT`, and `//!WHEN` RPN expressions in C++ to allocate FBOs and skip passes when output scaling conditions are false.
4. **CRITICAL — Floating-Point FBOs (`GL_RGBA16F`)**: CNN layers use CReLU (`max(x, 0)` and `max(-x, 0)`), outputting both negative and positive feature maps. Intermediate `//!SAVE` textures use `GL_RGBA16F` (`GL_HALF_FLOAT`) with runtime check for `GL_EXT_color_buffer_float` / `GL_EXT_color_buffer_half_float`. Clamping intermediates to `RGBA8` would break the original algorithm.
5. Append `void main() { fragColor = hook(); }`.

### Curated Snapdragon 695 Pipelines

- **FAST (`POWER_FAST`)** — lightweight genuine Anime4K CNN:
  1. `Restore/Anime4K_Clamp_Highlights.glsl`
  2. `Upscale/Anime4K_Upscale_CNN_x2_S.glsl`
  3. `Upscale/Anime4K_AutoDownscalePre_x2.glsl`
  4. `Upscale/Anime4K_AutoDownscalePre_x4.glsl`
- **STABLE (`POWER_STABLE` / `HIGH` / `ULTRAFORCE`)** — official Anime4K Mode A (Fast) from `md/Template/GLSL_Mac_Linux_Low-end/input.conf`:
  1. `Restore/Anime4K_Clamp_Highlights.glsl`
  2. `Restore/Anime4K_Restore_CNN_M.glsl`
  3. `Upscale/Anime4K_Upscale_CNN_x2_M.glsl`
  4. `Upscale/Anime4K_AutoDownscalePre_x2.glsl`
  5. `Upscale/Anime4K_AutoDownscalePre_x4.glsl`
  6. `Upscale/Anime4K_Upscale_CNN_x2_S.glsl`
- **Optional Denoise**: `Denoise/Anime4K_Denoise_Bilateral_Mean.glsl` (and Mode C variant `Upscale+Denoise/Anime4K_Upscale_Denoise_CNN_x2_M.glsl`).

*Note on `tensorflow/` in upstream Anime4K*: It contains `model-checkpoint.h5` (Keras H5 checkpoint), `Train_Model.ipynb`, `Gen_Shader.ipynb`, `shaderutils.py`, `utils.py`, and `Upscale_Shader.glsl`. It is **not** a ready-to-use Android `.tflite` model; see `../models/README.md`.
