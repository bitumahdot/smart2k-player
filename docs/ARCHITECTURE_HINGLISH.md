# Smart2K Player — Native Engine Guide (Simple Hinglish)

Yeh guide repo ke saare important files aur modules ko simple Hinglish mein samjhati hai.

## 1. Char Alag Native Libraries (`.so`)

1. **`libsmart2k_core.so`** (`native/core/`)
   - [`smart2k.h`](../native/core/smart2k.h): Core API enums (`RenderMode`, `UpscaleType`, `UpscalePower`), structs (`Smart2KSettings`, `Smart2KConfig`, `Smart2KVideoInfo`, `Smart2KTelemetry`, `Smart2KDiagnostics`), aur functions (`smart2k_set_settings`, `smart2k_optimize`, `smart2k_optimize_ex`).
   - [`smart2k_core.c`](../native/core/smart2k_core.c): Dimag (controller). Video decode ya render nahi karta — sirf codec/resolution/thermal/FPS dekhkar decide karta hai:
     - **AV1**: Snapdragon 695 mein hardware AV1 decoder nahi hai, isliye `use_hardware = 0`, `dav1d` software decoder up to 8 threads, aur `film_grain = 0` (CPU bachane ke liye).
     - **H.264 / HEVC (10-bit) / VP9 / VP8**: Hardware MediaCodec eligible (`use_hardware = 1`). Hardware decoder par `lowres=1` blindly assume nahi kiya jaata (`lowres = 0` aur caveat flag set hota hai).
     - **Resolution Rules**: `144p–480p` original, `720p` original (jab tak Upscale ON na ho), `1080p` -> 1.5K/2K, `1440p` -> native 2K, `4K` -> `2560x1440` aspect-ratio preserve karke (no stretching).
     - **AUTO Hysteresis**: FPS girne ya heat badhne par Smooth 2K pe switch karta hai, aur stable hone par hold frames ke baad hi Quality 2K pe wapas aata hai taaki flicker/flapping na ho.
   - [`jni/smart2k_jni.c`](../native/core/jni/smart2k_jni.c): Future Kotlin frontend ke liye JNI bridge (`setSettings`, `optimize`, `detectCodec`, `resetRuntime`).

2. **`libffmpeg.so`** (`native/ffmpeg/`)
   - [`ffmpeg.version`](../native/ffmpeg/ffmpeg.version): Pinned **FFmpeg 9.1** aur **dav1d 1.6.0** ke exact URLs aur SHA-256 checksums.
   - [`build_dav1d.sh`](../native/ffmpeg/build_dav1d.sh): `dav1d 1.6.0` ko Meson + Android NDK ke saath static NEON library (`libdav1d.a`) banata hai.
   - [`build_ffmpeg.sh`](../native/ffmpeg/build_ffmpeg.sh): `--disable-everything` ke saath sirf zaroori decoders (`hevc`, `h264`, `libdav1d`, `vp9`, `vp8`, `eac3`, `truehd` + `hevc/h264/vp9/vp8_mediacodec` — `av1_mediacodec` strictly OFF), demuxers (`matroska` for MKV+WebM, `mov` for MOV+MP4), parsers, aur minimal bitstream filters enable karke single standalone `libffmpeg.so` link karta hai. Zero encoders, zero muxers. Android 15 ke liye 16 KB page alignment (`-Wl,-z,max-page-size=16384`) enabled hai.
   - [`ffmpeg_bridge.h`](../native/ffmpeg/ffmpeg_bridge.h) & [`ffmpeg_bridge.c`](../native/ffmpeg/ffmpeg_bridge.c): FFmpeg 9.1 mein `AV_CODEC_EXPORT_DATA_FILM_GRAIN` set karke dav1d CPU film-grain synthesis disable karta hai aur decoded frame ka real `width x height` check karta hai.

