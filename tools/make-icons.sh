#!/usr/bin/env bash
# Fabrique les icônes de l'application à partir de l'icône de l'auteur
# (resources/branding/cueba-libre-icone.svg) : PNG pour Linux, .ico pour Windows, .icns pour macOS.
# Les fichiers produits sont versionnés dans resources/icons/ : la compilation n'a pas besoin
# d'Inkscape. À relancer seulement quand l'icône change.
#
# Outils : Inkscape (commande « inkscape » ou flatpak org.inkscape.Inkscape), icotool (icoutils),
# python3 (pour le .icns, format simple : en-tête puis images PNG).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
src="$root/resources/branding/cueba-libre-icone.svg"
out="$root/resources/icons"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

if command -v inkscape >/dev/null; then
    inkscape_cmd=(inkscape)
elif flatpak info org.inkscape.Inkscape >/dev/null 2>&1; then
    inkscape_cmd=(flatpak run "--filesystem=$work" org.inkscape.Inkscape)
else
    echo "Inkscape introuvable." >&2
    exit 1
fi
command -v icotool >/dev/null || { echo "icotool introuvable (paquet icoutils)." >&2; exit 1; }

cp "$src" "$work/icone.svg"
mkdir -p "$out"
sizes=(16 24 32 48 64 128 256 512 1024)
for s in "${sizes[@]}"; do
    # Zone du dessin (la page du fichier source est en A4), image carrée de s × s pixels.
    "${inkscape_cmd[@]}" "$work/icone.svg" --export-area-drawing --export-type=png \
        --export-width="$s" --export-height="$s" --export-filename="$work/$s.png" 2>/dev/null
    cp "$work/$s.png" "$out/cueba-libre-$s.png"
done

# Windows : 256 px stockée en PNG, les petites tailles en BMP (lues par toutes les versions).
icotool -c -o "$out/cueba-libre.ico" \
    "$work/16.png" "$work/24.png" "$work/32.png" "$work/48.png" "$work/64.png" -r "$work/256.png"

# macOS : types d'images PNG du format icns (16 à 1024 px, écrans normaux et Retina).
python3 - "$work" "$out/cueba-libre.icns" <<'EOF'
import struct, sys
work, dest = sys.argv[1], sys.argv[2]
types = [("icp4", 16), ("icp5", 32), ("icp6", 64), ("ic07", 128), ("ic08", 256),
         ("ic09", 512), ("ic10", 1024), ("ic11", 32), ("ic12", 64), ("ic13", 256), ("ic14", 512)]
body = b""
for code, size in types:
    data = open(f"{work}/{size}.png", "rb").read()
    body += code.encode() + struct.pack(">I", len(data) + 8) + data
open(dest, "wb").write(b"icns" + struct.pack(">I", len(body) + 8) + body)
EOF

echo "Icônes écrites dans $out"
