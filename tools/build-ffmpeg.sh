#!/usr/bin/env bash
# Compile FFmpeg en configuration LGPL 2.1+ pour Cueba - Libre, hors du dépôt.
#
#   tools/build-ffmpeg.sh [version]        (par défaut : la version figée ci-dessous)
#
# Résultat : $CUEBA_DEPS/ffmpeg-<version> (CUEBA_DEPS vaut par défaut
# ~/.local/share/cueba-libre-deps). CMake le trouve avec -DCUEBA_FFMPEG_ROOT=<ce dossier>.
#
# Garanties :
#  - l'archive vient de https://ffmpeg.org/releases ; sa signature GPG est vérifiée avec la clé
#    de publication de FFmpeg (empreinte figée ci-dessous) et son SHA-256 avec la valeur figée ;
#  - jamais --enable-gpl, --enable-nonfree ni --enable-lib* ; --disable-autodetect empêche
#    toute bibliothèque du système d'être liée implicitement ;
#  - la licence du résultat est contrôlée à la fin (config.h, dépendances des bibliothèques) : le
#    script échoue sinon.
#
# Systèmes : Linux, macOS (bash 3.2 suffit), Windows dans un shell MSYS2 où l'environnement MSVC
# est chargé (cl.exe dans le PATH) ; FFmpeg y est alors compilée par MSVC (--toolchain=msvc).
set -euo pipefail

VERSION="${1:-9.0.2}"
# SHA-256 des archives validées (vérifiées le 2026-11-22, signature GPG bonne).
case "$VERSION" in
    9.0.2) EXPECTED_SHA256=8c3850283eb25fa026482078a04051e0be17347b09ef81a0849bec15a96e002e ;;
    *) echo "Version $VERSION non validée : ajoutez son SHA-256 au script après vérification." >&2
       exit 1 ;;
esac
KEY_FPR=FCF986EA15E6E293A5644F10B4322F04D67658D8 # « FFmpeg release signing key »

case "$(uname -s)" in
    Linux) OS=linux ;;
    Darwin) OS=macos ;;
    MINGW* | MSYS*) OS=windows ;;
    *) echo "Système non pris en charge : $(uname -s)" >&2; exit 1 ;;
esac

sha256_of() {
    if command -v sha256sum >/dev/null; then sha256sum "$1" | awk '{print $1}'; else shasum -a 256 "$1" | awk '{print $1}'; fi
}

DEPS="${CUEBA_DEPS:-$HOME/.local/share/cueba-libre-deps}"
PREFIX="$DEPS/ffmpeg-$VERSION"
WORK="${XDG_CACHE_HOME:-$HOME/.cache}/cueba-libre-deps/ffmpeg-$VERSION-build"
TARBALL="ffmpeg-$VERSION.tar.xz"
mkdir -p "$WORK"
cd "$WORK"

echo "== Téléchargement de $TARBALL"
for f in "$TARBALL" "$TARBALL.asc"; do
    [[ -f "$f" ]] || curl -fsS --max-time 600 -O "https://ffmpeg.org/releases/$f"
done
[[ -f ffmpeg-devel.asc ]] || curl -fsS --max-time 60 -o ffmpeg-devel.asc https://ffmpeg.org/ffmpeg-devel.asc

echo "== Vérification de la signature et du SHA-256"
GNUPGHOME="$(mktemp -d)"
export GNUPGHOME
trap 'rm -rf "$GNUPGHOME"' EXIT
gpg --batch --quiet --import ffmpeg-devel.asc
gpg --batch --status-fd 1 --verify "$TARBALL.asc" "$TARBALL" 2>/dev/null | grep -q "VALIDSIG $KEY_FPR " \
    || { echo "Signature invalide ou clé inattendue." >&2; exit 1; }
[[ "$(sha256_of "$TARBALL")" == "$EXPECTED_SHA256" ]] \
    || { echo "SHA-256 différent de la valeur validée." >&2; exit 1; }

echo "== Extraction"
rm -rf "ffmpeg-$VERSION"
tar -xf "$TARBALL"
cd "ffmpeg-$VERSION"

echo "== Configuration (LGPL 2.1+)"
EXTRA=()
[[ "$OS" == windows ]] && EXTRA+=(--toolchain=msvc)
# macOS : même version minimale du système que l'application (CMAKE_OSX_DEPLOYMENT_TARGET).
if [[ "$OS" == macos ]]; then
    export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-13.0}"
    echo "macOS minimal : $MACOSX_DEPLOYMENT_TARGET"
