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
#  - la licence du résultat est contrôlée à la fin (config.h, ldd) : le script échoue sinon.
set -euo pipefail

VERSION="${1:-9.0.2}"
# SHA-256 des archives validées (vérifiées le 2026-11-22, signature GPG bonne).
declare -A SHA256=(
    [9.0.2]=8c3850283eb25fa026482078a04051e0be17347b09ef81a0849bec15a96e002e
)
KEY_FPR=FCF986EA15E6E293A5644F10B4322F04D67658D8 # « FFmpeg release signing key »

if [[ -z "${SHA256[$VERSION]:-}" ]]; then
    echo "Version $VERSION non validée : ajoutez son SHA-256 au script après vérification." >&2
    exit 1
fi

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
echo "${SHA256[$VERSION]}  $TARBALL" | sha256sum --check --quiet \
    || { echo "SHA-256 différent de la valeur validée." >&2; exit 1; }

echo "== Extraction"
rm -rf "ffmpeg-$VERSION"
tar -xf "$TARBALL"
cd "ffmpeg-$VERSION"

echo "== Configuration (LGPL 2.1+)"
./configure \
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
make -j"$(nproc)"
make install

echo "== Contrôle du résultat"
LIBS=(libavcodec libavformat libavutil libswresample libswscale libavfilter)
for lib in "${LIBS[@]}"; do
    so="$(ls "$PREFIX"/lib/"$lib".so.* | head -n 1)"
    # Seules des bibliothèques de FFmpeg elles-mêmes, de la libc et du chargeur sont admises.
    extra="$(ldd "$so" | awk '{print $1}' \
        | grep -vE '^(linux-vdso|/lib64/ld-linux|libc\.so|libm\.so|libpthread|libdl|librt|libav|libsw)' || true)"
    if [[ -n "$extra" ]]; then
        echo "$lib dépend de bibliothèques externes : $extra" >&2
        exit 1
    fi
done
grep -q -- "--enable-gpl\|--enable-nonfree" "$PREFIX/lib/pkgconfig/libavutil.pc" && exit 1 || true
echo
echo "FFmpeg $VERSION (LGPL 2.1+) installée dans : $PREFIX"
echo "Pour CMake : -DCUEBA_FFMPEG_ROOT=\"$PREFIX\""
