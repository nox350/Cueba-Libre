#!/usr/bin/env python3
"""Contrôle de la version minimale de macOS d'un paquet .app (critère V3, K38).

    tools/check-macos-minimum.py "<Cueba - Libre.app>"

Lit LSMinimumSystemVersion dans Info.plist, puis la version minimale (LC_BUILD_VERSION, minos)
de chaque architecture de chaque binaire Mach-O du paquet. Échoue si un binaire exige un macOS
plus récent que celui annoncé : l'application refuserait de démarrer sur un système que le
paquet dit accepter (erreur constatée le 2026-12-12 : 13.0 annoncé, Qt 6.12 exigeant 14.4).
Fonctionne sur tout système (lecture directe du format, sans otool).
"""
import pathlib
import plistlib
import struct
import sys

FAT_MAGIC, MH_MAGIC_64, LC_BUILD_VERSION = 0xCAFEBABE, 0xFEEDFACF, 0x32
ARCH = {0x1000007: "x86_64", 0x100000C: "arm64"}


def slices(data):
    if len(data) >= 8 and struct.unpack(">I", data[:4])[0] == FAT_MAGIC:
        for i in range(struct.unpack(">I", data[4:8])[0]):
            cpu, _, offset, size, _ = struct.unpack(">5I", data[8 + 20 * i:28 + 20 * i])
            yield cpu, data[offset:offset + size]
    elif len(data) >= 32 and struct.unpack("<I", data[:4])[0] == MH_MAGIC_64:
        yield struct.unpack("<I", data[4:8])[0], data


def minimums(data):
    for cpu, s in slices(data):
        offset = 32
        for _ in range(struct.unpack("<I", s[16:20])[0]):
            cmd, size = struct.unpack("<II", s[offset:offset + 8])
            if cmd == LC_BUILD_VERSION:
                v = struct.unpack("<I", s[offset + 12:offset + 16])[0]
                yield ARCH.get(cpu, hex(cpu)), (v >> 16, (v >> 8) & 0xFF)
            offset += size


def main():
    app = pathlib.Path(sys.argv[1])
    announced_text = plistlib.loads((app / "Contents/Info.plist").read_bytes())["LSMinimumSystemVersion"]
    announced = tuple(int(x) for x in announced_text.split("."))[:2]
    print(f"Minimum annoncé : {announced_text}")
    errors, count = [], 0
    for path in sorted(app.rglob("*")):
        if path.is_symlink() or not path.is_file():
            continue
        for arch, minimum in minimums(path.read_bytes()):
            count += 1
            if minimum > announced:
                errors.append(f"{path.relative_to(app)} ({arch}) exige macOS {minimum[0]}.{minimum[1]}")
    print(f"{count} binaires (par architecture) contrôlés")
    if not count:
        errors.append("aucun binaire Mach-O trouvé : dossier incorrect ?")
    for e in errors:
        print("ERREUR :", e)
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
