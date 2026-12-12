#!/usr/bin/env bash
# Archives source jointes à chaque version de Cueba - Libre (point 5, décision de l'auteur du
# 2026-12-12 : les sources accompagnent les paquets, au même endroit) :
#   - Cueba - Libre (GPL-3.0-or-later) : le dépôt à la version publiée (git archive) ;
#   - FFmpeg (LGPL 2.1+) : l'archive officielle utilisée par tools/build-ffmpeg.sh ;
#   - Qt 6.12.0 (LGPL-3.0) : qtbase, qtsvg, qtwayland, les seuls modules embarqués ;
#   - runtime de l'AppImage : libfuse 3.15.0 (LGPL 2.1, liée statiquement) avec le correctif
#     appliqué par AppImage, et le source du runtime lui-même (MIT), pour pouvoir le refaire.
# Chaque archive tierce est vérifiée par son SHA-256 (valeurs publiées par ses auteurs).
#
#   tools/make-source-archives.sh <dossier de sortie> [révision git, HEAD par défaut]
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
dest="${1:?Usage : $0 <dossier de sortie> [révision]}"
rev="${2:-HEAD}"
mkdir -p "$dest"
dest="$(cd "$dest" && pwd)"

version="$(sed -n '/^project(CuebaLibre/,/)/s/^ *VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")"
[[ -n "$version" ]] || { echo "Version introuvable dans CMakeLists.txt" >&2; exit 1; }

fetch() { # fetch <url> <fichier> [sha256]
    local url="$1" file="$dest/$2" sum="${3:-}"
    curl -fsSL --retry 3 --max-time 900 -o "$file.part" "$url"
    if [[ -n "$sum" ]]; then
        echo "$sum  $file.part" | sha256sum -c --quiet - || { echo "Empreinte incorrecte : $url" >&2; rm -f "$file.part"; exit 1; }
    fi
    mv "$file.part" "$file"
    echo "  $2"
}

echo "== Cueba - Libre $version ($rev)"
git -C "$root" archive --format=tar.gz --prefix="Cueba-Libre-$version/" \
    -o "$dest/Cueba-Libre-$version-sources.tar.gz" "$rev"
echo "  Cueba-Libre-$version-sources.tar.gz"

echo "== FFmpeg"
ffmpeg_version="$(sed -n 's/^VERSION="\${1:-\([0-9.]*\)}"/\1/p' "$root/tools/build-ffmpeg.sh")"
ffmpeg_sha="$(sed -n "s/^ *$ffmpeg_version) EXPECTED_SHA256=\([0-9a-f]*\).*/\1/p" "$root/tools/build-ffmpeg.sh")"
[[ -n "$ffmpeg_version" && -n "$ffmpeg_sha" ]] || { echo "Version de FFmpeg introuvable dans tools/build-ffmpeg.sh" >&2; exit 1; }
fetch "https://ffmpeg.org/releases/ffmpeg-$ffmpeg_version.tar.xz" "ffmpeg-$ffmpeg_version.tar.xz" "$ffmpeg_sha"

echo "== Qt 6.12.0"
qt=https://download.qt.io/official_releases/qt/6.12/6.12.0/submodules
fetch "$qt/qtbase-everywhere-src-6.12.0.tar.xz" qtbase-everywhere-src-6.12.0.tar.xz \
      a951bd163c7b80fc6b8c88d7668fb56abf91c152373e13c10666763238131307
fetch "$qt/qtsvg-everywhere-src-6.12.0.tar.xz" qtsvg-everywhere-src-6.12.0.tar.xz \
      e4ab39534ec97987b1b9b60ef7f4d3253d5912a69f8c713a01753174a4029331
fetch "$qt/qtwayland-everywhere-src-6.12.0.tar.xz" qtwayland-everywhere-src-6.12.0.tar.xz \
      ae14d9bcf1bb3c300a3ab2e6a53f50284e5c6c966a4ac4cc5aedcb1bc74e4d02

echo "== Runtime de l'AppImage (type2-runtime 20251108)"
runtime_commit=dd6cebedcbddde9c82f89b011e8e1d40b6e43868 # étiquette 20251108
fetch https://github.com/libfuse/libfuse/releases/download/fuse-3.15.0/fuse-3.15.0.tar.xz fuse-3.15.0.tar.xz \
      70589cfd5e1cff7ccd6ac91c86c01be340b227285c5e200baa284e401eea2ca0
fetch "https://github.com/AppImage/type2-runtime/archive/$runtime_commit.tar.gz" \
      "type2-runtime-20251108-sources.tar.gz"

( cd "$dest" && sha256sum -- *.tar.* > SHA256SUMS-sources.txt )
echo "Archives source dans $dest"
