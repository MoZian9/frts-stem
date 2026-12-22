#!/usr/bin/env python3
"""Print the exported names of a built module.

The update round trip calls FRTSSelfTestUpdate through GetProcAddress, so the
name has to be in the module's export table. A dllexport alone is not always
enough: if the link uses a .def file, only the names in it are exported. This
prints what the module really exports.
"""

import struct
import sys


def exports(path):
    data = open(path, "rb").read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise SystemExit(f"{path} is not a PE file")

    coff = pe + 4
    nsections = struct.unpack_from("<H", data, coff + 2)[0]
    opt_size = struct.unpack_from("<H", data, coff + 16)[0]
    opt = coff + 20
    magic = struct.unpack_from("<H", data, opt)[0]
    dirs = opt + (112 if magic == 0x20B else 96)

    export_rva, export_size = struct.unpack_from("<II", data, dirs)
    if export_rva == 0:
        return []

    sections = []
    sec = opt + opt_size
    for i in range(nsections):
        base = sec + i * 40
        vsize, vaddr, rsize, raddr = struct.unpack_from("<IIII", data, base + 8)
        sections.append((vaddr, max(vsize, rsize), raddr))

    def offset(rva):
        for vaddr, size, raddr in sections:
            if vaddr <= rva < vaddr + size:
                return raddr + (rva - vaddr)
        raise SystemExit(f"rva {rva:#x} is outside every section")

    count = struct.unpack_from("<I", data, offset(export_rva) + 24)[0]
    names_rva = struct.unpack_from("<I", data, offset(export_rva) + 32)[0]

    out = []
    for i in range(count):
        name_rva = struct.unpack_from("<I", data, offset(names_rva) + i * 4)[0]
        start = offset(name_rva)
        end = data.index(b"\0", start)
        out.append(data[start:end].decode("ascii", "replace"))
    return out


def main() -> int:
    if len(sys.argv) < 2:
        raise SystemExit("usage: list_exports.py <module> [required name ...]")

    names = exports(sys.argv[1])
    print(f"{len(names)} exports: {', '.join(names)}")

    missing = [n for n in sys.argv[2:] if n not in names]
    if missing:
        print(f"missing exports: {', '.join(missing)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
