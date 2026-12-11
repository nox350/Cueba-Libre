#!/usr/bin/env python3
"""Installe Qt (MSVC 2022, 64 bits) depuis le dépôt officiel de Qt, pour GitHub Actions.

    python tools/ci/install-qt-windows.py <version> <dossier>     ex. 6.12.0 D:/a/Qt

Pourquoi ce script : depuis Qt 6.12, le dépôt Windows range chaque compilateur dans son propre
dossier (qt6_6120/qt6_6120_msvc2022_64/), qu'aqtinstall 3.3.0 ne sait pas encore lire. Les
binaires sont les mêmes que ceux de l'installateur officiel.

Garanties : liste des paquets vérifiée par son SHA-256 publié (Updates.xml.sha256), chaque
archive par son SHA-1 publié par download.qt.io (même si le téléchargement passe par un miroir).
Seul le nécessaire est installé : qtbase (Core, Gui, Widgets, Test…), d3dcompiler_47 et
opengl32sw (rendu de secours de Qt sous Windows).
Résultat : <dossier>/<version>/msvc2022_64 (à passer à CMake par CMAKE_PREFIX_PATH).
"""

import hashlib
import subprocess
import sys
import urllib.request
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = "https://download.qt.io/online/qtsdkrepository/windows_x86/desktop"
WANTED = ("qtbase-", "d3dcompiler_47-", "opengl32sw-")


def fetch(url: str) -> bytes:
    with urllib.request.urlopen(url, timeout=600) as r:
        return r.read()


def main() -> int:
    version, out = sys.argv[1], Path(sys.argv[2])
    compact = version.replace(".", "")
    base = f"{ROOT}/qt6_{compact}/qt6_{compact}_msvc2022_64"
    package = f"qt.qt6.{compact}.win64_msvc2022_64"

    updates = fetch(f"{base}/Updates.xml")
    expected = fetch(f"{base}/Updates.xml.sha256").decode().split()[0]
    if hashlib.sha256(updates).hexdigest() != expected:
        print("Updates.xml : SHA-256 différent de la valeur publiée.", file=sys.stderr)
        return 1

    node = next((p for p in ET.fromstring(updates).findall("PackageUpdate") if p.findtext("Name") == package), None)
    if node is None:
        print(f"Paquet {package} introuvable dans le dépôt.", file=sys.stderr)
        return 1
    pkg_version = node.findtext("Version")
    archives = [a.strip() for a in (node.findtext("DownloadableArchives") or "").split(",")]
    archives = [a for a in archives if a.startswith(WANTED)]
    if len(archives) != len(WANTED):
        print(f"Archives attendues introuvables : {archives}", file=sys.stderr)
        return 1

    # Les archives de Qt 6.12 se décompressent à plat : on les place directement dans le préfixe.
    prefix = out / version / "msvc2022_64"
    prefix.mkdir(parents=True, exist_ok=True)
    for name in archives:
        url = f"{base}/{package}/{pkg_version}{name}"
        sha1 = fetch(url + ".sha1").decode().split()[0]
        data = fetch(url)
        if hashlib.sha1(data).hexdigest() != sha1:
            print(f"{name} : SHA-1 différent de la valeur publiée.", file=sys.stderr)
            return 1
        path = out / name
        path.write_bytes(data)
        subprocess.run(["7z", "x", "-y", f"-o{prefix}", str(path)], check=True, stdout=subprocess.DEVNULL)
        path.unlink()
        print(f"{name} : vérifiée et extraite")

    # Rendu de secours : Qt cherche ces deux bibliothèques à côté de ses propres DLL.
    for dll in prefix.glob("*.dll"):
        dll.replace(prefix / "bin" / dll.name)
    if not (prefix / "lib" / "cmake" / "Qt6" / "Qt6Config.cmake").exists():
        print(f"Installation incomplète : {prefix}", file=sys.stderr)
        return 1
    print(f"Qt {version} installée dans : {prefix}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
