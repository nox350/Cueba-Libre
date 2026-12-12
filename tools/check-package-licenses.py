#!/usr/bin/env python3
"""Contrôle des licences d'un paquet installé (point 5, critère V3), sur les trois systèmes.

    tools/check-package-licenses.py <dossier installé> <linux|windows|macos|appimage>

1. Les fichiers de licence attendus sont présents (LICENSE.txt, LISEZMOI.txt, Qt, FFmpeg…).
2. Chaque bibliothèque Qt embarquée appartient à la liste revue : modules de qtbase, qtsvg et
   qtwayland dont le SBOM de Qt 6.12.0 permet la LGPL-3.0 (vérifié le 2026-12-12). Un module
   nouveau (tiré par une dépendance ou un outil de déploiement) fait échouer le contrôle : sa
   licence doit être revue avant de l'ajouter ici.
"""
import pathlib
import re
import sys

REVIEWED_QT = {
    "Core", "Gui", "Widgets", "Network", "DBus", "OpenGL", "Svg",
    "WaylandClient", "WlShellIntegration", "XcbQpa",
    "EglFSDeviceIntegration", "EglFsKmsGbmSupport", "EglFsKmsSupport",
}
COMMON = ["LICENSE.txt", "LISEZMOI.txt", "LGPL-3.0.txt", "Qt-composants-tiers.txt",
          "FFmpeg-LGPL-2.1.txt", "FFmpeg-LICENSE.md"]
EXPECTED = {
    "linux": ("share/doc/cueba-libre", COMMON + ["ICU-LICENSE.txt"]),
    "appimage": ("usr/share/doc/cueba-libre", COMMON + ["ICU-LICENSE.txt", "appimage-runtime/libfuse-LGPL2.txt",
                                                        "appimage-runtime/type2-runtime-LICENSE"]),
    "windows": ("licences", COMMON + ["miniaudio-LICENSE.txt"]),
    "macos": ("Cueba - Libre.app/Contents/Resources/licences", COMMON + ["miniaudio-LICENSE.txt"]),
}
# libQt6Core.so.6, Qt6Core.dll, QtCore.framework
QT_LIB = re.compile(r"^(?:lib)?Qt6([A-Za-z]+)(?:\.so|\.dll)|^Qt([A-Za-z]+)\.framework$")


def main():
    root, system = pathlib.Path(sys.argv[1]), sys.argv[2]
    folder, files = EXPECTED[system]
    errors = [f"licence absente : {folder}/{f}" for f in files if not (root / folder / f).is_file()]
    found = set()
    for path in root.rglob("*"):
        m = QT_LIB.match(path.name)
        if m:
            found.add(m.group(1) or m.group(2))
    errors += [f"module Qt non revu : {name}" for name in sorted(found - REVIEWED_QT)]
    print("Modules Qt embarqués :", ", ".join(sorted(found)) or "aucun")
    if not found:
        errors.append("aucune bibliothèque Qt trouvée : dossier incorrect ?")
    for e in errors:
        print("ERREUR :", e)
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
