# Cueba - Libre — Licences tierces

Ce fichier recense les composants tiers **effectivement intégrés ou liés** au logiciel distribué. Depuis la préversion `essai-0.3.0-1` (2026-12-11), des paquets sont distribués : .deb, AppImage, installateur Windows, images disque macOS.

## Ce que chaque paquet contient (point 5, 2026-12-12)
- Dossier des licences : `licences/` (Windows), `Cueba - Libre.app/Contents/Resources/licences` (macOS), `share/doc/cueba-libre` (Linux ; `/opt/cueba-libre/share/doc/cueba-libre` pour le .deb). Contenu : `LICENSE.txt` (GPL-3.0, Cueba - Libre), `LISEZMOI.txt` (composants, sources, remplacement des bibliothèques), `LGPL-3.0.txt` et `Qt-composants-tiers.txt` (Qt), `FFmpeg-LGPL-2.1.txt` et `FFmpeg-LICENSE.md`, `ICU-LICENSE.txt` (Linux), `miniaudio-LICENSE.txt` (Windows, macOS), `appimage-runtime/` (AppImage).
- Contrôle automatique sur les trois systèmes (`tools/check-package-licenses.py`, à chaque passage de la CI) : fichiers présents, et aucune bibliothèque Qt hors de la liste revue.
- **Sources** (décision de l'auteur, 2026-12-12) : jointes à chaque version sur la même page GitHub, par `tools/make-source-archives.sh` (job « Sources » de la CI) : Cueba - Libre (`git archive`), FFmpeg 9.0.2, qtbase/qtsvg/qtwayland 6.12.0, libfuse 3.15.0 et le source du runtime de l'AppImage, chacune vérifiée par son SHA-256 publié (environ 70 Mo). Le dépôt peut rester privé.

## Qt 6.12 (bibliothèques liées dynamiquement)
- Licence retenue : **LGPL-3.0-only**. Modules liés : Core, Gui, Widgets, Network, DBus (et Test pour les tests seulement). Bibliothèques embarquées par le déploiement sous Linux (vérifiées une à une dans le SBOM le 2026-12-12, toutes « LGPL-3.0-only » au choix, aucune GPL seule) : Core, Gui, Widgets, Network, DBus, OpenGL, Svg, WaylandClient, WlShellIntegration, XcbQpa, EglFS*, et leurs greffons. Les greffons du compositeur Wayland (GPL-3.0 seule) ne sont pas embarqués.
- Composants tiers inclus dans Qt (libpng, libjpeg-turbo, HarfBuzz, PCRE2, données Unicode, protocoles Wayland…) : 60 composants, 21 licences, liste et textes dans `third_party/licenses/qt/Qt-composants-tiers.txt`, produite par `tools/make-qt-notices.py` à partir du SBOM de Qt 6.12.0 (textes SPDX v3.29.0). Déclaration du SBOM `qtbase-6.12.0.spdx` : `LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only`.
- ICU 73.2 (libicuuc, libicui18n, libicudata), fournie avec l'installation Qt, embarquée sous Linux seulement : licence Unicode et composants cités, texte `third_party/licenses/icu/LICENSE` (étiquette `release-73-2` du dépôt officiel), joint aux paquets Linux.
- Obligations à respecter lors de toute distribution :
  1. Liens dynamiques avec Qt.
  2. Fournir le code source complet de la version de Qt utilisée : archives officielles de qtbase, qtsvg et qtwayland 6.12.0 jointes à chaque version (point 5).
  3. Permettre à l'utilisateur de remplacer les bibliothèques Qt, de refaire l'édition de liens et d'exécuter le résultat (« installation information », LGPLv3).
  4. Inclure le texte de la LGPLv3 et la mention de copyright de Qt.
- Source : https://www.qt.io/licensing/open-source-lgpl-obligations

## FFmpeg 9.0.2 (bibliothèques liées dynamiquement)
- Licence : **LGPL 2.1 ou ultérieure** (`avcodec_license()` et les autres renvoient « LGPL version 2.1 or later », vérifié par `tst_ffmpeg_license`). Aucune option GPL, non libre ou LGPL 3 ; aucune bibliothèque externe.
- Textes : `third_party/licenses/ffmpeg/COPYING.LGPLv2.1` et `third_party/licenses/ffmpeg/LICENSE.md`, copiés de l'archive officielle 9.0.2.
- Obligations à respecter lors de toute distribution :
  1. Liens dynamiques (`--enable-shared --disable-static`).
  2. Fournir le code source de FFmpeg 9.0.2 et la façon de le compiler (`tools/build-ffmpeg.sh`) : archive officielle jointe à chaque version, script dans les sources de Cueba - Libre.
  3. Permettre à l'utilisateur de remplacer les bibliothèques FFmpeg.
  4. Inclure le texte de la LGPL 2.1.
- Brevets : FFmpeg ne garantit pas l'absence de brevets (AAC, MP3…). Avis juridique avant toute diffusion publique.

## miniaudio 0.11.26 (en-tête intégré au dépôt)
- Licence au choix : domaine public (Unlicense) ou MIT No Attribution. Texte : `third_party/miniaudio/LICENSE`.
- Liée à l'application sous Windows et macOS depuis le point 2 de la portabilité (`cueba_audio_miniaudio`), et à l'outil de mesure `tools/audio-probe`. Aucune obligation ; texte joint quand même aux paquets Windows et macOS.

## Bibliothèques d'exécution Visual C++ (Windows)
- Fichiers redistribuables de Microsoft (`msvcp140.dll`, `vcruntime140*.dll`…), copiés à côté du `.exe` par `InstallRequiredSystemLibraries`, comme le permettent les conditions de Visual Studio pour les fichiers redistribuables. Aucun texte à joindre ; cité dans `LISEZMOI.txt`.

## Runtime de l'AppImage (AppImage seulement)
- `type2-runtime` 20251108 (MIT), qui contient, liés statiquement : **libfuse 3.15.0 (LGPL-2.1)**, musl (MIT), squashfuse 0.5.2 (BSD-2-Clause), zstd (BSD-3-Clause ; chaîne « 1.5.6 » dans le binaire), zlib (Zlib), mimalloc (MIT), versions d'Alpine 3.21 pour les quatre derniers. Textes : `third_party/licenses/appimage-runtime/`, copiés dans l'AppImage par `tools/make-appimage.sh`.
- LGPL-2.1 et liaison statique : le source de libfuse 3.15.0 et celui du runtime (avec ses scripts de compilation) sont joints à chaque version, ce qui permet de refaire le runtime avec une libfuse modifiée.

## Police Adwaita Sans (logo seulement)
- Licence **SIL OFL 1.1**, vérifiée le 2026-12-12 dans le dépôt officiel (`gitlab.gnome.org/GNOME/adwaita-fonts`, fichier `LICENSE`). La police n'est pas distribuée : seules des images de l'icône (PNG, .ico, .icns) le sont, et l'OFL ne s'applique pas aux images produites avec la police.

## RtAudio 6.0.1 (sources intégrées au dépôt)
- Licence de type MIT (texte : `third_party/rtaudio/LICENSE`) ; la demande de renvoyer les modifications à l'auteur n'est pas contraignante.
- Utilisée seulement par l'outil de mesure `audio-probe-rtaudio`, qui n'est pas distribué.

## libpipewire 1.0.5 (bibliothèque du système, liée dynamiquement)
- Licence **MIT** (bibliothèque cliente de PipeWire). Backend audio de l'application sous Linux depuis la phase 3 (`cueba_audio`), et outil de mesure `audio-probe-pipewire`.
- Obligations : conserver la mention de copyright et le texte de la licence MIT lors de la distribution. Liée dynamiquement, fournie par le système (pas redistribuée avec un paquet qui la dépend).

## Non encore intégrés
RtMidi (phase 6) : voir `DEPENDENCIES.md`.
