# Smart2K AI Models Directory

**Status: Model weights are NOT bundled yet (by design).**

Smart2K Player never fabricates fake weights or placeholder inference outputs.

## What was inspected in upstream `bloc97/Anime4K`

The upstream `tensorflow/` directory contains:
- `model-checkpoint.h5` (54 KB Keras checkpoint)
- `Train_Model.ipynb` and `Gen_Shader.ipynb`
- `shaderutils.py`, `utils.py`, and `Upscale_Shader.glsl`

Those files are **not** ready-to-use Android `.tflite` models.

## Required `.tflite` Contract for `POWER_EXTREME` / `POWER_ULTRAFORCE`

- **Input tensor**: `[1, 256, 256, 3]` `float32` RGB normalized `[0.0, 1.0]` (NHWC)
- **Output tensor**: `[1, 256 * scale, 256 * scale, 3]` `float32` RGB `[0.0, 1.0]` (`scale` in `1..4`)
- **Recommended architecture**: Lightweight FSRCNN-small or converted Anime4K CNN with FP16 weights for Adreno 619 GPU Delegate (`com.google.ai.edge.litert:litert:1.4.2` + `litert-gpu:1.4.2`).

Use `native/upscale/tflite/convert_anime4k_h5.py` on Google Colab / Python with TensorFlow installed if you want to convert a real checkpoint for testing.

## Runtime Rules Enforced in Code

- AI is strictly disabled on `<= 480p`, `1440p`, and **all 4K** video.
- AI runs only on `720p` and `1080p`.
- AI auto-disables when frame time exceeds the playback budget, keeping normal playback running.
- When no `.tflite` file is placed here, `TFLiteEngine::init()` returns `Status::ERR_MODEL_NOT_FOUND` cleanly.
