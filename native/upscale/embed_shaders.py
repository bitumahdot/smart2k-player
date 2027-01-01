#!/usr/bin/env python3
"""Generate null-terminated C byte-array headers directly from real shader files."""
import pathlib
import sys


def emit_array(fh, symbol: str, path: pathlib.Path) -> None:
    data = path.read_bytes()
    fh.write(f"// Embedded verbatim from: {path.as_posix()} ({len(data)} bytes)\n")
    fh.write(f"static const unsigned char {symbol}_bytes[] = {{\n")
    for i in range(0, len(data), 16):
        chunk = data[i:i + 16]
        fh.write("    " + ", ".join(f"0x{b:02x}" for b in chunk) + ",\n")
    fh.write("    0x00\n};\n")
    fh.write(f"static const char* const {symbol} = reinterpret_cast<const char*>({symbol}_bytes);\n\n")


def main() -> int:
    if len(sys.argv) < 4:
        print("Usage: embed_shaders.py <out_header> <guard_name> <sym=path>...", file=sys.stderr)
        return 1
    out_path = pathlib.Path(sys.argv[1])
    guard = sys.argv[2]
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("w", encoding="utf-8") as fh:
        fh.write(f"#ifndef {guard}\n#define {guard}\n\n")
        for spec in sys.argv[3:]:
            sym, file_str = spec.split("=", 1)
            src = pathlib.Path(file_str)
            if not src.is_file():
                print(f"ERROR: Missing shader source: {src}", file=sys.stderr)
                return 2
            emit_array(fh, sym, src)
        fh.write(f"#endif // {guard}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
