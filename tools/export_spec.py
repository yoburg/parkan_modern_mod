"""Спецификация экспортов игровой DLL: кто использует, соглашение о вызове, число аргументов.

Эвристика: ищем первую инструкцию `ret` от адреса экспорта в листинге dumpbin.
`ret N` -> __stdcall c N/4 аргументами; `ret` -> __cdecl (число аргументов неизвестно,
оценивается по максимальному смещению [esp+X]/[ebp+X] до ret).

python tools/export_spec.py <папка_игры> <DLL> <листинг.asm> <выход.md>
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(__file__))
from pelite import PE  # noqa: E402

LINE_RE = re.compile(r"^\s+([0-9A-F]{8}): (.*)$")


def load_asm(path):
    addrs, insns = [], []
    for line in open(path, encoding="latin1"):
        m = LINE_RE.match(line)
        if m:
            addrs.append(int(m.group(1), 16))
            insns.append(m.group(2).strip())
    return addrs, insns


def analyze(addrs, insns, va, limit=3000):
    import bisect
    i = bisect.bisect_left(addrs, va)
    if i >= len(addrs) or addrs[i] != va:
        return "?", None, 0
    max_ebp = 0
    for j in range(i, min(i + limit, len(insns))):
        ins = insns[j]
        for m in re.finditer(r"\[ebp\+([0-9A-F]+)h?\]", ins):
            max_ebp = max(max_ebp, int(m.group(1), 16))
        if ins.startswith("jmp") and j == i:
            return "thunk", None, j - i + 1
        if ins.startswith("ret"):
            parts = ins.split()
            if len(parts) > 1:
                n = int(parts[1].rstrip("h"), 16)
                return "stdcall", n // 4, j - i + 1
            cdecl_args = (max_ebp - 4) // 4 if max_ebp >= 8 else None
            return "cdecl", cdecl_args, j - i + 1
    return "?", None, 0


def main(game_dir, dll, asm, out):
    pe = PE(os.path.join(game_dir, dll))
    addrs, insns = load_asm(asm)
    users = {}
    for fn in os.listdir(game_dir):
        if not fn.lower().endswith((".exe", ".dll")) or fn.lower() in ("d3d9.dll", "dgvoodoocpl.exe"):
            continue
        try:
            other = PE(os.path.join(game_dir, fn))
        except ValueError:
            continue
        for idll, funcs in other.imports:
            if idll.upper() == dll.upper():
                for n, o, _ in funcs:
                    key = o if o is not None else n
                    users.setdefault(key, []).append(fn)

    rows = []
    for o, n, va in pe.exports:
        conv, nargs, length = analyze(addrs, insns, va)
        u = sorted(set(users.get(o, []) + users.get(n, [])))
        rows.append((o, n or f"#ord{o}", va, conv, nargs, length, u))

    used = [r for r in rows if r[6]]
    game_used = [r for r in rows if set(r[6]) - {"PINST.EXE"}]
    L = [f"# Спецификация экспортов {dll}", "",
         "Сгенерировано `tools/export_spec.py`. Соглашение о вызове определено эвристически по `ret`.", "",
         f"Всего экспортов: {len(rows)}; используются игрой: {len(game_used)}; "
         f"не используются никем: {len(rows) - len(used)}.", "",
         "| Ord | Имя | VA | Вызов | Арг. | Инстр. до ret | Кем используется |",
         "|---|---|---|---|---|---|---|"]
    for o, n, va, conv, nargs, length, u in rows:
        L.append(f"| {o} | `{n}` | {va:#x} | {conv} | {'' if nargs is None else nargs} | {length} | "
                 f"{', '.join(u) if u else '—'} |")
    with open(out, "w", encoding="utf-8") as f:
        f.write("\n".join(L) + "\n")
    print(f"OK: {len(rows)} экспортов, используется игрой {len(game_used)} -> {out}")


if __name__ == "__main__":
    main(*sys.argv[1:5])
