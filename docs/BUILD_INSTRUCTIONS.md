# Cueba - Libre — Compilation

Plateforme de développement : Linux Mint 22 (x86_64). Windows et macOS : **non compilés, non testés**.

## Prérequis
1. Paquets système (à exécuter vous-même, `sudo` requis) :
   ```
   sudo apt install ninja-build libgl-dev libegl-dev libasound2-dev libpipewire-0.3-dev libjack-jackd2-dev libpulse-dev
   ```
2. **Qt 6.12 LTS** via l'installateur officiel (https://www.qt.io/download-qt-installer-oss), composant « Desktop gcc 64-bit ». Chemin habituel : `~/Qt/6.12.<x>/gcc_64`.
3. GCC ≥ 13 (C++20) et CMake ≥ 3.22. Configuration vérifiée avec CMake 3.28.3 et Qt 6.12.0.

Vérifié le 2026-11-22 (fin de phase 2) sur Linux Mint 22 : configuration, compilation complète sans avertissement (`-Wall -Wextra -Wpedantic`) en Debug, en Release et sous ASan/UBSan, `ctest` à 100 % (16 exécutables) dans les trois configurations.

## FFmpeg LGPL (obligatoire depuis la phase 3)
La FFmpeg du système est GPL : elle n'est jamais utilisée. Compilez la nôtre une fois (environ 5 minutes, réseau nécessaire pour télécharger l'archive officielle) :
```
sudo apt install nasm          # optimisations x86 de FFmpeg (fait le 2026-11-22)
tools/build-ffmpeg.sh          # FFmpeg 9.0.2 : signature et SHA-256 vérifiés, configuration LGPL contrôlée
```
Le script affiche le préfixe d'installation (par défaut `~/.local/share/cueba-libre-deps/ffmpeg-9.0.2`, réglable par `CUEBA_DEPS`). Passez-le à CMake avec `-DCUEBA_FFMPEG_ROOT=…` : sans lui, la configuration s'arrête avec un message.

## Configurer, compiler, tester
```
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH="$HOME/Qt/6.12.<x>/gcc_64" \
      -DCUEBA_FFMPEG_ROOT="$HOME/.local/share/cueba-libre-deps/ffmpeg-9.0.2"
cmake --build build
ctest --test-dir build --output-on-failure
```
Lancer l'application : `./build/src/app/cueba-libre`

Remplacez `<x>` par le numéro de correctif installé. Aucun chemin n'est codé en dur dans le projet.

## Paquets (étape de portabilité, point 4)
Les paquets se fabriquent à partir d'un dossier de compilation configuré avec `-DCUEBA_DISTRIBUTION=ON` (l'application refuse alors de démarrer si FFmpeg n'est pas LGPL) :
```
cmake -S . -B build-package -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_PREFIX_PATH="$HOME/Qt/6.12.<x>/gcc_64" \
      -DCUEBA_FFMPEG_ROOT="$HOME/.local/share/cueba-libre-deps/ffmpeg-9.0.2" -DCUEBA_DISTRIBUTION=ON -DCUEBA_BUILD_TOOLS=OFF
cmake --build build-package

# Linux : AppImage (télécharge appimagetool 1.9.1 et le runtime 20251108, vérifiés par SHA-256)
tools/make-appimage.sh build-package paquets

# Linux (.deb), Windows (installateur NSIS) et macOS (image disque .dmg)
cd build-package && cpack -B ../paquets
```
Résultat : `cueba-libre_<version>_amd64.deb` (installé dans `/opt/cueba-libre`, liens vers le menu et `/usr/bin` créés à l'installation), `Cueba-Libre-<version>-Linux-x86_64.AppImage`, `Cueba-Libre-<version>-Windows-x64.exe`, `Cueba-Libre-<version>-macOS-arm64.dmg`. Sur GitHub, le workflow fabrique tous les paquets et démarre chacun une fois tel quel (le .deb est installé puis désinstallé).

Contenu : l'application, FFmpeg LGPL en bibliothèques partagées (remplaçables), Qt et ses modules, et sous Windows les bibliothèques d'exécution de Visual C++, avec les licences de tout ce qui est embarqué (`LISEZMOI.txt` en tête).

Licences et sources (point 5) :
```
# Contrôle d'un paquet installé ou extrait : licences présentes, aucun module Qt non revu
tools/check-package-licenses.py /opt/cueba-libre linux        # ou appimage, windows, macos

# macOS : aucun binaire du paquet n'exige plus que le minimum annoncé (14.4)
tools/check-macos-minimum.py "Cueba - Libre.app"

# Archives source à joindre à chaque version (environ 70 Mo, SHA-256 vérifiés)
tools/make-source-archives.sh sources

# Avis des composants tiers de Qt, à refaire quand Qt change de version (réseau : textes SPDX)
tools/make-qt-notices.py ~/Qt/6.12.<x>/gcc_64/sbom third_party/licenses/qt/Qt-composants-tiers.txt
``` Les icônes viennent de `resources/icons/`, produites par `tools/make-icons.sh` depuis l'icône de l'auteur (à relancer seulement si l'icône change ; Inkscape et `icoutils` nécessaires).

## Release et sanitizers
```
# Release (mesures de performance)
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$HOME/Qt/6.12.<x>/gcc_64" \
      -DCUEBA_FFMPEG_ROOT="$HOME/.local/share/cueba-libre-deps/ffmpeg-9.0.2"
cmake --build build-release
ctest --test-dir build-release --output-on-failure

# AddressSanitizer + UndefinedBehaviorSanitizer
cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug \
      -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
      -DCMAKE_PREFIX_PATH="$HOME/Qt/6.12.<x>/gcc_64" -DCUEBA_FFMPEG_ROOT="$HOME/.local/share/cueba-libre-deps/ffmpeg-9.0.2"
cmake --build build-asan
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
      ctest --test-dir build-asan --output-on-failure
```
Les mesures affichées par les tests (`ctest -V`) ne sont significatives qu'en Release.

ThreadSanitizer, pour les files sans verrou de l'audio (phase 3) :
```
cmake -S . -B build-tsan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="-fsanitize=thread -fno-omit-frame-pointer" \
      -DCMAKE_PREFIX_PATH="$HOME/Qt/6.12.<x>/gcc_64" -DCUEBA_FFMPEG_ROOT="$HOME/.local/share/cueba-libre-deps/ffmpeg-9.0.2"
cmake --build build-tsan --target tst_mixer
setarch -R ./build-tsan/tests/audio/tst_mixer
```
`setarch -R` désactive la randomisation d'adresses pour ce seul processus. Sans lui, TSan s'arrête (« unexpected memory mapping ») sur les noyaux Ubuntu 24.04, dont la randomisation est trop large pour lui. Aucun `sudo` n'est nécessaire.

Version distribuée : ajoutez `-DCUEBA_DISTRIBUTION=ON`. L'application refuse alors de démarrer si la FFmpeg chargée n'est pas en LGPL 2.1+ ; en développement, elle l'écrit seulement dans le journal.
