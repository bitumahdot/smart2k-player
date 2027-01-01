#!/usr/bin/env python3
"""
Validate Smart2K OpenGL ES 3.00 shaders (render, AMD CAS, and transpiled upstream Anime4K passes)
using glslangValidator if installed. Fails with non-zero status on any shader error.
"""
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile


CURATED_ANIME4K = [
    "Restore/Anime4K_Clamp_Highlights.glsl",
    "Restore/Anime4K_Restore_CNN_M.glsl",
    "Restore/Anime4K_Restore_CNN_S.glsl",
    "Upscale/Anime4K_Upscale_CNN_x2_M.glsl",
    "Upscale/Anime4K_Upscale_CNN_x2_S.glsl",
    "Upscale/Anime4K_AutoDownscalePre_x2.glsl",
    "Upscale/Anime4K_AutoDownscalePre_x4.glsl",
    "Upscale+Denoise/Anime4K_Upscale_Denoise_CNN_x2_M.glsl",
    "Denoise/Anime4K_Denoise_Bilateral_Mean.glsl",
]


def parse_and_transpile(path: pathlib.Path):
    passes = []
    cur = {"desc": "", "binds": [], "body": [], "in_pass": False}

    def flush():
        if not cur["in_pass"]:
            return
        binds = list(dict.fromkeys(cur["binds"] + ["HOOKED", "MAIN"]))
        lines = [
            "#version 300 es",
            "precision highp float;",
            "precision highp int;",
            "in vec2 vTexCoord;",
            "out vec4 fragColor;",
        ]
        for b in binds:
            lines += [
                f"uniform sampler2D u_tex_{b};",
                f"uniform vec2 u_size_{b};",
                f"uniform vec2 u_pt_{b};",
                f"#define {b}_pos vTexCoord",
                f"#define {b}_size u_size_{b}",
                f"#define {b}_pt u_pt_{b}",
                f"#define {b}_tex(pos) texture(u_tex_{b}, (pos))",
                f"#define {b}_texOff(off) texture(u_tex_{b}, vTexCoord + vec2(off) * u_pt_{b})",
            ]
        lines.extend(cur["body"])
        lines.append("void main() { fragColor = hook(); }")
        passes.append((cur["desc"] or f"{path.name}_{len(passes)}", "\n".join(lines)))
        cur["desc"] = ""
        cur["binds"] = []
        cur["body"] = []
        cur["in_pass"] = False

    for raw in path.read_text(encoding="utf-8").splitlines():
        t = raw.strip()
        if t.startswith("//!DESC"):
            if cur["in_pass"] and (any(x.strip() for x in cur["body"]) or cur["desc"]):
                flush()
            cur["in_pass"] = True
            cur["desc"] = t[7:].strip()
        elif t.startswith("//!HOOK"):
            if cur["in_pass"] and any(x.strip() for x in cur["body"]):
                flush()
            cur["in_pass"] = True
        elif t.startswith("//!BIND"):
            cur["in_pass"] = True
            b = t[7:].strip()
            if b:
                cur["binds"].append(b)
        elif re.match(r"^//!(SAVE|WIDTH|HEIGHT|WHEN|COMPONENTS)\b", t):
            cur["in_pass"] = True
        else:
            if cur["in_pass"]:
                cur["body"].append(raw)
    flush()
    return passes


def validate_file(validator: str, path: pathlib.Path, stage: str) -> bool:
    proc = subprocess.run(
        [validator, "-S", stage, str(path)],
        capture_output=True,
        text=True,
    )
    if proc.returncode != 0:
        print(f"[FAIL] {path.name}:\n{proc.stdout}{proc.stderr}", file=sys.stderr)
        return False
    return True


def main() -> int:
    root = pathlib.Path(__file__).resolve().parent.parent
    validator = shutil.which("glslangValidator")
    if not validator:
        print("ERROR: glslangValidator not found in PATH.", file=sys.stderr)
        return 1

    ok = True
    checked = 0

    for shader in sorted((root / "native/render/shaders").glob("*")):
        stage = "vert" if shader.suffix == ".vert" else "frag"
        if validate_file(validator, shader, stage):
            print(f"[PASS] render/{shader.name}")
        else:
            ok = False
        checked += 1

    cas_shader = root / "native/upscale/cas/ffx_cas_gles.frag"
    if validate_file(validator, cas_shader, "frag"):
        print(f"[PASS] cas/{cas_shader.name}")
    else:
        ok = False
    checked += 1

    a4k_root = root / "native/upscale/anime4k/upstream/glsl"
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        curated_ok = 0
        for rel in CURATED_ANIME4K:
            p = a4k_root / rel
            if not p.is_file():
                print(f"[FAIL] Missing curated Anime4K shader: {rel}", file=sys.stderr)
                ok = False
                continue
            for idx, (desc, code) in enumerate(parse_and_transpile(p)):
                out = tmp / f"{p.stem}_p{idx}.frag"
                out.write_text(code, encoding="utf-8")
                if validate_file(validator, out, "frag"):
                    curated_ok += 1
                else:
                    print(f"  (from {rel} pass '{desc}')", file=sys.stderr)
                    ok = False
                checked += 1
        print(f"[INFO] Validated {curated_ok} transpiled GLES 3.00 passes from {len(CURATED_ANIME4K)} curated Anime4K shaders")

        # Audit ALL 49 upstream shaders (report compatibility count honestly)
        all_files = sorted(a4k_root.rglob("*.glsl"))
        all_pass_ok = 0
        all_pass_fail = 0
        for p in all_files:
            for idx, (_, code) in enumerate(parse_and_transpile(p)):
                out = tmp / f"audit_{p.stem}_p{idx}.frag"
                out.write_text(code, encoding="utf-8")
                if subprocess.run([validator, "-S", "frag", str(out)], capture_output=True).returncode == 0:
                    all_pass_ok += 1
                else:
                    all_pass_fail += 1
                    print(f"[AUDIT WARN] Non-passing upstream pass: {p.relative_to(a4k_root)} #{idx}")
        print(f"[AUDIT] All {len(all_files)} upstream Anime4K shaders: {all_pass_ok} GLES3-valid passes, {all_pass_fail} needing adaptation")

    if not ok:
        return 1
    print(f"ALL {checked} REQUIRED SHADER CHECKS PASSED.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
