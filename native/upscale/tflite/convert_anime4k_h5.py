#!/usr/bin/env python3
"""
Helper script to inspect and optionally convert upstream bloc97/Anime4K's
tensorflow/model-checkpoint.h5 Keras checkpoint into a fixed-shape [1, 256, 256, 3]
float32/float16 .tflite model for testing with Smart2K's TFLiteEngine.

NOTE:
- This script does NOT invent or bundle model weights.
- Run it on a machine with TensorFlow 2.x installed (or Google Colab) pointing at
  the official upstream file:
    https://github.com/bloc97/Anime4K/blob/7684e9586f8dcc738af08a1cdceb024cc184f426/tensorflow/model-checkpoint.h5
"""

import argparse
import sys


def main() -> int:
    parser = argparse.ArgumentParser(description="Convert Anime4K Keras .h5 to fixed 256x256 .tflite")
    parser.add_argument("input_h5", help="Path to upstream Anime4K model-checkpoint.h5")
    parser.add_argument("output_tflite", help="Output .tflite path")
    parser.add_argument("--tile-size", type=int, default=256, help="Input tile height/width (default: 256)")
    parser.add_argument("--fp16", action="store_true", help="Quantize weights to FP16 for Adreno GPU delegate")
    args = parser.parse_args()

    try:
        import tensorflow as tf
    except ImportError:
        print("ERROR: TensorFlow is required to run this conversion script (pip install tensorflow).", file=sys.stderr)
        return 1

    model = tf.keras.models.load_model(args.input_h5, compile=False)
    print("Loaded model summary:")
    model.summary()

    @tf.function(input_signature=[
        tf.TensorSpec(shape=[1, args.tile_size, args.tile_size, 3], dtype=tf.float32, name="input_rgb")
    ])
    def serving_fn(input_rgb):
        return model(input_rgb, training=False)

    concrete = serving_fn.get_concrete_function()
    converter = tf.lite.TFLiteConverter.from_concrete_functions([concrete])
    if args.fp16:
        converter.optimizations = [tf.lite.Optimize.DEFAULT]
        converter.target_spec.supported_types = [tf.float16]

    tflite_bytes = converter.convert()
    with open(args.output_tflite, "wb") as f:
        f.write(tflite_bytes)
    print(f"Wrote {len(tflite_bytes)} bytes to {args.output_tflite}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
