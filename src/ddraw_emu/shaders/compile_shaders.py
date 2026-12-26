"""Компиляция HLSL-шейдеров ngi_d3d9.hlsl в C-заголовок ngi_d3d9_shaders.h."""

import os
import struct
import subprocess
import sys
import tempfile

FXC = r"C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe"
HERE = os.path.dirname(os.path.abspath(__file__))
HLSL_PATH = os.path.join(HERE, "ngi_d3d9.hlsl")
OUT_PATH = os.path.join(os.path.dirname(HERE), "ngi_d3d9_shaders.h")

SHADERS = [
    ("vs_3_0", "VS_Quad", "g_d3d9_vs_quad"),
    ("ps_3_0", "PS_QuadOpaque", "g_d3d9_ps_quad_opaque"),
    ("ps_3_0", "PS_QuadOpaqueGamma", "g_d3d9_ps_quad_opaque_gamma"),
    ("ps_3_0", "PS_QuadAlpha", "g_d3d9_ps_quad_alpha"),
    ("vs_3_0", "VS_World3D", "g_d3d9_vs_world3d"),
    ("ps_3_0", "PS_PalettedLit", "g_d3d9_ps_pal_lit"),
    ("ps_3_0", "PS_PalettedLitKey0", "g_d3d9_ps_pal_lit_key0"),
    ("ps_3_0", "PS_PalettedUnlit", "g_d3d9_ps_pal_unlit"),
    ("ps_3_0", "PS_PalettedUnlitKey0", "g_d3d9_ps_pal_unlit_key0"),
    ("ps_3_0", "PS_PalettedAlf", "g_d3d9_ps_pal_alf"),
    ("ps_3_0", "PS_PalettedAlfKey0", "g_d3d9_ps_pal_alf_key0"),
    ("ps_3_0", "PS_FlatColor", "g_d3d9_ps_flat"),
]


def compile_one(profile: str, entry: str, var_name: str) -> str:
    with tempfile.NamedTemporaryFile(suffix=".cso", delete=False) as tf:
        tmp = tf.name
    try:
        cmd = [FXC, "/nologo", "/O3", "/T", profile, "/E", entry, "/Fo", tmp, HLSL_PATH]
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode != 0:
            print(res.stdout)
            print(res.stderr, file=sys.stderr)
            raise RuntimeError(f"fxc failed for {entry} ({profile})")
        with open(tmp, "rb") as f:
            data = f.read()
        while len(data) % 4 != 0:
            data += b"\x00"
        words = struct.unpack(f"<{len(data) // 4}I", data)
        lines = [f"/* {entry} ({profile}), {len(words)} DWORDs */",
                 f"static const DWORD {var_name}[{len(words)}] = {{"]
        for i in range(0, len(words), 6):
            chunk = ", ".join(f"0x{w:08X}u" for w in words[i:i + 6])
            lines.append("    " + chunk + ",")
        lines.append("};")
        lines.append("")
        return "\n".join(lines)
    finally:
        if os.path.exists(tmp):
            os.remove(tmp)


def main() -> int:
    parts = [
        "/* Автогенерация compile_shaders.py — НЕ РЕДАКТИРОВАТЬ ВРУЧНУЮ. */",
        "#ifndef NGI_D3D9_SHADERS_H",
        "#define NGI_D3D9_SHADERS_H",
        "",
    ]
    for prof, entry, var in SHADERS:
        parts.append(compile_one(prof, entry, var))
    parts.append("#endif /* NGI_D3D9_SHADERS_H */")
    with open(OUT_PATH, "w", encoding="utf-8") as f:
        f.write("\n".join(parts) + "\n")
    print("Wrote", OUT_PATH)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