3. **`libsmart2k_render.so`** (`native/render/`)
   - [`render_engine.h`](../native/render/render_engine.h) & [`render_engine.c`](../native/render/render_engine.c): Independent OpenGL ES 3.0 engine (Anime4K ke bina bhi chalta hai).
     - `shaders/fullscreen.vert`: Fullscreen quad vertex shader.
     - `shaders/yuv_to_rgb.frag`: `RGBA8`, `NV12`, `YUV420P`, `P010` (10-bit via `GL_EXT_texture_norm16`) -> BT.709 / BT.2020 RGB conversion.
     - `shaders/oes_external.frag`: MediaCodec zero-copy `SurfaceTexture` support.
     - `shaders/hdr10_tonemap.frag`: HDR10 PQ (ST.2084), HLG, aur HDR10+ (ST.2094-40 dynamic metadata) tone mapping.
     - `shaders/downscale_bicubic.frag`: Sharp Catmull-Rom 4-tap GPU 4K->2K downscaler.
     - Triple-buffered FBO ring, `glGetProgramBinary` shader cache, aur `glFenceSync` (zero `glFinish()` stalls).

4. **`libsmart2k_upscale.so`** (`native/upscale/`)
   - [`upscale_engine.h`](../native/upscale/upscale_engine.h) & [`upscale_engine.cpp`](../native/upscale/upscale_engine.cpp): Optional enhancement engine. Jab `upscale_on = 0` hota hai to koi shader, model ya GPU Delegate init nahi hota.
   - **Original Anime4K (`native/upscale/anime4k/`)**:
     - `upstream/glsl/`: Official `bloc97/Anime4K` (commit `7684e9586f8dcc738af08a1cdceb024cc184f426`) ke saare 49 original `.glsl` files, untouched aur licenses (47 MIT + 2 Unlicense) ke saath.
     - `anime4k_pipeline.cpp`: Real mpv-hook -> GLSL ES 3.00 transpiler + RPN `WIDTH/HEIGHT/WHEN` evaluator + `GL_RGBA16F` multi-pass FBO runner (taaki CNN ke negative values clamp na hon!) + self-read texture feedback-loop ping-pong (`STATSMAX`).
     - `fetch_anime4k.sh`: SHA-256 verification / pinned clone script.
   - **AMD FidelityFX CAS (`native/upscale/cas/`)**:
     - `ffx_cas_gles.frag` & `cas_engine.cpp`: Official `GPUOpen-Effects/FidelityFX-CAS` (`9fabcc9a2c45f958aff55ddfda337e74ef894b7f`, MIT License) ke real formulas — generic sharpening nahi hai.
   - **LiteRT / TensorFlow Lite (`native/upscale/tflite/`)**:
     - `fetch_litert.sh`: Official Google Maven se pinned `litert:1.4.2` aur `litert-gpu:1.4.2` C + GPU delegate headers laata hai.
     - `tflite_engine.cpp`: Dynamic `dlopen` loading, GPU Delegate V2 (FP16 enabled for Adreno 619), CPU fallback, `256x256` overlap-tiled inference, aur strict AI rule (sirf 720p/1080p, **4K par kabhi nahi**).
     - `models/README.md`: Honest status — koi fake `.tflite` weights bundle nahi kiye gaye hain.

## 2. GitHub Actions Workflow (Phone-Only Build)

- [`.github/workflows/build.yml`](../.github/workflows/build.yml): Ubuntu 24.04 runner par Android NDK `r27c` se chaaro `.so` libraries `arm64-v8a` ke liye build karta hai, unit tests + `glslangValidator` shader tests + ELF/16KB/symbol checks chalata hai, aur **`Smart2K-Player-Android-arm64-v8a`** artifact upload karta hai.

## 3. Build Tests vs Real-Device Tests

- Automated build tests sirf compilation, parser/logic rules, GLSL syntax, ELF architecture, 16 KB alignment, dependencies, aur exported symbols verify karte hain.
- **Zero lag / real FPS / thermal stability** claim karne se pehle actual Snapdragon 695 device par benchmark karna zaroori hai.
