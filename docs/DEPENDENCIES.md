# Cueba - Libre — Dépendances

Mise à jour : 2026-11-22 (phase 3, étapes 0 et 1 : FFmpeg 9.0.2 LGPL et miniaudio 0.11.26 intégrées). Les informations de licence et de version viennent des sites et dépôts officiels consultés à cette date.

## Retenues

| Nom | Version | Licence | Dépôt / site officiel | Obligations de redistribution | Brevets / codecs | Usage |
|---|---|---|---|---|---|---|
| Qt 6 (Core, Gui, Widgets, Network, Test ; DBus et ICU tirés par Gui/Core) | **6.12.0 LTS** (≥ 6.12 exigé par CMake), via l'installateur officiel | Modules utilisés : `LGPL-3.0-only` (au choix avec GPL-2.0/3.0 ou commerciale), vérifié dans le SBOM `qtbase-6.12.0.spdx`. ICU 73 fournie avec Qt : licence Unicode (texte à joindre en phase 9) | https://www.qt.io , https://code.qt.io | Liens dynamiques ; fournir le source de Qt ou une offre écrite ; permettre la recompilation et la réinstallation (LGPLv3, pas de tivoïsation) ; texte de licence | — | Application, interface, tests (Qt Test) |
| FFmpeg (libavformat, libavcodec, libavutil, libswresample ; libswscale et libavfilter compilées, non liées) | **9.0.2** (2026-09-18), compilée par `tools/build-ffmpeg.sh` dans `~/.local/share/cueba-libre-deps/ffmpeg-9.0.2`, hors du dépôt. Archive de https://ffmpeg.org/releases, signature GPG vérifiée (clé « FFmpeg release signing key », empreinte `FCF9 86EA 15E6 E293 A564 4F10 B432 2F04 D676 58D8`), SHA-256 `8c3850283eb25fa026482078a04051e0be17347b09ef81a0849bec15a96e002e`. Version choisie par l'utilisateur le 2026-11-22 (la 9.1, sortie le 2026-11-20, était trop récente) | **LGPL 2.1 ou ultérieure**. Configuration : `--enable-shared --disable-static --enable-pic --disable-autodetect --disable-programs --disable-doc --disable-avdevice --disable-network`, jamais `--enable-gpl`, `--enable-nonfree`, `--enable-version3` ni `--enable-lib*`. Vérifié par le script (`config.h`, `ldd`), par `tst_ffmpeg_license` et au démarrage de l'application | https://ffmpeg.org | Liens dynamiques ; fournir le code source de FFmpeg 9.0.2 et le script de compilation, ou une offre écrite ; texte LGPL 2.1 (`third_party/licenses/ffmpeg/`) ; permettre le remplacement des bibliothèques | **Brevets possibles** selon le pays : AAC, MP3 et d'autres codecs. Avis juridique nécessaire avant toute diffusion publique (R7). Décodeurs natifs utilisés, aucune bibliothèque de codec externe | Décodage audio (phase 3), vidéo (phase 4) |
| miniaudio | **0.11.26** (2026-10-31), en-tête unique intégré au dépôt (`third_party/miniaudio/`, SHA-256 `6b376c7f…c3e0e`, non modifié) | Au choix : domaine public (Unlicense) ou MIT No Attribution | https://github.com/mackron/miniaudio | Aucune obligation ; le fichier `LICENSE` est conservé | — | **Liée à l'application sous Windows (WASAPI) et macOS (CoreAudio)** depuis le 2026-12-11 (étape de portabilité, point 2), backend `MiniaudioBackend` ; backends du système seulement, sans « null » ni décodeurs. Une variante de test avec le backend « null » sert à `tst_miniaudio` et n'est jamais liée à l'application. Linux : non liée (PipeWire natif ; échec P5 de son backend PulseAudio) ; toujours utilisée par `tools/audio-probe` |
| RtAudio | **6.0.1** (2023-08-01), sources intégrées au dépôt (`third_party/rtaudio/`, non modifiées) | Type MIT ; demande non contraignante de renvoyer les modifications | https://github.com/thestk/rtaudio | Conserver la mention de copyright et la licence | — | **Outil de mesure `audio-probe-rtaudio` seulement, jamais lié à l'application** (décision du 2026-11-22) ; candidate pour Windows et macOS, choix en phase 9 ; liée à alsa, libpulse-simple, libpulse, jack du système |
| libpipewire | **1.0.5** (paquet système `libpipewire-0.3-dev`, Mint 22) | MIT (bibliothèque cliente) | https://gitlab.freedesktop.org/pipewire/pipewire | Liens dynamiques ; mention de licence | — | **Backend audio de l'application sous Linux** (`IAudioBackend`, décision du 2026-11-22), et prototype `audio-probe-pipewire` |
| Qt 6 Network | 6.12.0 (même installation que Qt) | LGPL-3.0-only (au choix avec GPL ou commerciale ; vérifié dans le SBOM `qtbase-6.12.0.spdx`, paquet « Network ») | https://www.qt.io | Comme Qt | — | Copie unique de l'application (`SingleInstance` : `QLocalServer`, socket local ou tube nommé, aucune connexion réseau), depuis le 2026-12-12 |
| Qt 6 DBus | 6.12.0 (même installation que Qt) | LGPL-3.0-only (comme les autres modules) | https://www.qt.io | Comme Qt | — | Demande de priorité temps réel à rtkit (`PipeWireBackend`, phase 3) ; blocage de la mise en veille auprès de systemd-logind en Mode Spectacle (`cueba_platform`, étape 6a) |
| CMake | 3.28.3 (système) | BSD-3-Clause | https://cmake.org | Outil de build, non redistribué | — | Build |
| Ninja | 1.11.1 (apt, installé) | Apache-2.0 | https://ninja-build.org | Outil de build, non redistribué | — | Build |
| GCC / libstdc++ | 13.3.0 (système) | GPLv3 avec exception GCC Runtime Library | https://gcc.gnu.org | L'exception permet de distribuer les binaires compilés sans contrainte GPL | — | Compilation |

