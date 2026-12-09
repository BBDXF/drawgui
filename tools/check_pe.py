#!/usr/bin/env python3
"""check_pe.py <exe>...: print the PE Subsystem (2 = GUI, 3 = console) and whether the exe has an
icon resource (RT_GROUP_ICON). Pure python, no dependencies. Exit 1 if a file is not a PE."""
import struct, sys

def rd(f, off, n):
    f.seek(off); return f.read(n)

def has_icon(f, secs, rsrc_rva, rsrc_size):
    def rva2off(rva):
        for va, vs, raw, rs in secs:
            if va <= rva < va + max(vs, rs):
                return raw + rva - va
        return None
    base = rva2off(rsrc_rva)
    if base is None:
        return False
    def entries(off):
        nr, ni = struct.unpack("<HH", rd(f, off + 12, 4))
        return [struct.unpack("<II", rd(f, off + 16 + 8 * i, 8)) for i in range(nr + ni)]
    for name, _ in entries(base):
        if name == 14:  # RT_GROUP_ICON
            return True
    return False

def check(path):
    with open(path, "rb") as f:
        if rd(f, 0, 2) != b"MZ":
            print(f"{path}: not a PE file"); return 1
        pe = struct.unpack("<I", rd(f, 0x3C, 4))[0]
        if rd(f, pe, 4) != b"PE\0\0":
            print(f"{path}: not a PE file"); return 1
        nsec, = struct.unpack("<H", rd(f, pe + 6, 2))
        optsz, = struct.unpack("<H", rd(f, pe + 20, 2))
        opt = pe + 24
        magic, = struct.unpack("<H", rd(f, opt, 2))
        subsys, = struct.unpack("<H", rd(f, opt + 68, 2))
        dd = opt + (112 if magic == 0x20B else 96)
        rsrc_rva, rsrc_size = struct.unpack("<II", rd(f, dd + 8 * 2, 8))
        secs = []
        for i in range(nsec):
            h = rd(f, opt + optsz + 40 * i, 40)
            vs, va, rs, raw = struct.unpack("<IIII", h[8:24])
            secs.append((va, vs, raw, rs))
        icon = bool(rsrc_rva) and has_icon(f, secs, rsrc_rva, rsrc_size)
    names = {2: "GUI", 3: "console"}
    print(f"{path}: subsystem={subsys} ({names.get(subsys, 'other')}), icon={'yes' if icon else 'no'}")
    return 0

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__); sys.exit(2)
    sys.exit(max(check(p) for p in sys.argv[1:]))
