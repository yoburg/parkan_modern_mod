"""Генерирует winmm_forwards.c и winmm_proxy.def по таблице экспортов SysWOW64\winmm.dll.

Все системные функции winmm.dll (193 экспорта) сохраняют оригинальные ординалы и
прозрачно пробрасываются в системную DLL через naked-трамплины, кроме функций,
перехваченных в winmm_proxy.c (mciSendCommandA, mciGetErrorStringA).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
from pelite import PE  # noqa: E402

OVERRIDDEN = {"mciSendCommandA", "mciGetErrorStringA"}


def main():
    sys_winmm = os.path.join(os.environ.get("WINDIR", r"C:\Windows"), "SysWOW64", "winmm.dll")
    out_dir = os.path.join(os.path.dirname(__file__), "..", "src", "winmm_proxy")
    pe = PE(sys_winmm)

    exports = sorted(pe.exports, key=lambda e: e[0])

    c_lines = [
        "/* Автоматически сгенерировано tools/gen_winmm_forwards.py. */",
        "#define WIN32_LEAN_AND_MEAN",
        "#include <windows.h>",
        "",
        f"static FARPROC g_fwd[{len(exports)}];",
        "",
        "void winmm_init_forwards(HMODULE sys_winmm)",
        "{",
        "    if (!sys_winmm)",
        "        return;",
    ]
    def_lines = ["LIBRARY winmm", "EXPORTS"]

    for i, (ord_num, name, _) in enumerate(exports):
        if name in OVERRIDDEN:
            def_lines.append(f"    {name} @{ord_num}")
            continue
        if name:
            c_lines.append(f'    g_fwd[{i}] = GetProcAddress(sys_winmm, "{name}");')
            def_lines.append(f"    {name}=fwd_{i} @{ord_num}")
        else:
            c_lines.append(f"    g_fwd[{i}] = GetProcAddress(sys_winmm, (LPCSTR){ord_num});")
            def_lines.append(f"    fwd_{i} @{ord_num} NONAME")

    c_lines += ["}", ""]
    for i, (ord_num, name, _) in enumerate(exports):
        if name in OVERRIDDEN:
            continue
        c_lines += [
            f"__declspec(naked) void fwd_{i}(void)",
            "{",
            f"    __asm jmp dword ptr [g_fwd + {i * 4}]",
            "}",
            "",
        ]

    with open(os.path.join(out_dir, "winmm_forwards.c"), "w", encoding="utf-8") as f:
        f.write("\n".join(c_lines))
    with open(os.path.join(out_dir, "winmm_proxy.def"), "w", encoding="utf-8") as f:
        f.write("\n".join(def_lines) + "\n")

    print(f"OK: {len(exports)} exports generated ({len(OVERRIDDEN)} overridden)")


if __name__ == "__main__":
    main()
