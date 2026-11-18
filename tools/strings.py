"""Извлечение ASCII-строк с адресами (VA) из PE: python tools/strings.py FILE [minlen] [regex]"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(__file__))
from pelite import PE  # noqa: E402


def off2va(pe, off):
    for s in pe.sections:
        if s.rptr <= off < s.rptr + s.rsize:
            return pe.image_base + s.va + (off - s.rptr)
    return None


def main():
    path = sys.argv[1]
    minlen = int(sys.argv[2]) if len(sys.argv) > 2 else 5
    flt = re.compile(sys.argv[3], re.I) if len(sys.argv) > 3 else None
    pe = PE(path)
    for m in re.finditer(rb"[\x20-\x7e\xa8\xb8\xc0-\xff]{%d,}" % minlen, pe.data):
        s = m.group().decode("cp1251")
        if flt and not flt.search(s):
            continue
        va = off2va(pe, m.start())
        print(f"{va:08x}  {s}" if va else f"  ------  {s}")


if __name__ == "__main__":
    main()