fi
./configure \
    ${EXTRA[@]+"${EXTRA[@]}"} \
    --prefix="$PREFIX" \
    --enable-shared --disable-static --enable-pic \
    --disable-autodetect \
    --disable-programs --disable-doc \
    --disable-avdevice --disable-network \
    --extra-version=cueba-libre

# Contrôles avant compilation : aucune option GPL ou non libre active.
for flag in CONFIG_GPL CONFIG_NONFREE CONFIG_VERSION3; do
    grep -q "^#define $flag 0" config.h || { echo "$flag n'est pas à 0 : configuration refusée." >&2; exit 1; }
done

echo "== Compilation"
make -j"$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"
make install

echo "== Contrôle du résultat"
# Seules des bibliothèques de FFmpeg elles-mêmes et du système de base sont admises.
deps_of() {
    case "$OS" in
        linux) ldd "$1" | awk '{print $1}' \
                   | grep -vE '^(linux-vdso|/lib64/ld-linux|libc\.so|libm\.so|libpthread|libdl|librt|libav|libsw)' || true ;;
        # macOS : les frameworks de /System/Library sont des composants du système lui-même
        # (exception « bibliothèques système » de la LGPL), pas des bibliothèques externes.
        macos) otool -L "$1" | tail -n +2 | awk '{print $1}' \
                   | grep -vE '^(/usr/lib/libSystem|/usr/lib/libiconv|/usr/lib/libz|/System/Library/Frameworks/|@rpath/libav|@rpath/libsw|'"$PREFIX"'/lib/lib(av|sw))' || true ;;
        windows) objdump -p "$1" | awk '/DLL Name:/ {print $3}' \
                   | grep -viE '^(av|sw)[a-z]*-[0-9]+\.dll$|^(kernel32|user32|advapi32|bcrypt|ole32|shell32|ws2_32|secur32|ucrtbase|vcruntime140(_1)?|msvcp140)\.dll$|^api-ms-win-' || true ;;
    esac
}
LIBS=(libavcodec libavformat libavutil libswresample libswscale libavfilter)
for lib in "${LIBS[@]}"; do
    case "$OS" in
        linux) file="$(ls "$PREFIX"/lib/"$lib".so.* | head -n 1)" ;;
        macos) file="$(ls "$PREFIX"/lib/"$lib".*.dylib | head -n 1)" ;;
        windows) file="$(ls "$PREFIX"/bin/"${lib#lib}"-*.dll | head -n 1)" ;;
    esac
    extra="$(deps_of "$file")"
    if [[ -n "$extra" ]]; then
        echo "$lib dépend de bibliothèques externes : $extra" >&2
        exit 1
    fi
done
if [[ "$OS" == windows ]]; then
    # Compilée par MSVC, FFmpeg installe ses bibliothèques d'import (avcodec.lib…) dans bin/ ;
    # les fichiers .pc les annoncent dans lib/.
    for implib in "$PREFIX"/bin/*.lib; do
        [[ -e "$implib" ]] && mv "$implib" "$PREFIX/lib/"
    done
    for lib in avcodec avformat avutil swresample; do
        [[ -f "$PREFIX/lib/$lib.lib" ]] || { echo "Bibliothèque d'import $lib.lib introuvable." >&2; exit 1; }
    done
    # CMake (hors MSYS2) lit ces fichiers : chemin Windows « C:/… » à la place du chemin MSYS2.
    WINPREFIX="$(cygpath -m "$PREFIX")"
    # FFmpeg compilée par MSVC écrit aussi des chemins complets hors de « prefix= » : tous remplacés.
    sed -i "s|$PREFIX|$WINPREFIX|g" "$PREFIX"/lib/pkgconfig/*.pc
    if grep -q "^[a-z]*=/[a-z]/" "$PREFIX"/lib/pkgconfig/*.pc; then
        echo "Chemins MSYS2 restants dans les fichiers .pc :" >&2
        grep "^[a-z]*=/[a-z]/" "$PREFIX"/lib/pkgconfig/*.pc >&2
        exit 1
    fi
fi
grep -q -- "--enable-gpl\|--enable-nonfree" "$PREFIX/lib/pkgconfig/libavutil.pc" && exit 1 || true
echo
echo "FFmpeg $VERSION (LGPL 2.1+) installée dans : $PREFIX"
echo "Pour CMake : -DCUEBA_FFMPEG_ROOT=\"$PREFIX\""
