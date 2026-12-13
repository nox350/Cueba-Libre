# Cueba - Libre

Logiciel de régie audiovisuelle et de contrôle de spectacle. Audio, vidéo et éclairage sont pilotés par un seul moteur de cues, avec un Mode Édition et un Mode Spectacle verrouillé.

## État d'avancement (2026-12-13)

| Phase | Contenu | État |
|---|---|---|
| 0 | Architecture et validation technique | Terminée |
| 1 | Projets, modèle et moteur de cues (sans média) | Terminée |
| 2 | Modes Édition / Spectacle, liste des cues, inspecteur, glisser-déposer, raccourcis, préférences | Terminée |
| 3 | Moteur audio et routage multi-périphériques | Terminée (2026-12-11) |
| Portabilité | Windows et macOS, versions installables 0.N à chaque fin de phase | Terminée : **version 0.3** (2026-12-13) |
| 4 à 9 | Vidéo, éclairage, MIDI/OSC, timeline, répétition, production | Non commencées |

Types de cues : Mémo, Attente, Groupe, Démarrer, Arrêter et **Audio** (WAV, AIFF, FLAC, MP3, AAC, Vorbis, Opus ; sorties logiques, patch par machine, plusieurs cartes son, saut dans une cue en cours). **Pas encore de vidéo ni d'éclairage.** Le détail, ce qui est incomplet et les problèmes connus sont dans [`docs/FEATURES.md`](docs/FEATURES.md) et [`docs/KNOWN_ISSUES.md`](docs/KNOWN_ISSUES.md).

Plateformes :
- **Linux** (PipeWire) : testé sur Linux Mint 22 (X11), matériel réel (carte USB, sortie numérique, HDMI).
- **Windows 10 et 11** (miniaudio, WASAPI) : essayé sur un vrai PC (carte Realtek intégrée, casque et haut-parleurs), procédures E1 à E10 réussies. Problème connu : départs de cues parfois en retard de 5 à 30 ms (K36).
- **macOS 14.4 ou plus récent** (Mac Apple et Mac Intel, miniaudio, CoreAudio) : compilé et testé automatiquement sur GitHub, **jamais essayé sur un vrai Mac**.

## Télécharger

Paquets de la dernière version (Windows, `.deb` et AppImage pour Linux, `.dmg` pour Mac) et archives source : [GitHub Releases](https://github.com/nox350/Cueba-Libre/releases). Paquets non signés : la note de chaque version explique comment les ouvrir et ce qui a été essayé où. **Pas encore prêt pour un vrai spectacle.**

## Prérequis (Linux)

- GCC ≥ 13 (C++20), CMake ≥ 3.22, Ninja, nasm, PipeWire (`libpipewire-0.3-dev`).
- Qt 6.12 LTS (installateur officiel, composant « Desktop gcc 64-bit »).
- FFmpeg compilée en LGPL par `tools/build-ffmpeg.sh` (jamais celle du système, qui est GPL).
- Détails : [`docs/BUILD_INSTRUCTIONS.md`](docs/BUILD_INSTRUCTIONS.md).

## Compiler et tester (Linux)

```
tools/build-ffmpeg.sh    # une fois : FFmpeg 9.0.2 LGPL, signature vérifiée
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH="$HOME/Qt/6.12.<x>/gcc_64" \
      -DCUEBA_FFMPEG_ROOT="$HOME/.local/share/cueba-libre-deps/ffmpeg-9.0.2"
cmake --build build
ctest --test-dir build --output-on-failure
./build/src/app/cueba-libre
```

Remplacez `<x>` par le numéro de correctif de Qt installé. Pour les compilations Release et sous sanitizers, voir [`docs/BUILD_INSTRUCTIONS.md`](docs/BUILD_INSTRUCTIONS.md). Linux, Windows et macOS sont aussi compilés par GitHub Actions (`.github/workflows/build.yml`), à la demande et à chaque version.

## Documentation

Tout est dans [`docs/`](docs/) :
- [`ARCHITECTURE.md`](docs/ARCHITECTURE.md) : modules, moteur de cues, format de projet.
- [`ROADMAP.md`](docs/ROADMAP.md) : phases et critères d'acceptation.
- [`FEATURES.md`](docs/FEATURES.md) : état de chaque fonctionnalité.
- [`TESTING.md`](docs/TESTING.md) : tests automatiques, mesures, procédures manuelles.
- [`KNOWN_ISSUES.md`](docs/KNOWN_ISSUES.md) : problèmes connus.
- [`DEPENDENCIES.md`](docs/DEPENDENCIES.md) et [`THIRD_PARTY_LICENSES.md`](docs/THIRD_PARTY_LICENSES.md) : dépendances et licences.
- [`CHANGELOG.md`](CHANGELOG.md) : historique des changements.

## Licence

Cueba - Libre est un logiciel libre, sous **licence publique générale GNU, version 3 ou ultérieure** (GPL-3.0-or-later, texte dans [`LICENSE`](LICENSE)). Chacun peut l'utiliser, y compris pour des spectacles payants, l'étudier, le modifier et le redistribuer. Toute version redistribuée, modifiée ou non, doit rester sous la même licence et être accompagnée de son code source.

Les composants embarqués gardent leur propre licence (Qt et FFmpeg : LGPL ; miniaudio : domaine public ou MIT-0) : voir [`docs/DEPENDENCIES.md`](docs/DEPENDENCIES.md) et [`docs/THIRD_PARTY_LICENSES.md`](docs/THIRD_PARTY_LICENSES.md).
