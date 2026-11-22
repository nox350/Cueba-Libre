# Cueba - Libre — Dépendances

Mise à jour : 2026-11-22 (fin de phase 1 : aucune nouvelle dépendance ; seuls les modules Qt déjà listés sont utilisés). Les informations de licence et de version viennent des sites et dépôts officiels consultés à cette date.

## Retenues

| Nom | Version | Licence | Dépôt / site officiel | Obligations de redistribution | Brevets / codecs | Usage |
|---|---|---|---|---|---|---|
| Qt 6 (Core, Gui, Widgets, Test ; DBus et ICU tirés par Gui/Core) | **6.12.0 LTS** (≥ 6.12 exigé par CMake), via l'installateur officiel | Modules utilisés : `LGPL-3.0-only` (au choix avec GPL-2.0/3.0 ou commerciale), vérifié dans le SBOM `qtbase-6.12.0.spdx`. ICU 73 fournie avec Qt : licence Unicode (texte à joindre en phase 9) | https://www.qt.io , https://code.qt.io | Liens dynamiques ; fournir le source de Qt ou une offre écrite ; permettre la recompilation et la réinstallation (LGPLv3, pas de tivoïsation) ; texte de licence | — | Application, interface, tests (Qt Test) |
| CMake | 3.28.3 (système) | BSD-3-Clause | https://cmake.org | Outil de build, non redistribué | — | Build |
| Ninja | 1.11.1 (apt, installé) | Apache-2.0 | https://ninja-build.org | Outil de build, non redistribué | — | Build |
| GCC / libstdc++ | 13.3.0 (système) | GPLv3 avec exception GCC Runtime Library | https://gcc.gnu.org | L'exception permet de distribuer les binaires compilés sans contrainte GPL | — | Compilation |

## Prévues, pas encore intégrées

| Nom | Version vérifiée | Licence | Dépôt | Statut |
|---|---|---|---|---|
| miniaudio | 0.11.26 (2026-10-31) | Domaine public (Unlicense) **ou** MIT-0, au choix | https://github.com/mackron/miniaudio | **Retenue provisoirement** ; prototype multi-sorties et multicanal en phase 3 |
| RtAudio | 6.0.1 (apt : 5.2.0) | Type MIT, clause non contraignante | https://github.com/thestk/rtaudio | Alternative audio |
| RtMidi | 6.1.0 (apt : 5.0.0) | Type MIT, clause non contraignante | https://github.com/thestk/rtmidi | Prévu en phase 6 |
| FFmpeg | à compiler en LGPL (système : 6.1.1 **GPL**, jamais utilisée) | LGPL 2.1+ sans `--enable-gpl` ni `--enable-nonfree` | https://ffmpeg.org | **Décidé** : compilée par nos soins en LGPL, phase 3 ; version et options à valider à ce moment |
| libmpv | — | GPLv2+ par défaut, LGPLv2.1+ avec `-Dgpl=false` | https://github.com/mpv-player/mpv | **Repli** si le prototype vidéo maison échoue (ARCHITECTURE §2.2) |
| GStreamer | — | LGPL (cœur) | https://gstreamer.freedesktop.org | **Non recommandée** (voir ARCHITECTURE §2.2) |

## Paquets système de développement (Linux Mint 22)
Installés par l'utilisateur le 2026-11-21 :
```
sudo apt install ninja-build libgl-dev libegl-dev libasound2-dev libpipewire-0.3-dev libjack-jackd2-dev libpulse-dev
```
`libgl-dev` et `libegl-dev` sont nécessaires à `find_package(Qt6 Gui)` (OpenGL). Les en-têtes audio servent à la phase 3. FFmpeg `-dev` est **volontairement exclu** (paquets GPL).
