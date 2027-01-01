# Smart2K Player — Native Video Engine (`arm64-v8a`)

Modular native Android video engine targeting **Qualcomm Snapdragon 695 / Adreno 619 (Android 15)**, built entirely via **GitHub Actions** (zero local PC required).

Integrates:
- **Original upstream Anime4K** (`bloc97/Anime4K` @ `7684e9586f8dcc738af08a1cdceb024cc184f426`, all 49 `.glsl` files preserved under `native/upscale/anime4k/upstream/glsl/`)
- **FFmpeg 9.1** + **dav1d 1.6.0** (software AV1 up to 8 threads, film grain synthesis disabled by default; HEVC 10-bit, H.264, VP9, VP8, E-AC-3, TrueHD; MKV/MOV/MP4/WebM only; zero encoders/muxers)
- **OpenGL ES 3.0 Render Engine** (2K rendering, Catmull-Rom GPU downscaling, HDR10/HDR10+ tone mapping, OES zero-copy, program binary caching, fence sync)
- **AMD FidelityFX CAS** (faithful GLES 3.00 port of `GPUOpen-Effects/FidelityFX-CAS` @ `9fabcc9a2c45f958aff55ddfda337e74ef894b7f`, MIT)
- **LiteRT / TensorFlow Lite C API + GPU Delegate V2** (on-demand 256×256 tiled inference, CPU fallback, strictly 720p/1080p only; real `.tflite` model weights required separately — none fabricated)

## Four Independent Shared Libraries

| Library | Role |
|---|---|
| `libsmart2k_core.so` | Pure C control/decision engine + JNI bridge (`smart2k_set_settings`, `smart2k_optimize`) |
| `libffmpeg.so` | Standalone FFmpeg 9.1 + dav1d 1.6.0 decoders & demuxers |
| `libsmart2k_render.so` | Standalone OpenGL ES 3.0 render, HDR10/HDR10+, and GPU downscale engine |
| `libsmart2k_upscale.so` | Optional Anime4K + AMD CAS + LiteRT/TFLite engine (lazy init) |

All four libraries are compiled with Android 15 **16 KB page-size alignment** (`-Wl,-z,max-page-size=16384`).

## Phone → GitHub Actions Workflow

1. Open GitHub Actions tab → **Build Smart2K Native Engine (arm64-v8a)**.
2. Download artifact **`Smart2K-Player-Android-arm64-v8a`**.
3. Contains exactly the 4 independent `.so` files for Kotlin player, VLC, or mpv integration.

Detailed Hinglish documentation: [docs/ARCHITECTURE_HINGLISH.md](docs/ARCHITECTURE_HINGLISH.md)

## Known Honest Limitations

- **Real `.tflite` model weights are not bundled**: See [native/upscale/models/README.md](native/upscale/models/README.md).
- **LiteRT runtime `.so`s** (`com.google.ai.edge.litert:litert:1.4.2` & `litert-gpu:1.4.2`) are loaded via `dlopen` only when AI is enabled on device so `libsmart2k_upscale.so` remains dependency-clean.
- **No on-device FPS/thermal claim yet**: Automated CI checks build, unit tests, GLES 3.00 shader validation, ELF architecture, 16 KB alignment, independence, and exported symbols; real playback benchmarks must run on a Snapdragon 695 device.
