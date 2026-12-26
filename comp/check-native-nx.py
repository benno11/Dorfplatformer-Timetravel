#!/usr/bin/env python3
"""Reject x86/x64 packages with executable stacks or writable executable data."""
import argparse
import pathlib
import struct
import sys
import zipfile


X86_ELF = {3: "x86", 62: "x86_64"}
X86_PE = {0x14C: "x86", 0x8664: "x86_64"}
GNU_STACK = 0x6474E551


def check_elf(data):
    if data[:4] != b"\x7fELF" or len(data) < 16:
        raise ValueError("not an ELF image")
    elf_class, order = data[4:6]
    if order != 1 or elf_class not in (1, 2):
        raise ValueError("unsupported ELF encoding")
    fmt = "<16sHHIIIIIHHHHHH" if elf_class == 1 else "<16sHHIQQQIHHHHHH"
    header = struct.unpack_from(fmt, data)
    machine, phoff, entsize, count = header[2], header[5], header[9], header[10]
    arch = X86_ELF.get(machine)
    if arch is None:
        return None
    if elf_class != (1 if arch == "x86" else 2):
        raise ValueError("ELF class disagrees with architecture")
    fmt = "<IIIIIIII" if elf_class == 1 else "<IIQQQQQQ"
    if not count or entsize < struct.calcsize(fmt) or phoff + entsize * count > len(data):
        raise ValueError("invalid ELF program headers")
    stack = False
    load = False
    for i in range(count):
        fields = struct.unpack_from(fmt, data, phoff + i * entsize)
        kind, flags = fields[0], fields[6 if elf_class == 1 else 1]
        if kind == GNU_STACK:
            if flags & 1:
                raise ValueError("executable GNU_STACK")
            stack = True
        if kind == 1:  # PT_LOAD
            load = True
            if flags & 3 == 3:
                raise ValueError("writable and executable ELF load segment")
    if not stack or not load:
        raise ValueError("missing explicit non-executable stack or load segments")
    return arch


def check_pe(data):
    if data[:2] != b"MZ":
        raise ValueError("not a PE image")
    offset = struct.unpack_from("<I", data, 0x3C)[0]
    if data[offset:offset+4] != b"PE\0\0":
        raise ValueError("invalid PE signature")
    machine, sections, _, _, _, optsize, _ = struct.unpack_from("<HHIIIHH", data, offset+4)
    arch = X86_PE.get(machine)
    if arch is None:
        return None
    opt = offset + 24
    if optsize < 72 or opt + optsize + sections * 40 > len(data) or not sections:
        raise ValueError("invalid PE optional/section headers")
    if struct.unpack_from("<H", data, opt)[0] != (0x10B if arch == "x86" else 0x20B):
        raise ValueError("PE optional header disagrees with architecture")
    if not struct.unpack_from("<H", data, opt+70)[0] & 0x0100:
        raise ValueError("PE image lacks NX_COMPAT")
    for i in range(sections):
        section = opt + optsize + i * 40
        name = data[section:section+8].rstrip(b"\0")
        flags = struct.unpack_from("<I", data, section+36)[0]
        if flags & 0x20000000:  # IMAGE_SCN_MEM_EXECUTE
            if flags & 0x80000000:
                raise ValueError(f"writable executable PE section {name!r}")
            if name in (b".data", b".rdata", b".bss", b".rsrc", b".reloc", b".idata", b".edata", b".tls"):
                raise ValueError(f"executable PE data section {name!r}")
    return arch


def check_image(data):
    if data[:4] == b"\x7fELF":
        return check_elf(data)
    if data[:2] == b"MZ":
        return check_pe(data)
    raise ValueError("unsupported native image")


def check_apk(path):
    game_abis = set()
    with zipfile.ZipFile(path) as apk:
        for name in apk.namelist():
            parts = name.split("/")
            if len(parts) != 3 or parts[0] != "lib" or parts[1] not in ("x86", "x86_64") or not name.endswith(".so"):
                continue
            try:
                arch = check_elf(apk.read(name))
                if arch != parts[1]:
                    raise ValueError(f"wrong ABI (expected {parts[1]}, got {arch})")
            except (ValueError, struct.error) as error:
                raise ValueError(f"{name}: {error}") from error
            print(f"{path}:{name}: NX verified")
            if parts[2] == "libplatformer.so":
                game_abis.add(arch)
    return game_abis


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--android-splits", action="store_true", help="require both x86 game libraries across the APK set")
    parser.add_argument("files", nargs="+", type=pathlib.Path)
    args = parser.parse_args()
    abis = set()
    failed = False
    for path in args.files:
        try:
            if path.suffix.lower() == ".apk":
                abis.update(check_apk(path))
            else:
                arch = check_image(path.read_bytes())
                print(f"{path}: {arch or 'non-x86 (not checked)'} NX" + (" verified" if arch else ""))
        except (OSError, ValueError, struct.error, zipfile.BadZipFile) as error:
            print(f"NX check failed: {path}: {error}", file=sys.stderr)
            failed = True
    if args.android_splits and abis != {"x86", "x86_64"}:
        print(f"NX check failed: missing Android x86 game ABIs: { {'x86', 'x86_64'} - abis }", file=sys.stderr)
        failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
