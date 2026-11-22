# Cueba - Libre — Compilation

Plateforme de développement : Linux Mint 22 (x86_64). Windows et macOS : **non compilés, non testés**.

## Prérequis
1. Paquets système (à exécuter vous-même, `sudo` requis) :
   ```
   sudo apt install ninja-build libgl-dev libegl-dev libasound2-dev libpipewire-0.3-dev libjack-jackd2-dev libpulse-dev
   ```
2. **Qt 6.12 LTS** via l'installateur officiel (https://www.qt.io/download-qt-installer-oss), composant « Desktop gcc 64-bit ». Chemin habituel : `~/Qt/6.12.<x>/gcc_64`.
3. GCC ≥ 13 (C++20) et CMake ≥ 3.22. Configuration vérifiée avec CMake 3.28.3 et Qt 6.12.0.

Vérifié le 2026-11-22 sur Linux Mint 22 : configuration, compilation sans avertissement (`-Wall -Wextra -Wpedantic`) en Debug et en Release, `ctest` à 100 % (11 exécutables).

## Configurer, compiler, tester
```
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH="$HOME/Qt/6.12.<x>/gcc_64"
cmake --build build
ctest --test-dir build --output-on-failure
```
Lancer l'application : `./build/src/app/cueba-libre`

Remplacez `<x>` par le numéro de correctif installé. Aucun chemin n'est codé en dur dans le projet.
