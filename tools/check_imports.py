#!/usr/bin/env python3
"""Refuse to ship a module that needs anything the machine may not have.

A host loads a VST3 by full path, and Windows does not search the module's own
folder for its dependencies unless the host asks for that. Cubase's scanner does
not ask, so a module that imports onnxruntime.dll, or the VC++ redistributable,
fails to load and lands on the blocklist as "(Unknown)". This checks the import
table of the built module and fails the build if it names anything but Windows.
"""

import struct
import sys

ALLOWED = {
    "kernel32.dll", "user32.dll", "gdi32.dll", "shell32.dll", "ole32.dll",
    "oleaut32.dll", "comdlg32.dll", "advapi32.dll", "wininet.dll", "ws2_32.dll",
    "shlwapi.dll", "winmm.dll", "d2d1.dll", "dxgi.dll", "d3d11.dll", "dcomp.dll",
    "imm32.dll", "comctl32.dll", "dwmapi.dll", "msvcrt.dll", "ntdll.dll",
    "d3d12.dll", "dwrite.dll", "windowscodecs.dll", "uxtheme.dll", "version.dll",
    "setupapi.dll", "crypt32.dll", "wintrust.dll", "secur32.dll", "bcrypt.dll",
    "dbghelp.dll", "psapi.dll", "rpcrt4.dll", "shcore.dll", "userenv.dll",
}


def imports(path):
    data = open(path, "rb").read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise SystemExit(f"{path} is not a PE file")

    coff = pe + 4
    machine, nsec, _, _, _, optsz, _ = struct.unpack_from("<HHIIIHH", data, coff)
    opt = coff + 20
    plus = struct.unpack_from("<H", data, opt)[0] == 0x20B
    dd = opt + (112 if plus else 96)
    imp_rva = struct.unpack_from("<I", data, dd + 8)[0]

    sections = []
    sec = opt + optsz
    for i in range(nsec):
        name = data[sec + i * 40: sec + i * 40 + 8].rstrip(b"\0").decode("latin1")
        vsz, va, rsz, raw = struct.unpack_from("<IIII", data, sec + i * 40 + 8)
        sections.append((name, va, max(vsz, rsz), raw))

    def offset(rva):
        for _, va, size, raw in sections:
            if va <= rva < va + size:
                return raw + (rva - va)
        return None

    names = []
    at = offset(imp_rva)
    while at is not None:
        entry = data[at:at + 20]
        if len(entry) < 20 or entry == b"\0" * 20:
            break
        name_rva = struct.unpack_from("<I", entry, 12)[0]
        if name_rva == 0:
            break
        no = offset(name_rva)
        names.append(data[no:data.index(b"\0", no)].decode("latin1"))
        at += 20

    return machine, names


def main():
    if len(sys.argv) < 2:
        raise SystemExit("usage: check_imports.py <module.vst3>")
    path = sys.argv[1]
    machine, names = imports(path)

    print(f"{path}: machine 0x{machine:04x} ({'x64' if machine == 0x8664 else 'NOT x64'})")
    bad = []
    for n in names:
        low = n.lower()
        ok = low in ALLOWED or low.startswith("api-ms-win-") or low.startswith("ext-ms-")
        print(f"  {'ok  ' if ok else 'BAD '} {n}")
        if not ok:
            bad.append(n)

    if machine != 0x8664:
        print("FAIL: the module is not x64")
        return 1

    if bad:
        print("FAIL: the module needs DLLs that may not be on the machine: " + ", ".join(bad))
        return 1

    print(f"PASS: {len(names)} imports, all of them Windows")
    return 0


if __name__ == "__main__":
    sys.exit(main())
