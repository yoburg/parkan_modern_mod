"""Дамп API-поверхности PE-модулей игры: импорты (по DLL и функциям), экспорты,
а также строки динамически загружаемых DLL/DirectX API.

Использование: python tools/pe_surface.py <папка_игры> <выходной.md>
"""
import os
import re
import sys
import datetime

sys.path.insert(0, os.path.dirname(__file__))
from pelite import PE  # noqa: E402

MODULE_EXT = (".exe", ".dll")
SKIP = {"dgvoodoocpl.exe", "d3d9.dll", "setup.exe", "uninst.exe"}  # сторонние/инсталлятор

DYN_DLL_RE = re.compile(rb"[A-Za-z0-9_]{2,32}\.(?:dll|DLL|drv|DRV)")
DYN_API_RE = re.compile(rb"(?:DirectDraw|DirectSound|DirectInput|Direct3D)[A-Za-z]*")


def fname(n, o):
    return n if n else f"#ord{o}"


def module_info(path):
    pe = PE(path)
    data = pe.data
    return {
        "name": os.path.basename(path),
        "size": len(data),
        "timestamp": datetime.datetime.utcfromtimestamp(pe.timestamp).strftime("%Y-%m-%d"),
        "linker": f"{pe.linker[0]}.{pe.linker[1]}",
        "image_base": hex(pe.image_base),
        "entry": hex(pe.image_base + pe.entry_rva),
        "has_reloc": pe.has_reloc,
        "sections": [(s.name, hex(s.va), s.vsize) for s in pe.sections],
        "imports": {dll.upper(): [fname(n, o) for n, o, _ in fs] for dll, fs in pe.imports},
        "exports": [(o, n or f"#ord{o}", hex(va)) for o, n, va in pe.exports],
        "dyn_dlls": sorted({m.decode().lower() for m in DYN_DLL_RE.findall(data)}),
        "dyn_apis": sorted({m.decode() for m in DYN_API_RE.findall(data)}),
    }


def main(game_dir, out_md):
    mods = [module_info(os.path.join(game_dir, fn)) for fn in sorted(os.listdir(game_dir))
            if fn.lower().endswith(MODULE_EXT) and fn.lower() not in SKIP]
    game_dlls = {m["name"].upper() for m in mods}
    # Разрешаем импорты по ординалам в имена экспортов игровых DLL
    ord_names = {m["name"].upper(): {o: n for o, n, _ in m["exports"]} for m in mods}
    for m in mods:
        for dll, funcs in m["imports"].items():
            table = ord_names.get(dll)
            if table:
                m["imports"][dll] = [table.get(int(f[4:]), f) if f.startswith("#ord") else f
                                     for f in funcs]

    L = ["# API-поверхность модулей «Паркан: Хроники Империи»", "",
         "Сгенерировано `tools/pe_surface.py`. Не редактировать вручную.", "",
         "## Сводка", "",
         "| Модуль | Размер | Дата | Линкер | ImageBase | Reloc | Экспортов |",
         "|---|---|---|---|---|---|---|"]
    for m in mods:
        L.append(f"| {m['name']} | {m['size']} | {m['timestamp']} | {m['linker']} | "
                 f"{m['image_base']} | {'да' if m['has_reloc'] else 'нет'} | {len(m['exports'])} |")

    sys_usage = {}
    for m in mods:
        for dll, funcs in m["imports"].items():
            if dll in game_dlls:
                continue
            for f in funcs:
                sys_usage.setdefault(dll, {}).setdefault(f, set()).add(m["name"])
    L += ["", "## Системные API (все модули)", ""]
    for dll in sorted(sys_usage):
        L += [f"### {dll} ({len(sys_usage[dll])})", ""]
        L += [f"- `{f}` — {', '.join(sorted(u))}" for f, u in sorted(sys_usage[dll].items())]
        L.append("")

    L += ["## Межмодульные зависимости игры", ""]
    for m in mods:
        for dll, funcs in m["imports"].items():
            if dll in game_dlls:
                L.append(f"- {m['name']} → **{dll}** ({len(funcs)}): " + ", ".join(f"`{f}`" for f in funcs))
    L.append("")

    L += ["## Модули", ""]
    for m in mods:
        L += [f"### {m['name']}", "",
              f"Entry: `{m['entry']}`; секции: " +
              ", ".join(f"`{n}`@{a} ({s})" for n, a, s in m["sections"]), ""]
        if m["dyn_dlls"]:
            L += [f"Строки DLL в образе: {', '.join(m['dyn_dlls'])}", ""]
        if m["dyn_apis"]:
            L += [f"Строки DirectX API: {', '.join(m['dyn_apis'])}", ""]
        for dll, funcs in m["imports"].items():
            L.append(f"- **{dll}** ({len(funcs)}): " + ", ".join(f"`{f}`" for f in funcs))
        if m["exports"]:
            L += ["", "Экспорты:", ""]
            L += [f"- {o}: `{n}` @ {a}" for o, n, a in m["exports"]]
        L.append("")

    with open(out_md, "w", encoding="utf-8") as f:
        f.write("\n".join(L))
    print(f"OK: {len(mods)} модулей -> {out_md}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
