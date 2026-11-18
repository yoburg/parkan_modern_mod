"""Минимальный парсер PE32 без внешних зависимостей (pefile недоступен офлайн)."""
import struct


class Section:
    def __init__(self, raw):
        self.name = raw[:8].rstrip(b"\0").decode("latin1")
        self.vsize, self.va, self.rsize, self.rptr = struct.unpack_from("<IIII", raw, 8)
        self.characteristics = struct.unpack_from("<I", raw, 36)[0]


class PE:
    def __init__(self, path):
        self.path = path
        self.data = d = open(path, "rb").read()
        if d[:2] != b"MZ":
            raise ValueError("not MZ")
        self.pe_off = o = struct.unpack_from("<I", d, 0x3C)[0]
        if d[o:o + 4] != b"PE\0\0":
            raise ValueError("not PE")
        (self.machine, nsec, self.timestamp, _, _, opt_size,
         self.characteristics) = struct.unpack_from("<HHIIIHH", d, o + 4)
        opt = o + 24
        self.magic = struct.unpack_from("<H", d, opt)[0]
        if self.magic != 0x10B:
            raise ValueError("only PE32 supported")
        self.linker = (d[opt + 2], d[opt + 3])
        self.entry_rva = struct.unpack_from("<I", d, opt + 16)[0]
        self.image_base = struct.unpack_from("<I", d, opt + 28)[0]
        self.subsystem = struct.unpack_from("<H", d, opt + 68)[0]
        ndirs = struct.unpack_from("<I", d, opt + 92)[0]
        self.dirs = [struct.unpack_from("<II", d, opt + 96 + 8 * i) for i in range(ndirs)]
        so = opt + opt_size
        self.sections = [Section(d[so + 40 * i: so + 40 * (i + 1)]) for i in range(nsec)]
        self.imports = self._imports()
        self.exports = self._exports()

    def rva2off(self, rva):
        for s in self.sections:
            if s.va <= rva < s.va + max(s.vsize, s.rsize):
                off = rva - s.va
                return s.rptr + off if off < s.rsize else None
        return None

    def cstr(self, rva):
        off = self.rva2off(rva)
        if off is None:
            return None
        end = self.data.find(b"\0", off)
        return self.data[off:end].decode("latin1")

    def u32(self, rva):
        off = self.rva2off(rva)
        return struct.unpack_from("<I", self.data, off)[0]

    def _imports(self):
        """[(dll, [(name_or_None, ordinal_or_None, iat_va)])]"""
        res = []
        rva, size = self.dirs[1] if len(self.dirs) > 1 else (0, 0)
        if not rva:
            return res
        off = self.rva2off(rva)
        while True:
            ilt, _, _, name_rva, iat = struct.unpack_from("<IIIII", self.data, off)
            if name_rva == 0:
                break
            dll = self.cstr(name_rva)
            thunk = ilt or iat
            funcs, i = [], 0
            while True:
                v = self.u32(thunk + 4 * i)
                if v == 0:
                    break
                iat_va = self.image_base + iat + 4 * i
                if v & 0x80000000:
                    funcs.append((None, v & 0xFFFF, iat_va))
                else:
                    funcs.append((self.cstr(v + 2), None, iat_va))
                i += 1
            res.append((dll, funcs))
            off += 20
        return res

    def _exports(self):
        """[(ordinal, name_or_None, va)]"""
        rva, size = self.dirs[0] if self.dirs else (0, 0)
        if not rva:
            return []
        off = self.rva2off(rva)
        base, nfunc, nname, afunc, aname, aord = struct.unpack_from("<IIIIII", self.data, off + 16)
        names = {}
        for i in range(nname):
            nrva = self.u32(aname + 4 * i)
            ordi = struct.unpack_from("<H", self.data, self.rva2off(aord + 2 * i))[0]
            names[ordi] = self.cstr(nrva)
        out = []
        for i in range(nfunc):
            frva = self.u32(afunc + 4 * i)
            if frva:
                out.append((base + i, names.get(i), self.image_base + frva))
        return out

    @property
    def has_reloc(self):
        return len(self.dirs) > 5 and self.dirs[5][0] != 0
