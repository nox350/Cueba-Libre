#!/usr/bin/env bash
# Fabrique l'AppImage Linux de Cueba - Libre à partir d'un dossier de compilation déjà compilé.
#   tools/make-appimage.sh <dossier de compilation> [dossier de sortie]
# Résultat : Cueba-Libre-<version>-Linux-x86_64.AppImage
#
# Étapes : « cmake --install » dans un AppDir (Qt et FFmpeg LGPL y sont copiés par les règles
# d'installation), puis appimagetool. appimagetool et le runtime AppImage sont des versions
# épinglées, vérifiées par leur empreinte SHA-256 et rangées dans $CUEBA_DEPS/appimage.
set -euo pipefail

APPIMAGETOOL_VERSION=1.9.1
APPIMAGETOOL_SHA256=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
RUNTIME_VERSION=20251108
RUNTIME_SHA256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

build="${1:?Usage : $0 <dossier de compilation> [dossier de sortie]}"
dest="${2:-.}"
[[ "$(uname -m)" == x86_64 ]] || { echo "Seul x86_64 est pris en charge." >&2; exit 1; }
version="$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$build/CMakeCache.txt")"
[[ -n "$version" ]] || { echo "Version introuvable dans $build/CMakeCache.txt" >&2; exit 1; }

tools="${CUEBA_DEPS:-$HOME/.local/share/cueba-libre-deps}/appimage"
mkdir -p "$tools"
fetch() { # fetch <url> <fichier> <sha256>
    local url="$1" file="$tools/$2" sum="$3"
    if [[ ! -f "$file" ]] || ! echo "$sum  $file" | sha256sum -c --quiet - 2>/dev/null; then
        curl -fsSL -o "$file.part" "$url"
        echo "$sum  $file.part" | sha256sum -c --quiet - || { echo "Empreinte incorrecte : $url" >&2; rm -f "$file.part"; exit 1; }
        mv "$file.part" "$file"
    fi
    chmod +x "$file"
}
fetch "https://github.com/AppImage/appimagetool/releases/download/$APPIMAGETOOL_VERSION/appimagetool-x86_64.AppImage" \
      "appimagetool-$APPIMAGETOOL_VERSION-x86_64.AppImage" "$APPIMAGETOOL_SHA256"
fetch "https://github.com/AppImage/type2-runtime/releases/download/$RUNTIME_VERSION/runtime-x86_64" \
      "runtime-$RUNTIME_VERSION-x86_64" "$RUNTIME_SHA256"

appdir="$(mktemp -d)/Cueba-Libre.AppDir"
trap 'rm -rf "$(dirname "$appdir")"' EXIT
cmake --install "$build" --prefix "$appdir/usr" >/dev/null

# Licences du runtime de l'AppImage (MIT, libfuse LGPL-2.1 et autres bibliothèques liées
# statiquement), à côté de celles de l'application.
mkdir -p "$appdir/usr/share/doc/cueba-libre/appimage-runtime"
cp "$(dirname "$0")/../third_party/licenses/appimage-runtime/"* "$appdir/usr/share/doc/cueba-libre/appimage-runtime/"

# Racine de l'AppDir : point d'entrée, lanceur du bureau et icône.
ln -s usr/bin/cueba-libre "$appdir/AppRun"
cp "$appdir/usr/share/applications/cueba-libre.desktop" "$appdir/"
cp "$appdir/usr/share/icons/hicolor/256x256/apps/cueba-libre.png" "$appdir/cueba-libre.png"
ln -s cueba-libre.png "$appdir/.DirIcon"

mkdir -p "$dest"
out="$(cd "$dest" && pwd)/Cueba-Libre-$version-Linux-x86_64.AppImage"
# --appimage-extract-and-run : appimagetool fonctionne aussi sans FUSE (machines de compilation).
ARCH=x86_64 "$tools/appimagetool-$APPIMAGETOOL_VERSION-x86_64.AppImage" --appimage-extract-and-run \
    --no-appstream --runtime-file "$tools/runtime-$RUNTIME_VERSION-x86_64" "$appdir" "$out"
echo "AppImage : $out"
