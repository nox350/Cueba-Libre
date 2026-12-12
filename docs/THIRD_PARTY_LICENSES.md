# Cueba - Libre — Licences tierces

Ce fichier recense les composants tiers **effectivement intégrés ou liés** au logiciel distribué. Au stade de la phase 0, aucun binaire n'est distribué.

## Qt 6.12 (bibliothèques liées dynamiquement)
- Licence retenue : **LGPL-3.0-only**. Modules liés : Core, Gui, Widgets, Network, DBus (et Test pour les tests seulement). Déclaration du SBOM `qtbase-6.12.0.spdx` : `LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only`.
- ICU 73 (libicuuc, libicui18n, libicudata), fournie avec l'installation Qt : licence Unicode, texte à joindre lors de la distribution.
- Obligations à respecter lors de toute distribution :
  1. Liens dynamiques avec Qt.
  2. Fournir le code source complet de la version de Qt utilisée, ou une offre écrite.
  3. Permettre à l'utilisateur de remplacer les bibliothèques Qt, de refaire l'édition de liens et d'exécuter le résultat (« installation information », LGPLv3).
  4. Inclure le texte de la LGPLv3 et la mention de copyright de Qt.
- Source : https://www.qt.io/licensing/open-source-lgpl-obligations

## FFmpeg 9.0.2 (bibliothèques liées dynamiquement)
- Licence : **LGPL 2.1 ou ultérieure** (`avcodec_license()` et les autres renvoient « LGPL version 2.1 or later », vérifié par `tst_ffmpeg_license`). Aucune option GPL, non libre ou LGPL 3 ; aucune bibliothèque externe.
- Textes : `third_party/licenses/ffmpeg/COPYING.LGPLv2.1` et `third_party/licenses/ffmpeg/LICENSE.md`, copiés de l'archive officielle 9.0.2.
- Obligations à respecter lors de toute distribution :
  1. Liens dynamiques (`--enable-shared --disable-static`).
  2. Fournir le code source de FFmpeg 9.0.2 et la façon de le compiler (`tools/build-ffmpeg.sh`), ou une offre écrite.
  3. Permettre à l'utilisateur de remplacer les bibliothèques FFmpeg.
  4. Inclure le texte de la LGPL 2.1.
- Brevets : FFmpeg ne garantit pas l'absence de brevets (AAC, MP3…). Avis juridique avant toute diffusion publique.

## miniaudio 0.11.26 (en-tête intégré au dépôt)
- Licence au choix : domaine public (Unlicense) ou MIT No Attribution. Texte : `third_party/miniaudio/LICENSE`.
- Aucune obligation de redistribution. Utilisée **seulement** par l'outil de mesure `tools/audio-probe`, qui n'est pas distribué ; jamais liée à l'application.

## RtAudio 6.0.1 (sources intégrées au dépôt)
- Licence de type MIT (texte : `third_party/rtaudio/LICENSE`) ; la demande de renvoyer les modifications à l'auteur n'est pas contraignante.
- Utilisée seulement par l'outil de mesure `audio-probe-rtaudio`, qui n'est pas distribué.

## libpipewire 1.0.5 (bibliothèque du système, liée dynamiquement)
- Licence **MIT** (bibliothèque cliente de PipeWire). Backend audio de l'application sous Linux depuis la phase 3 (`cueba_audio`), et outil de mesure `audio-probe-pipewire`.
- Obligations : conserver la mention de copyright et le texte de la licence MIT lors de la distribution. Liée dynamiquement, fournie par le système (pas redistribuée avec un paquet qui la dépend).

## Non encore intégrés
RtMidi (phase 6) : voir `DEPENDENCIES.md`.
