# Smart2K Player — Pure Kotlin Android App (Zero Jetpack Compose)

100% pure Kotlin + Android XML Views + ViewBinding (`compose = false`). Zero Jetpack Compose dependencies.

## Key Features
- **True 2K / 1.5K Surface Supersampling** via `SurfaceHolder.setFixedSize()`:
  - `2K`: `2560x1440` (aspect-fit) — triggers upstream `Anime4K_Upscale_CNN_x2_*` even on 1080p video (`2560/1920 = 1.33 > 1.20`).
  - `1.5K`: `2320x1304` (`2320/1920 = 1.208 > 1.200`) — lighter Adreno 619 load while still triggering Anime4K x2.
  - `Native`: original layout surface.
- **2K Render Engine** (`Off`, `Smooth 2K`, `Quality 2K`, `Auto`) with `scale-antiring`, `dither-depth`, `deband`, `rgba16f` FBO, persistent `gpu-shader-cache-dir`, and HDR10 tone-mapping (`BT.2390`, `Hable`, `Mobius`, `Clip`).
- **Live 2s Thermal + FPS Hysteresis (`Auto` mode)**: downgrades to `Smooth 2K` (+ 1.5K surface cap) after 2 low ticks (or immediately at severe thermal `>= 3`) and recovers to `Quality 2K` after 5 healthy ticks.
- **Upscale Engine (Optional)**:
  - **Animation (`use_anime4k`)**: real upstream `bloc97/Anime4K` GLSL shaders (`Clamp_Highlights`, `Restore_CNN_{S,M,L}`, `Upscale_CNN_x2_{S,M}`, `AutoDownscalePre_x2`).
  - **Humans / CGI**: real MIT-licensed AMD FidelityFX CAS shaders (`Light`, `Balanced`, `Strong`).
  - **Split Compare (`BEFORE | AFTER`)**: live divider showing Enhanced (LEFT) vs Original (RIGHT).
- **4 Independent Native Libraries** built directly in CI (`.github/workflows/build_apk.yml`) into `app/src/main/jniLibs/arm64-v8a/`:
  - `libsmart2k_core.so` (JNI control engine)
  - `libffmpeg.so` (FFmpeg 9.1 + dav1d 1.6.0, AV1 software only, film grain off)
  - `libsmart2k_render.so` (GLES3 2K + HDR10/HDR10+)
  - `libsmart2k_upscale.so` (Anime4K + AMD CAS + LiteRT interface)
  - Plus `libmpv.so` from `io.github.marlboro-advance:mpv-android:1.0.0`

## Honest Notes
- No fabricated `.tflite` model weights are bundled (`Extreme` / `UltraForce` run max GLSL shader pipelines).
- Installs side-by-side with other players as `com.smart2k.player.debug`.
- Real-device Snapdragon 695 FPS/thermal numbers still require phone testing.