## Compilation automatique (GitHub Actions, étape de portabilité, 2026-12-11)
Ces outils ne sont **jamais distribués** avec Cueba - Libre : ils servent seulement à compiler et tester sur les serveurs de GitHub (`.github/workflows/build.yml`). Versions figées par étiquette majeure.

| Nom | Version | Licence | Dépôt officiel | Rôle |
|---|---|---|---|---|
| actions/checkout, actions/cache, actions/upload-artifact | v4 | MIT | https://github.com/actions | Récupérer le code, garder FFmpeg et Qt en cache, conserver les journaux |
| jurplel/install-qt-action (aqtinstall) | v4 | MIT | https://github.com/jurplel/install-qt-action | Télécharge Qt 6.12.0 depuis les serveurs officiels de Qt (mêmes binaires que l'installateur) |
| ilammy/msvc-dev-cmd | v1 | MIT | https://github.com/ilammy/msvc-dev-cmd | Charge l'environnement du compilateur MSVC (Windows) |
| msys2/setup-msys2 | v2 | MIT | https://github.com/msys2/setup-msys2 | Shell MSYS2 pour lancer le `configure` de FFmpeg sous Windows (FFmpeg est compilée par MSVC) |
| pkgconfiglite (Chocolatey) | dernière | GPL-2.0+ (outil seulement, jamais lié ni distribué) | https://sourceforge.net/projects/pkgconfiglite/ | `pkg-config` pour CMake sous Windows |
| Homebrew : ninja, nasm, pkgconf, gnupg | dernières | Apache-2.0, BSD-2-Clause, ISC, GPL-3.0+ (outils seulement) | https://brew.sh | Outils de build sous macOS |
| MSVC (Visual Studio 2022) | celle de l'image `windows-2022` | Licence Microsoft (outil) | https://visualstudio.microsoft.com | Compilateur Windows. Ses bibliothèques d'exécution (`vcruntime140*.dll`, `msvcp140*.dll`, `concrt140.dll`…) **sont distribuées** dans l'installateur, à côté du `.exe` (CMake `InstallRequiredSystemLibraries`), comme l'autorise la liste des fichiers redistribuables de Visual Studio |
| Apple Clang (Xcode) | celle de l'image `macos-latest` | Licence Apple (outil) | https://developer.apple.com/xcode/ | Compilateur macOS |
| NSIS | celle de l'image `windows-2022` | zlib/libpng (outil) ; le petit programme d'installation intégré à l'installateur est sous la même licence | https://nsis.sourceforge.io | Fabrique l'installateur Windows (générateur NSIS de CPack). Point 4, 2026-12-11 |
| appimagetool | **1.9.1**, épinglé par SHA-256 (`tools/make-appimage.sh`) | MIT | https://github.com/AppImage/appimagetool | Fabrique l'AppImage Linux (outil seulement) |
| AppImage type2-runtime | **20251108**, épinglé par SHA-256 | MIT ; binaire statique qui contient aussi libfuse 3 (LGPL-2.1), squashfuse (BSD-2-Clause), zstd, zlib et musl | https://github.com/AppImage/type2-runtime | **Distribué** : c'est l'en-tête exécutable de chaque AppImage (monte l'image et lance l'application). Point 5 : textes joints à l'AppImage (`third_party/licenses/appimage-runtime/`, aussi mimalloc MIT) ; sources de libfuse 3.15.0 et du runtime jointes à chaque version |
| Liste des licences SPDX | **v3.29.0** (`tools/make-qt-notices.py`) | CC0-1.0 (données) | https://github.com/spdx/license-list-data | Textes des licences des composants tiers de Qt, copiés dans `Qt-composants-tiers.txt` (outil seulement, point 5) |
| macdeployqt, windeployqt, déploiement générique de Qt | ceux de Qt 6.12.0 | Outils de Qt (licence de Qt) | https://doc.qt.io/qt-6/deployment.html | Copient les bibliothèques et modules de Qt dans les paquets |

## Prévues, pas encore intégrées

| Nom | Version vérifiée | Licence | Dépôt | Statut |
|---|---|---|---|---|
| RtMidi | 6.1.0 (apt : 5.0.0) | Type MIT, clause non contraignante | https://github.com/thestk/rtmidi | Prévu en phase 6 |
| libmpv | — | GPLv2+ par défaut, LGPLv2.1+ avec `-Dgpl=false` | https://github.com/mpv-player/mpv | **Repli** si le prototype vidéo maison échoue (ARCHITECTURE §2.2) |
| GStreamer | — | LGPL (cœur) | https://gstreamer.freedesktop.org | **Non recommandée** (voir ARCHITECTURE §2.2) |

## Paquets système de développement (Linux Mint 22)
Installés par l'utilisateur le 2026-11-21 :
```
sudo apt install ninja-build libgl-dev libegl-dev libasound2-dev libpipewire-0.3-dev libjack-jackd2-dev libpulse-dev
```
Installés par l'utilisateur le 2026-11-22 (phase 3) : `pipewire-jack` 1.0.5 (clients JACK servis par PipeWire, via `pw-jack`) et `nasm` 2.16.01 (assembleur des optimisations x86 de FFmpeg).

`libgl-dev` et `libegl-dev` sont nécessaires à `find_package(Qt6 Gui)` (OpenGL). Les en-têtes audio servent à la phase 3. FFmpeg `-dev` est **volontairement exclu** (paquets GPL).
