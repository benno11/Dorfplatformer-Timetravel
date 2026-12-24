import importlib.util
import pathlib
import struct
import tempfile
import unittest
import zipfile

spec = importlib.util.spec_from_file_location("native_nx", pathlib.Path(__file__).with_name("check-native-nx.py"))
nx = importlib.util.module_from_spec(spec)
spec.loader.exec_module(nx)


def elf(bits, stack=6, load=5):
    ident = b"\x7fELF" + bytes([1 if bits == 32 else 2, 1, 1]) + bytes(9)
    fmt = "<16sHHIIIIIHHHHHH" if bits == 32 else "<16sHHIQQQIHHHHHH"
    ph = "<IIIIIIII" if bits == 32 else "<IIQQQQQQ"
    size, entry = struct.calcsize(fmt), struct.calcsize(ph)
    header = struct.pack(fmt, ident, 3, 3 if bits == 32 else 62, 1, 0, size, 0, 0, size, entry, 2, 0, 0, 0)
    def seg(kind, flags):
        return struct.pack(ph, *( (kind, 0, 0, 0, 0, 0, flags, 0) if bits == 32 else (kind, flags, 0, 0, 0, 0, 0, 0) ))
    return header + seg(1, load) + seg(nx.GNU_STACK, stack)


def pe(bits, nx_flag=True, flags=0x60000020, name=b".text"):
    offset, optional = 0x80, 240 if bits == 64 else 224
    data = bytearray(offset+24+optional+40)
    data[:2] = b"MZ"
    struct.pack_into("<I", data, 0x3C, offset)
    data[offset:offset+4] = b"PE\0\0"
    struct.pack_into("<HHIIIHH", data, offset+4, 0x8664 if bits == 64 else 0x14C, 1, 0, 0, 0, optional, 0)
    struct.pack_into("<H", data, offset+24, 0x20B if bits == 64 else 0x10B)
    struct.pack_into("<H", data, offset+24+70, 0x100 if nx_flag else 0)
    struct.pack_into("<8s", data, offset+24+optional, name)
    struct.pack_into("<I", data, offset+24+optional+36, flags)
    return data


class NativeNxTest(unittest.TestCase):
    def test_elf32_and_64(self):
        for bits in (32, 64):
            self.assertEqual(nx.check_elf(elf(bits)), "x86" if bits == 32 else "x86_64")
            with self.assertRaisesRegex(ValueError, "executable GNU_STACK"):
                nx.check_elf(elf(bits, stack=7))
            with self.assertRaisesRegex(ValueError, "writable and executable"):
                nx.check_elf(elf(bits, load=7))

    def test_pe32_and_64(self):
        for bits in (32, 64):
            self.assertEqual(nx.check_pe(pe(bits)), "x86" if bits == 32 else "x86_64")
            with self.assertRaisesRegex(ValueError, "NX_COMPAT"):
                nx.check_pe(pe(bits, nx_flag=False))
            with self.assertRaisesRegex(ValueError, "writable executable"):
                nx.check_pe(pe(bits, flags=0xE0000020))
            with self.assertRaisesRegex(ValueError, "executable PE data"):
                nx.check_pe(pe(bits, name=b".rdata"))

    def test_apk_native_libraries(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "game.apk"
            with zipfile.ZipFile(path, "w") as apk:
                apk.writestr("lib/x86/libplatformer.so", elf(32))
                apk.writestr("lib/x86_64/libplatformer.so", elf(64))
            self.assertEqual(nx.check_apk(path), {"x86", "x86_64"})
            with zipfile.ZipFile(path, "a") as apk:
                apk.writestr("lib/x86_64/libunsafe.so", elf(64, stack=7))
            with self.assertRaisesRegex(ValueError, "libunsafe.so"):
                nx.check_apk(path)


if __name__ == "__main__":
    unittest.main()
