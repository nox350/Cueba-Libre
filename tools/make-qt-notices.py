#!/usr/bin/env python3
"""Avis des composants tiers inclus dans Qt, joints aux paquets de Cueba - Libre (point 5).

    tools/make-qt-notices.py <dossier sbom de Qt> <fichier de sortie>

Source : le SBOM SPDX livré avec Qt (~/Qt/6.12.0/gcc_64/sbom), modules embarqués seulement
(qtbase, qtsvg, qtwayland). Pour chaque composant tiers : nom, version, copyright, licence ;
puis le texte complet de chaque licence citée (liste SPDX officielle, version épinglée, ou texte
« LicenseRef » fourni par le SBOM). Les composants qui ne sont jamais distribués (outils de
compilation, Qt Test, pilote SQLite, compositeur Wayland) sont écartés.

À relancer quand la version de Qt change ; le résultat est versionné dans third_party/licenses/qt/.
"""
import json
import re
import sys
import urllib.request

SPDX_LIST = "v3.29.0"  # https://github.com/spdx/license-list-data (données CC0)
MODULES = ("qtbase", "qtsvg", "qtwayland")
# Préfixes des composants jamais distribués avec l'application.
EXCLUDED = ("Bootstrap_", "Test_", "TestInternalsPrivate_", "QSQLiteDriverPlugin_", "WaylandCompositor_",
            "Platform_Attribution_extra-cmake-modules", "QWaylandDmabuf", "QWaylandEglStream")


def attributions(sbom_dir, module):
    with open(f"{sbom_dir}/{module}-6.12.0.spdx.json", encoding="utf-8") as f:
        doc = json.load(f)
    extracted = {e["licenseId"]: e for e in doc.get("hasExtractedLicensingInfos", [])}
    out = []
    for p in doc["packages"]:
        comment = p.get("comment", "")
        if "qt_attribution.json" not in comment or p["name"].startswith(EXCLUDED):
            continue
        name = re.search(r"Name: (.*)", comment).group(1).strip()
        out.append({
            "name": name,
            "version": p.get("versionInfo", "") or "inconnue",
            "copyright": (p.get("copyrightText") or "").strip(),
            "license": p.get("licenseConcluded") or p.get("licenseDeclared"),
            "module": module,
        })
    return out, extracted


def spdx_text(license_id):
    url = f"https://raw.githubusercontent.com/spdx/license-list-data/{SPDX_LIST}/text/{license_id}.txt"
    with urllib.request.urlopen(url, timeout=60) as r:
        return r.read().decode("utf-8").strip()


def main():
    sbom_dir, dest = sys.argv[1], sys.argv[2]
    items, extracted = [], {}
    for m in MODULES:
        a, e = attributions(sbom_dir, m)
        items += a
        extracted.update(e)
    # Un composant cité par plusieurs cibles de Qt (libpng, libjpeg…) n'apparaît qu'une fois.
    unique = {}
    for it in items:
        unique.setdefault((it["name"], it["version"]), it)
    items = sorted(unique.values(), key=lambda it: it["name"].lower())

    ids = set()
    for it in items:
        ids.update(t for t in re.split(r"[\s()]+", it["license"]) if t and t not in ("AND", "OR", "WITH"))

    lines = [
        "Cueba - Libre — composants tiers inclus dans Qt 6.12.0",
        "=" * 56,
        "",
        "Qt (qtbase, qtsvg, qtwayland) est utilisée sous la licence LGPL-3.0-only (texte : LGPL-3.0.txt).",
        "Les bibliothèques de Qt incluent les composants tiers ci-dessous, chacun sous sa propre",
        "licence. Liste établie à partir du SBOM SPDX livré avec Qt 6.12.0 (fichiers *-6.12.0.spdx.json).",
        "Quand une licence offre un choix (« OR »), Cueba - Libre retient la première qui n'est pas la GPL.",
        "",
    ]
    for it in items:
        lines += [f"--- {it['name']} (version {it['version']}) — {it['license']}"]
        if it["copyright"] and it["copyright"] != "NOASSERTION":
            lines += [it["copyright"]]
        lines += [""]
    lines += ["", "Textes des licences", "=" * 19, ""]
    for license_id in sorted(ids):
        if license_id.startswith("LicenseRef-"):
            if license_id not in extracted:
                continue  # LicenseRef-Qt-Commercial et autres choix non retenus
            text = extracted[license_id]["extractedText"].strip()
        elif license_id.startswith("GPL-"):
            continue  # choix non retenu (voir l'en-tête)
        else:
            text = spdx_text(license_id)
        lines += [f"===== {license_id} =====", "", text, "", ""]
    with open(dest, "w", encoding="utf-8") as f:
        f.write("\n".join(lines).rstrip() + "\n")
    print(f"{len(items)} composants, {len(ids)} identifiants de licence : {dest}")


if __name__ == "__main__":
    main()
