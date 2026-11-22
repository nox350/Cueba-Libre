# Cueba - Libre

Logiciel de régie audiovisuelle et de contrôle de spectacle. Audio, vidéo et éclairage sont pilotés par un seul moteur de cues, avec un Mode Édition et un Mode Spectacle verrouillé.

## État d'avancement (2026-11-22)

| Phase | Contenu | État |
|---|---|---|
| 0 | Architecture et validation technique | Terminée |
| 1 | Projets, modèle et moteur de cues (sans média) | Terminée |
| 2 | Modes Édition / Spectacle, liste des cues, inspecteur, glisser-déposer, raccourcis, préférences | Terminée, en attente de validation |
| 3 à 9 | Audio, vidéo, éclairage, MIDI/OSC, timeline, répétition, production | Non commencées |

**Aucune lecture audio ni vidéo n'existe encore.** Les seuls types de cues sont Mémo, Attente, Groupe, Démarrer et Arrêter. Le détail, ce qui est incomplet et les problèmes connus sont dans [`docs/FEATURES.md`](docs/FEATURES.md) et [`docs/KNOWN_ISSUES.md`](docs/KNOWN_ISSUES.md).

Plateforme testée : **Linux Mint 22 (X11)** uniquement. Windows et macOS ne sont ni compilés ni testés.

## Prérequis

- GCC ≥ 13 (C++20), CMake ≥ 3.22, Ninja.
- Qt 6.12 LTS (installateur officiel, composant « Desktop gcc 64-bit »).
- Paquets système : voir [`docs/BUILD_INSTRUCTIONS.md`](docs/BUILD_INSTRUCTIONS.md).

## Compiler et tester

```
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH="$HOME/Qt/6.12.<x>/gcc_64"
cmake --build build
ctest --test-dir build --output-on-failure
./build/src/app/cueba-libre
```

Remplacez `<x>` par le numéro de correctif de Qt installé. Pour les compilations Release et sous sanitizers, voir [`docs/BUILD_INSTRUCTIONS.md`](docs/BUILD_INSTRUCTIONS.md).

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

La licence du projet n'est pas encore choisie. Les dépendances et leurs licences sont listées dans [`docs/DEPENDENCIES.md`](docs/DEPENDENCIES.md).
