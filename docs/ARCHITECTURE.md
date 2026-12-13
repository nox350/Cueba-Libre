# Cueba - Libre — Architecture (phase 0)

> Statut : **phase 0 terminée, décisions validées le 2026-11-21**. Aucun module applicatif n'est encore implémenté.
> Les éléments marqués **[DÉCIDÉ]** ont été validés explicitement.
> Les extraits C++ ci-dessous sont des **esquisses d'interfaces** destinées à la conception, pas du code compilé.

---

## 1. Environnement de référence (relevé du 2026-11-21)

| Élément | Constat | État |
|---|---|---|
| Système | Linux Mint 22 « Wilma » (base Ubuntu 24.04), noyau 6.8.0-151, x86_64, 16 cœurs, 46 Go | OK |
| Compilateur | g++ 13.3.0 (C++20 pris en charge) ; clang++ absent | OK (GCC seul) |
| Outils | CMake 3.28.3, Git 2.43.0, pkg-config 1.8.1 ; **Ninja absent** | Ninja à installer |
| Qt | **Qt 6.12.0** installée par l'installateur officiel dans `~/Qt/6.12.0/gcc_64` ; liaison dynamique vérifiée (`ldd`) | OK |
| Paquets ajoutés | ninja-build 1.11.1, libgl-dev, libegl-dev, libasound2-dev, libpipewire-0.3-dev, libjack-jackd2-dev, libpulse-dev | OK |
| FFmpeg | 6.1.1-3ubuntu5 (libavcodec-extra60, libavformat60, libavutil58, libswscale7, libswresample4) ; configuration **`--enable-gpl`** avec libx264, libx265, libxvid, librubberband, libvidstab, frei0r… ; aucun paquet `-dev` | **GPL : inutilisable tel quel pour une redistribution LGPL** |
| Audio | PipeWire 1.0.5 actif (pipewire, wireplumber, pipewire-pulse) ; pipewire-alsa présent ; runtime libasound2 1.2.11, libpulse0 16.1, libjack-jackd2-0 1.9.21 ; **pipewire-jack absent** ; aucun en-tête de développement | En-têtes à installer |
| Cartes son | NVIDIA HDA (4 sorties HDMI), Razer BlackShark V2 X (USB), HD-Audio Generic (AMD, 4 HDMI), ALC897 (analogique + numérique) | Détectées par ALSA |
| OpenGL | 4.6.0, NVIDIA GeForce RTX 4070 SUPER, pilote propriétaire 580.178.04, rendu direct | OK |
| Session | X11 | — |
| Écrans | 3 × 1920×1080 @ 60 Hz : DP-2 (0,0), DP-4 principal (1920,0, jusqu'à 240 Hz), HDMI-0 (3840,0) | OK |

---

## 2. Évaluation des choix techniques

Sources consultées le 2026-11-21 (dépôts et sites officiels) : github.com/mackron/miniaudio, github.com/thestk/rtaudio, github.com/thestk/rtmidi, github.com/mpv-player/mpv (fichiers `Copyright` et `include/mpv/render.h`), gstreamer.freedesktop.org (FAQ licences), ffmpeg.org/legal.html, qt.io (obligations LGPL, blogs de sortie 6.8 et 6.12), doc.qt.io/qt-6/qt-releases.html.

### 2.1 Sortie audio : miniaudio ou RtAudio

| Critère | miniaudio | RtAudio |
|---|---|---|
| Licence | Au choix : domaine public (Unlicense) ou MIT No Attribution | Type MIT ; demande non contraignante de renvoyer les modifications à l'auteur |
| Dernière version | 0.11.26 (2026-10-31) | 6.0.1 (soversion 7) ; apt n'a que la 5.2.0 (ancienne API) |
| Maintenance | Active | Active, rythme plus lent |
| Backends Linux | ALSA, PulseAudio, JACK (OSS, sndio pour les BSD) | ALSA, PulseAudio, JACK, OSS |
| PipeWire natif | **Absent du README de la version publiée** | **Absent** |
| Distribution | Un seul en-tête, intégrable au dépôt avec une version figée | Bibliothèque C++ ; il faudrait l'intégrer (6.x) puisque apt n'a que la 5.2 |
| Gestion d'erreurs | Codes de retour | 6.x : plus d'exceptions, API de sélection des périphériques modifiée |
| Non vérifié | Ouverture simultanée de plusieurs périphériques, notifications de changement (absent du README, l'en-tête n'a pas pu être lu) | Comportement multi-périphériques sous PipeWire |

**Constat commun** : ni l'une ni l'autre ne parle PipeWire directement. Sous Mint 22, le chemin le plus « professionnel » est le backend **JACK servi par PipeWire** (`pipewire-jack`, absent actuellement), qui expose les canaux de chaque interface comme des ports. Le backend ALSA passe soit par le greffon pipewire-alsa (partagé), soit par `hw:` en accès exclusif, ce qui entre en conflit avec PipeWire.

**[DÉCIDÉ le 2026-11-22, après le prototype de la phase 3] Linux : PipeWire natif (libpipewire), derrière `IAudioBackend`.**

Ce choix remplace la décision provisoire « miniaudio », prise en phase 0. Les mesures (`TESTING.md`, P3-0) ont été faites sur les trois candidats.
- **miniaudio 0.11.26** échoue sur P5 : après un débranchement, `ma_device_uninit` reste bloqué. C'est un problème connu de miniaudio, non corrigé (ticket #881). En plus, elle remixe 8 canaux par défaut.
- **RtAudio 6.0.1** :
  - en PulseAudio, il refuse plus de 6 canaux ;
  - en JACK, il mêle des applications aux périphériques ;
  - dans les deux cas, il ne signale ni l'apparition ni la disparition d'un périphérique.
- **PipeWire natif** est le seul à réussir P1, P3 et P5 sans contournement :
  - les noms de nœuds sont exacts ;
  - les positions de canaux sont données explicitement ;
  - les apparitions et disparitions sont notifiées par le registre ;
  - la réouverture prend 0,3 ms.

Conséquences :
- **Un Linux sans PipeWire n'est pas pris en charge en phase 3** (`KNOWN_ISSUES.md`).
- **Windows et macOS** : **miniaudio** (WASAPI, CoreAudio), décidé le 2026-12-11 avec l'utilisateur (étape de portabilité, avancée de la phase 9). `MiniaudioBackend` respecte le contrat de `IAudioBackend` (§6.2) : identifiant stable du système, jamais de bascule vers une autre sortie (`noAutoStreamRouting`), canal n = canal physique n (mode « simple », disposition de la sortie reprise si elle diffère), rappel sans allocation ni verrou, apparitions et disparitions relevées par comparaison des listes toutes les 500 ms, MMCSS « Pro Audio » sous Windows. Minuteurs de Windows à 1 ms (`TimerResolution`, K36). Son blocage P5 était propre à son backend PulseAudio : à revérifier sur un vrai Windows et un vrai Mac.
- **RtAudio** ne sert qu'aux outils de mesure `tools/audio-probe` ; miniaudio aussi sous Linux.
- **Priorité temps réel du thread audio** : non obtenue pendant le prototype (K21). Tant que K21 est ouvert, P2 reste « non concluant ».

### 2.2 Moteur vidéo : maison (FFmpeg + OpenGL), libmpv ou GStreamer

| Critère | FFmpeg + OpenGL maison | libmpv | GStreamer |
|---|---|---|---|
| Licence | FFmpeg LGPL 2.1+ si compilé **sans** `--enable-gpl` ni `--enable-nonfree` | GPLv2+ par défaut ; LGPLv2.1+ seulement si compilé avec `-Dgpl=false`, ce qui retire entre autres la sortie X11 et le décodage matériel vdpau (nvdec « fonctionne généralement »). Une FFmpeg GPL rend l'ensemble GPL | Cœur LGPL ; plugins à brevets connus relégués dans « ugly » ; « bad » contient les plugins en maturation |
| Synchronisation A/V | **Maîtrise totale** : horloge maîtresse = horloge du périphérique audio de la cue. C'est aussi le **risque principal** (dérive, VFR, PTS cassés, images perdues), entièrement à notre charge | mpv sort l'audio par son propre système de sortie. **Pas d'intégration dans notre matrice de routage ni nos cartes** : une cue audiovisuelle aurait deux moteurs audio. Risque **élevé** pour le routage multicarte | Horloges de pipeline robustes, mais l'audio sortirait aussi par les sinks GStreamer, sauf à tout récupérer par appsink, ce qui revient à refaire le travail |
| Multi-flux | Un décodeur par instance ; composition libre dans notre moteur de rendu | Une instance mpv par flux ; un seul contexte de rendu par instance (`render.h`) ; rendu possible dans un FBO fourni par l'application | Un pipeline par flux ; composition par un compositeur GStreamer ou dans l'application |
| Multi-écrans, surfaces, duplication | Natif à notre conception (§6.4) | Possible via FBO puis composition maison, donc la moitié du moteur reste à écrire | Possible ; intégration Qt 6 à évaluer, coûteuse |
| Décodage matériel | À notre charge (hwcontext FFmpeg : VAAPI, NVDEC) ; interopérabilité GL sans copie complexe | Intégré | Intégré, selon les plugins de la plateforme |
| Effort | **Le plus élevé** | Moyen, mais limité par l'audio | Élevé (déploiement multiplateforme des plugins) |

**[DÉCIDÉ] Moteur maison FFmpeg (LGPL) + OpenGL, validé par un prototype limité dans le temps, avec libmpv en repli.**

Prototype (début de la phase 4) : **budget de 6 sessions de travail** (une session = une séance de développement conclue par un point d'étape). Seuils validés le 2026-11-21. **Échec** si, à la fin du budget, l'un d'eux n'est pas atteint sur la machine de référence (§1) :
- 3 sorties plein écran simultanées (DP-2, DP-4, HDMI-0), **toutes réglées à 60 Hz** (DP-4 ramené de 240 à 60 Hz pour ce test), chacune lisant un fichier H.264 1080p60 différent : **≤ 1 image perdue par sortie en 10 min** (compteur d'images incrusté et vérifié) ;
- décalage A/V d'une cue audiovisuelle (sortie audio réelle) : **|Δ| ≤ 20 ms**, et **dérive ≤ 5 ms sur 30 min** ;
- 2 flux 1080p60 en fondu enchaîné sur une même surface : **aucune image perdue** pendant le fondu ;
- délai GO → première image après Load : **≤ 50 ms** ;
- fichier VFR de test : chaque image affichée à **± 1 période de rafraîchissement** de son PTS.

En cas d'échec, on bascule sur **libmpv** (compilée en LGPL, `-Dgpl=false`) derrière la **même** interface `IVideoEngine` (§6.3), avec rendu dans nos FBO. Limite connue de ce repli : l'audio des cues audiovisuelles sortirait par mpv et non par notre routage. Ce point devra être traité à ce moment-là, et il est signalé dès maintenant. Les modules `engine`, `ui` et `display` ne dépendent que de `IVideoEngine`, donc la bascule reste locale à `cueba_video` et `cueba_render`.

Justification du choix maison : c'est la seule option où l'audio d'une cue vidéo passe par **notre** moteur audio (routage, cartes multiples, fondus, Panic), et où les surfaces et sorties restent sous notre contrôle. C'est aussi ce que prévoit le cahier (§3). Le risque est réel : il est réduit par une séparation stricte décodage / horloge / rendu (§8) et par des tests automatisés de dérive sur des fichiers générés (§9).

### 2.3 Framework de tests — **décidé : Qt Test**
Fourni avec Qt, aucune dépendance de plus, intégration ctest, gestion de la boucle d'événements et de `QSignalSpy`. GoogleTest (BSD-3) et Catch2 (BSL-1.0) n'apportaient rien d'indispensable.

### 2.4 Licences pour la redistribution

**Qt 6** (qt.io, « open source LGPL obligations ») :
- licence open source principale : LGPLv3. Certaines parties de Qt sont **seulement GPL**. Vérifié dans le SBOM de l'installation (`~/Qt/6.12.0/gcc_64/sbom/qtbase-6.12.0.spdx`) : Core, Gui, Widgets, Network, OpenGL, OpenGLWidgets, Test et DBus sont déclarés `LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only`. Les outils de build (moc, rcc, uic, qmake…) sont sous `GPL-3.0-only WITH Qt-GPL-exception-1.0` et ne sont pas redistribués ;
- **édition de liens dynamique** (une édition statique exposerait l'application à la LGPL) ;
- l'utilisateur doit pouvoir modifier Qt, refaire l'édition de liens **et exécuter** le binaire obtenu (LGPLv3, « installation information », pas de tivoïsation) ;
- fournir le code source complet de Qt utilisé, ou une offre écrite, même sans modification ;
- en cas de non-conformité, la distribution est interdite.

**Version de Qt** — **décidé : 6.12 LTS** (sortie le 30/09/2026, maintenance sur 5 ans). Qt 6.8 a été écartée parce que ses correctifs récents (6.8.8) sont réservés aux clients commerciaux (doc.qt.io/qt-6/qt-releases.html). Attention : pour toute LTS, l'accès immédiat aux correctifs tardifs est réservé aux clients commerciaux, donc la même question se posera pour 6.12 avec le temps.

**FFmpeg** (ffmpeg.org/legal.html) :
- LGPL 2.1+ seulement si compilé **sans** `--enable-gpl` et **sans** `--enable-nonfree`, avec édition de liens dynamique, fourniture du code source de FFmpeg (même sans modification) et aucune bibliothèque GPL liée ;
- **la FFmpeg système de cette machine est GPL** (`--enable-gpl`, x264, x265, xvid…). On peut s'en servir pour développer en local, mais **tout binaire redistribué devra utiliser une FFmpeg compilée par nos soins** en configuration LGPL, avec uniquement des bibliothèques externes compatibles ;
- brevets : FFmpeg déclare ne pas savoir si ses algorithmes sont brevetés. H.264, HEVC, AAC, etc. peuvent être soumis à des licences de brevets **selon le pays et l'usage**. Une évaluation juridique sera nécessaire avant toute distribution publique (je ne peux pas la fournir) ;
- garde-fou prévu (phase 4) : vérification au démarrage de `avcodec_license()` / `avutil_license()`, avec avertissement en développement et refus dans une version distribuée si la chaîne indique GPL.

**[DÉCIDÉ] FFmpeg compilée par nos soins en LGPL** dès la phase 3 (décodage audio), dans un préfixe local, avec une version figée. Les paquets FFmpeg d'apt (GPL) ne sont jamais utilisés pour compiler Cueba - Libre. **Fait le 2026-11-22** : FFmpeg **9.0.2**, choisie par l'utilisateur, compilée par `tools/build-ffmpeg.sh`, avec la configuration exacte et les vérifications décrites dans `DEPENDENCIES.md`. Le garde-fou prévu en phase 4 est avancé : `avcodec_license()` et les autres sont vérifiées au démarrage dès la phase 3. En développement, un échec est seulement écrit au journal ; avec `CUEBA_DISTRIBUTION`, l'application refuse de démarrer.

---

## 3. Modules et frontières

### 3.1 Règle de dépendance à Qt
**[DÉCIDÉ]** Les modules non graphiques (modèle, commandes, moteur de cues, planificateur, projet, moteurs média) peuvent dépendre de **Qt Core** uniquement (QUuid, QJsonDocument, QString, conteneurs). Ils ne dépendent **jamais** de Qt Widgets. Les modules vidéo et écrans dépendent en plus de **Qt Gui** (QWindow, QScreen, QOpenGLContext), jamais de Widgets. Le code exécuté dans le callback audio temps réel n'utilise **aucune** API Qt.

### 3.2 Liste des modules (cibles CMake prévues)

| Cible | Rôle | Dépend de |
|---|---|---|
| `cueba_core` | Types de base : `CueId`, `Result<T>`, `Duration`, `IClock`, écriture atomique `writeFileAtomically` (déplacée depuis `cueba_project` en phase 2 ; le journal est dans `cueba_log`) | Qt Core |
| `cueba_model` | Modèle de données : projet, listes de cues, cues, registre de types ; `Continuation` (0.3.1) : comment une cue démarre sans GO, la règle R1 du moteur lue sur le projet (colonne « Départ », inspecteur) | core |
| `cueba_commands` | Couche de commandes, pile annuler/rétablir, garde de mode | model |
| `cueba_project` | Lecture/écriture JSON, migrations, écriture atomique, sauvegarde auto, reliaison des médias ; regroupement pour l'export (`ProjectBundle`, étape 7b : `planBundle`, `runBundle`, sans interface) | model |
| `cueba_settings` | Préférences utilisateur, configuration machine (correspondance des périphériques logiques et physiques). **Phase 2, étape 4** : `PreferencesStore`, fichier `$XDG_CONFIG_HOME/cueba-libre/preferences.json` (format `cueba-libre-preferences` v1, écrit de façon atomique). Il contient les raccourcis modifiés, la disposition des panneaux, la confirmation de suppression, l'incrément de numérotation et l'empreinte du mot de passe Spectacle. Un fichier illisible ou d'une version future n'est jamais écrasé. Qt Core seulement : la normalisation et les conflits de raccourcis (`QKeySequence`, Qt Gui) sont traités dans l'interface (`ui/ShortcutCatalog`, phase 2, étape 10) | core |
| `cueba_media_api` | **Interfaces abstraites** : `IAudioEngine`, `IVideoEngine`, `IDisplayManager`, `IPlaybackInstance`, événements | core |
| `cueba_scheduler` | Horloge monotone, file d'événements temporisés, pré-attente/post-attente | core |
| `cueba_engine` | Exécution des cues : GO/STOP, groupes, auto-continue/auto-follow, exécuteurs par type | model, scheduler, media_api |
| `cueba_ffmpeg` | **Phase 3, étape 0** : accès commun à FFmpeg 9.0.2 LGPL (`ffmpeg::info`, `ffmpeg::checkLicense`), lié par l'application et, ensuite, par l'audio et la vidéo. CMake ne trouve FFmpeg que dans `CUEBA_FFMPEG_ROOT` | core, FFmpeg |
| `cueba_audio_rt` | **Phase 3, étape 2** : cœur temps réel, sans Qt ni `cueba_core` (une inclusion Qt n'y compilerait pas). `SpscRing` / `SpscQueue` (un producteur, un consommateur, sans verrou), `Mixer` (une instance par périphérique ouvert : `render()` est la seule fonction appelée par le thread temps réel, sans allocation, vérifié par test) | — |
| `cueba_audio` (début) | **Phase 3, étape 3** : `audio::probe`, `audio::countFrames`, `SourceReader` (FFmpeg + swresample vers float entrelacé ; zone et boucles en trames de la source ; le rééchantillonneur n'est pas vidé à la jonction d'une boucle, d'où une suite continue). Jamais appelé depuis le thread temps réel | core, media_api, audio_rt, ffmpeg |
| `cueba_audio` (moteur) | **Phase 3, étape 4** :
- `IAudioBackend` (interface interne), `PipeWireBackend` (libpipewire), `AudioEngine` (`IAudioEngine`, `IPlaybackRegistry`).
- **Threads** :
  - le thread du moteur de cues est le seul producteur des commandes des mixeurs ;
  - un thread de contrôle lit leurs événements, l'état des flux et les apparitions / disparitions ;
  - un thread de décodage remplit les anneaux ;
  - le thread temps réel de PipeWire n'appelle que `Mixer::render`.
- **Saut dans une cue en cours** (étape 6b) : le moteur prépare une source neuve à la position demandée (même périphérique, même mixeur, même spec : sortie, matrice, niveau, balance), puis envoie au mixeur la commande `Handover` (voix qui cède → voix prête). Dans le temps réel, sans allocation : la voix qui cède baisse en 5 ms puis se tait ; la voix qui reprend copie l'état du gain (niveau, balance, fondu en cours, avancés de la durée de la baisse) et commence à la trame exacte où l'autre se tait. L'instance garde son identifiant ; les événements de la voix cédée sont tus. En pause, la voix qui reprend attend en pause.
- **Ordres groupés** (K47) : chaque action du moteur de cues (GO, Lancer, Arrêter, pause, reprise, Tout en pause, Tout reprendre, déplacement, relevé périodique qui déclenche les enchaînements) est encadrée par `ICueExecutor::beginGroup()` / `endGroup()`, que l'exécuteur Audio transmet à `IAudioEngine::beginStartGroup()` / `endStartGroup()` (imbrication permise). Dans un groupe, le premier ordre envoyé à un mixeur est précédé de `Hold` : le mixeur met de côté les ordres suivants (réserve préallouée, sans allocation). `Release`, envoyé à la fin du groupe, les applique tous dans l'ordre, au début d'un même rendu. Deux départs au même instant logique visent aussi la même trame, calculée une seule fois par sortie. Résultat : sur une même sortie, deux cues lancées ensemble partent au même échantillon, même si la carte calcule un tampon entre leurs deux ordres. Ce cas donnait un tampon d'écart, 6 ms mesurés sur un vrai Mac. Entre deux sorties distinctes, aucune garantie : leurs horloges matérielles sont indépendantes.
- **Synchronisation entre cartes** (K49, expérimentale) : active seulement quand deux sorties au moins sont ouvertes.
  - **Horloge filtrée** par sortie (`rt/ClockFilter.h`, boucle à verrouillage de délai du second ordre, dans le temps réel, sans allocation) : instant de chaque trame et vitesse réelle par rapport à l'horloge du système. Publiée par compteur de séquence.
  - **Retard** par sortie : annoncé par le backend (`IAudioBackend::outputLatency` : PipeWire `pw_time`, CoreAudio retard + marge + tampon + flux, WASAPI retard du flux + tampon) plus une correction manuelle (`IAudioEngine::setLatencyCorrection`, préférences de la machine, fenêtre Périphériques).
  - **Départ commun** : dans un groupe d'ordres, un instant d'écoute unique par instant logique, assez loin pour que chaque sortie ouverte puisse le tenir (deux périodes, son retard, 2 ms de marge). Chaque sortie vise la trame qui sortira à cet instant.
  - **Dérive** : la source est décodée avec le rééchantillonneur toujours actif (`SourceReader::open(…, driftCorrection)`). Le fil de décodage règle son rapport toutes les 100 ms (en trames de la carte), autour de la vitesse mesurée de la carte, d'après l'écart entre le contenu entendu et l'instant d'écoute prévu (constante de temps 20 s, ±200 ppm au plus). Le contenu « nominal » rendu est compté d'après ce que le rééchantillonneur a réellement converti.
- **Perte d'une sortie** : ses cues passent en erreur. À son retour, elle est rouverte avec un mixeur **neuf**, et aucune cue ne reprend d'elle-même.
- **Instants** : le rappel temps réel publie le couple (trame, instant de l'horloge du moteur de cues), qui sert à convertir `start(at)` en trame. | core, media_api, audio_rt, ffmpeg, libpipewire, Qt DBus (rtkit) |
| `cueba_ui` (phase 3, étape 6b.3) | `SeekBar` (barre de la cible, déplacement au relâchement, Échap prise avant les raccourcis pendant un glissement) ; `ControlPanel` note la cible au début de chaque geste et la transmet avec la demande ; `MainWindow::seekTarget` refuse si la cible a changé, puis passe par `EngineHost::seek`. « Lancer à… » et « Relancer à… » visent `launchCandidate()` (cible qui ne joue plus, sinon la sélection quand rien ne joue). Aucune de ces actions ne passe par la couche de commandes : elles ne modifient pas le projet | engine |
| `cueba_engine` (phase 3, étape 6b) | Actions d'exploitation sur une cue à média, hors couche de commandes (elles ne modifient pas le projet, comme GO) et permises en Mode Spectacle : `CueEngine::seek` → `ICueRun::seek` (refus par défaut pour une cue sans média) ; `startAt` déclenche avec un `MediaPoint` (position, passe) lu par l'exécuteur via `RunContext::startPoint`, transmis au moteur audio dans `AudioSourceSpec::startAt` ; `RunContext::failAt` donne la position d'un échec, retenue par le moteur (`failurePoints`, session seulement, oubliée si la cue est relancée ou modifiée, ou si le projet change) pour `restartAtFailure`. Position au journal toutes les 5 s par `AudioExecutor` (relevé existant de 10 ms), jamais par l'interface | core, model, media_api |
| `cueba_engine` (phase 3, étape 5) | Pause / reprise génériques : les tâches d'une cue gardent leur échéance et leur fonction ; une pause les retire du planificateur et les reprogramme avec leur temps restant, y compris Auto-Continue. `RunContext::fail`, `ICueRun::pause/resume`, `ICueExecutor::prepare/panic`. `AudioExecutor` ne dépend que de `IAudioEngine`. `EngineHost` peut recevoir l'horloge partagée avec l'audio et ne publie vers l'interface que ce qui change | model, scheduler, media_api |
| `cueba_platform` (phase 3, étape 6a) | Services du système d'exploitation : `ISleepInhibitor`, verrou « sleep:idle » en mode « block » auprès de systemd-logind (D-Bus système, appel asynchrone), pris en Mode Spectacle et relâché au retour en Édition ; un refus est signalé sans bloquer le mode. `SingleInstance` (portabilité, 2026-12-12) : une seule copie de l'application par utilisateur ; un fichier ouvert ailleurs est remis à la copie ouverte (ligne UTF-8 sur `QLocalServer`, réponse « ok ») ; sans réponse, la nouvelle copie ne démarre pas | core, log (Qt DBus, Qt Network en privé) |
| `cueba_media_library` (phase 3, étape 6a) | Bibliothèque multimédia : `MediaProbeService` (implémente `IMediaProbe` de `media_api`), sondage dans un seul fil de priorité basse (nice 10), cache par chemin, taille et date de modification ; durée exacte (`audio::exactFrameCount` : en-tête pour WAV / AIFF / FLAC, décompte complet sinon). L'écouteur est appelé dans le fil de sondage : l'interface renvoie le résultat vers son thread. La lecture ne dépend jamais du sondage | media_api, audio (en privé) |
| `cueba_media_library` (phase 3, étape 7) | `IMediaProbe::inspect` (genre d'un fichier par son contenu, réponse toujours donnée), `findFiles` (recherche par nom pour la reliaison), `readableExtensions` (filtre de « Choisir… »). L'interface reçoit les réponses par un relais (`MainWindow::ProbeRelay`), détaché à la destruction de la fenêtre. Le modèle reconnaît un genre de média (`MediaKind`, `ICueType::acceptsMedia`) et jamais une extension | media_api, audio (en privé) |
| Vumètres (phase 3, étape 6a) | `IAudioMeters` (`media_api`), implémenté par `AudioEngine`. Le thread temps réel écrit les crêtes et les compteurs d'écrêtage en atomiques (mixeur, déjà en place). Le thread de contrôle les relève toutes les 2 ms (`takeOutputPeak`, `takeVoicePeak`, un seul preneur) et les accumule. L'interface les lit (`takeMeters`) et applique la logique d'affichage (`PeakMeter` : montée, retombée, crête maintenue, témoin persistant). Le témoin s'allume sur une hausse du compteur : aucun écrêtage n'est manqué entre deux images | media_api, audio, ui |
| `cueba-libre` (racine de composition) | Crée l'horloge partagée, `PipeWireBackend`, `AudioEngine`, puis `MainWindow` avec ces services. Sans PipeWire : démarrage normal, les cues Audio échouent avec un message (K22) | tout |
| `cueba_audio` | Décodage audio (FFmpeg + swresample), mixage, routage, sortie (miniaudio/RtAudio) | core, media_api |
| `cueba_video` | Décodage vidéo (FFmpeg), horloge vidéo, file d'images | core, media_api |
| `cueba_render` | Rendu OpenGL des surfaces, fenêtres de sortie | video, media_api, Qt Gui |
| `cueba_display` | Gestionnaire d'écrans et de surfaces, mapping, prévisualisation | media_api, Qt Gui |
| `cueba_medialib` | Bibliothèque de médias, sondage (durée réelle), miniatures | core, (FFmpeg) |
| `cueba_timeline` | Modèle et logique de timeline (phase 7) | model, scheduler |
| `cueba_control` | MIDI (RtMidi), OSC, Art-Net, sACN, timecode ; porte de sortie qui coupe les sorties en Répétition | core, engine (via interfaces) |
| `cueba_hardware` | Registre des périphériques (audio, écrans, MIDI, réseau), état de connexion, diagnostics. **Phase 3, étape 6c.2** : patch audio de la machine (`hardware/AudioPatch`) : `resolveAudioPatch` (état de chaque sortie logique du projet : reliée, périphérique absent, canaux insuffisants, non reliée ; patch transmis au moteur, sans les sorties inutilisables), `audioPatchProposals` (sortie de même nom reliée dans un autre projet, jamais appliquée d'elle-même), `withLegacyPatchCommitted` (ancien réglage par nom retenu pour un projet migré à son enregistrement au format 3), `AudioPatchManager` (seule porte de modification, refus en Mode Spectacle par une fonction de verrou fournie à la composition) | model, settings, media_api |
| `cueba_log` | Journal asynchrone, journal de récupération. **Phase 1, étape 8** : catégories Qt (`cueba.app`, `cueba.ui`, `cueba.commands`, `cueba.project`, `cueba.engine`), un fichier par session dans `$XDG_STATE_HOME/cueba-libre/logs` (20 sessions conservées), écriture par un thread dédié, messages critiques et fatals écrits avant le retour de l'appel. Interdit dans un callback audio temps réel. Journal de récupération : phase 9 | core |
| `cueba_ui` | Interface Qt Widgets (liste des cues, inspecteur, transport déporté…) | commands, model (lecture seule), engine (façade), media_api (types) |
| `cueba-libre` | Exécutable, **racine de composition** : seul endroit qui instancie les implémentations concrètes | tout |

### 3.3 Schéma des dépendances

```
                         ┌───────────────────────┐
                         │   cueba-libre (app)    │  racine de composition
                         └───────────┬───────────┘
        ┌───────────────┬────────────┼──────────────┬───────────────┐
        ▼               ▼            ▼              ▼               ▼
   ┌─────────┐    ┌──────────┐  ┌─────────┐  ┌────────────┐  ┌───────────┐
   │   ui    │    │ project  │  │ control │  │  hardware  │  │ settings  │
   └────┬────┘    └────┬─────┘  └────┬────┘  └─────┬──────┘  └───────────┘
        │              │             │             │
        ├──► commands ─┤             │             │
        │       │      │             │             │
        │       ▼      ▼             │             │
        ├──►  model ◄──────────── engine ◄─────────┘ (via interfaces)
        │       ▲          ┌────────┘ │
        │       │          ▼          ▼
        │    timeline   scheduler  media_api  ◄─────────────────────┐
        │                              ▲  (interfaces abstraites)   │
        └──────── types seulement ─────┘                            │
                                                                    │
     Implémentations (connues seulement de l'app) :                 │
     audio ──┐  video ──► render   display   medialib ──────────────┘
             └──────────── implémentent media_api
                                    ▼
                                  core
```

Règles vérifiables, contrôlées en CMake par les `target_link_libraries` et par une revue des `#include` :
1. `ui` ne lie **aucune** cible d'implémentation média (`audio`, `video`, `render`, `display`, `medialib`). Elle ne voit que `media_api` (types, handles) et la façade du moteur.
2. `audio`, `video`, `render`, `display` ne lient **ni** `ui` **ni** Qt Widgets.
3. `engine` ne lie que `media_api`, jamais une implémentation : il pilote un `IAudioEngine` abstrait, donc les tests du moteur sont possibles sans carte son.
4. `model` ne connaît ni `engine` ni `ui`.

---

## 4. Modèle de données des cues

### 4.1 Cue
```cpp
using CueId = QUuid;            // UUID v4 généré à la création, immuable, jamais réutilisé

struct Cue {
    const CueId    id;           // identité interne, stable au déplacement et à la renumérotation
    CueNumber      number;       // libellé modifiable, hiérarchique, peut être vide
    QString        name;
    CueTypeId      type;         // ex. "audio", "video", "group", "stop"… (chaîne, extensible)
    CueColor       color;        // palette nommée (none, red, orange…)
    QString        description;
    QString        notes;        // notes opérateur
    bool           enabled = true;
    std::optional<MediaRef>  media;      // référence de média facultative
    std::vector<CueId>       targets;    // cibles facultatives (Stop, Fade, GoTo…)
    Duration       preWait{0};
    Duration       postWait{0};
    ContinueMode   continueMode = ContinueMode::DoNotContinue; // AutoContinue, AutoFollow
    TriggerConfig  triggers;     // raccourci clavier, MIDI, OSC, timecode (à remplir phases 6-7)
    std::optional<FadeConfig>     fade;
    std::optional<PlaybackConfig> playback;  // in/out, boucles, vitesse
    std::unique_ptr<CueParams>    params;    // paramètres propres au type
};
```
L'**état d'exécution** (inactif, pré-attente, en cours, en pause, fondu, erreur) **n'est pas stocké dans la cue**. Il appartient au moteur (`CueRuntimeState`, indexé par `CueId`), ce qui garde le modèle sérialisable et évite qu'un état d'exécution soit enregistré dans le projet.

### 4.2 Numérotation hiérarchique
- **[DÉCIDÉ]** `CueNumber` est un **texte alphanumérique dès la v1** : vide, ou segments séparés par `.`, chaque segment composé de lettres et de chiffres (`1`, `1.1`, `1.2.1`, `1a`, `A.3`, `12b.4`). Espaces de début et de fin retirés. Interdits : segment vide (`1.`, `.1`, `1..2`), espaces internes, ponctuation autre que `.`.
- **Tri naturel** : comparaison segment par segment. Dans un segment, les suites de chiffres sont comparées numériquement et les suites de lettres sans tenir compte de la casse (`1 < 1.1 < 1.2 < 1.10 < 1a < 2 < 10 < A < a.2 < B`). Une égalité sans tenir compte de la casse est départagée par le texte exact, pour un ordre total et déterministe.
- **Unicité** : sans tenir compte de la casse (`1A` et `1a` sont considérés identiques et refusés ensemble), pour éviter toute ambiguïté au déclenchement par OSC.
- L'unicité porte sur l'ensemble du projet, cue carts compris. Un numéro en double est refusé par la commande.
- La hiérarchie des numéros est une **notation**, indépendante de l'arbre des groupes : une cue `3.1` peut être hors du groupe `3`. La renumérotation automatique (commande dédiée) propose `n.1, n.2…` pour les enfants d'un groupe numéroté `n`.
- Un numéro n'est **jamais** une clé : les cibles, groupes et déclencheurs référencent des `CueId`.

### 4.3 Types extensibles
```cpp
class ICueType {                       // un descripteur par type, enregistré au démarrage
public:
    virtual CueTypeId id() const = 0;  // "audio"
    virtual CueCategory category() const = 0; // Media, Control, Group, External
    virtual QString displayName() const = 0;  // « Audio » (fr)
    virtual std::unique_ptr<CueParams> createParams() const = 0;
    virtual Result<std::unique_ptr<CueParams>> readParams(const QJsonObject&, int formatVersion) const = 0;
    virtual QJsonObject writeParams(const CueParams&) const = 0;
    virtual std::vector<ValidationIssue> validate(const Cue&, const Project&) const = 0;
};
class ICueExecutor {                   // côté moteur, un par type exécutable
public:
    virtual Result<void> start(CueRunContext&) = 0;
    virtual void stop(CueRunContext&, StopMode) = 0;
    virtual void pause(CueRunContext&) = 0;
    virtual void resume(CueRunContext&) = 0;
    virtual void load(CueRunContext&) = 0;   // préchargement
};
```
`CueTypeRegistry` (modèle) et `ExecutorRegistry` (moteur) associent un `CueTypeId` à un descripteur et à un exécuteur. **Ajouter un type = enregistrer deux objets**, sans toucher au cœur du moteur. Un type **inconnu** à la lecture (version plus récente, module absent) est conservé tel quel (JSON brut), affiché « type inconnu », non exécutable, et réécrit à l'identique à l'enregistrement. Aucune perte silencieuse.

### 4.4 Groupes et listes (implémenté en phase 1, étape 3)
```cpp
enum class GroupMode { Sequential, Parallel };  // Timeline et Manuel : ajoutés en phase 7, pas avant d'être exécutables
struct LoopConfig { int count = 1; };          // 1 = une fois, n > 1, 0 = infini
struct GroupParams : CueParamsBase<GroupParams> { GroupMode mode; LoopConfig loop; };
class Cue { /* … */ const std::vector<CueId>& children() const; };   // enfants portés par la cue
struct CueList { CueListId id; QString name; std::vector<CueId> children; };
class Project { /* lecture seule */ };   // cues indexées par CueId, index des parents et des numéros
```
Écart par rapport à l'esquisse de phase 0 : les enfants sont portés par `Cue` (et sérialisés au niveau de la cue, clé `"children"`), et non par `GroupParams`. Les opérations d'arbre (insertion, suppression, déplacement) restent ainsi génériques, quel que soit le type de conteneur. Le type déclare s'il est conteneur (`ICueType::isContainer()`). Un type **inconnu** est traité comme un conteneur possible, pour conserver les enfants d'un type venant d'une version plus récente.
- **Arbre strict** : chaque cue a exactement un parent (une liste ou un groupe). Un index `parentOf` est reconstruit après chaque commande. Déplacer un groupe dans un de ses descendants est refusé par la commande (cycle de contenance impossible).
- **Références invalides** : une cible absente donne un `ValidationIssue` (affiché, cue marquée en erreur, non exécutée) à la lecture comme après une suppression. Supprimer une cue ciblée propose de nettoyer ou de conserver la référence cassée et le signale ; rien n'est fait en silence.
- **Séquences circulaires** (GoTo/Start qui se déclenchent mutuellement) : détectées statiquement par un parcours de graphe (avertissement à l'édition) et à l'exécution par un garde de réentrance par chaîne de déclenchement (ensemble des `CueId` déjà déclenchés dans la même chaîne synchrone, avec une profondeur maximale).
- **Pas de double exécution accidentelle** : relancer une cue déjà en cours suit une politique explicite par type (`Ignore` par défaut, `Restart`, `Layer`). La décision est journalisée.

---

### 4.5 Sémantique d'exécution (implémentée en phase 1, étape 6)
- **Temps logique** : chaque enchaînement est calculé à partir de l'instant *prévu* de l'événement précédent, et non de l'instant où le moteur s'est réveillé. Les durées s'additionnent sans dérive, quelle que soit la fréquence des `tick()` (test `timingIndependentOfTickGranularity`).
- **Cue** : pré-attente, puis action (`Started`), puis fin (`Finished`) ou arrêt (`Stopped`).
- **Continuation (Auto-Continue / Auto-Follow)**, implémentée en phase 2, étape 1. Elle est gérée de façon générique par `CueEngine` (aucun exécuteur de type n'a à la connaître) :
  - **R1** : une cue enchaîne vers sa **sœur suivante**, dans le même conteneur de la copie figée. Les sœurs qui ne démarrent pas (désactivées, invalides, déjà en cours) sont sautées, et la chaîne continue.
  - **R2 Auto-Continue** : la suivante est déclenchée au **début de l'action** (après la pré-attente), plus la post-attente. Une post-attente nulle démarre les deux ensemble.
  - **R3 Auto-Follow** : la suivante est déclenchée à la **fin normale** de l'action, plus la post-attente (décision du 2026-11-22).
  - **R4** : une cue arrêtée de l'extérieur, ou en erreur, ne déclenche aucune continuation, et sa continuation en attente est annulée.
  - **R5** : pendant la post-attente avant sa continuation, la cue reste active (état `PostWait`, événement `PostWaitStarted`). Un STOP sur elle annule la continuation. Une cue sans continuation n'a pas de phase de post-attente.
  - **R6 Groupe séquentiel** : il démarre son premier enfant. La suite passe par la continuation, avec un **Auto-Follow implicite** pour les enfants sans continuation : c'est le comportement de la phase 1, conservé. Un enfant en Auto-Continue chevauche la suite. Un passage se termine quand plus aucun enfant n'est actif, post-attentes comprises.
  - **R7 Groupe parallèle** : la continuation des enfants lancés par le groupe est ignorée (avertissement de validation `IgnoredContinuation`), pour ne jamais lancer une cue deux fois.
  - **R8 GO** : la tête de lecture passe à la première sœur **après la chaîne** déclenchée.
  - **R9** : la continuation vaut quel que soit le déclencheur (GO, cue Démarrer, groupe). La dernière sœur ne déclenche rien. Un cycle qui relance une cue encore active est ignoré (politique Ignore). Les autres cycles sont bornés par les garde-fous ci-dessous et signalés statiquement.
  - Mécanisme : `ICueRun::childContinuation()` (`Own`, `FollowByDefault`, `Ignore`) permet à un conteneur d'adapter la continuation de ses enfants ; `RunContext::activeChildren()`.
- **Enfant arrêté de l'extérieur** (STOP, cue Arrêter ; décision du 2026-11-22) : il **ne fait pas avancer** la séquence. En séquentiel, le groupe passe aussitôt à l'état arrêté, et l'arrêt remonte aux groupes séquentiels qui l'englobent. En parallèle, les autres enfants continuent, puis le groupe se termine à l'état arrêté, sans passage de boucle suivant (validé le 2026-11-22).
- **Groupe parallèle** : tous les enfants démarrent au même instant logique ; le groupe se termine quand tous sont terminés.
- **Boucles** : 1, n, ou infini (0). Un passage de **durée nulle** n'est pas répété : la boucle s'interrompt avec un avertissement, pour éviter un blocage.
- **Arrêt** : STOP sur une cue arrête la cue et ses descendants seulement ; un parent en cours d'arrêt ne relance rien.
- **Pas de double exécution** : une cue déjà en cours n'est pas relancée (événement `Ignored`). La politique est fixe en phase 1 : les variantes `Restart` et `Layer` sont pour plus tard.
- **Cue désactivée** : non exécutée (`Skipped`) ; la séquence et la tête de lecture continuent.
- **Cue invalide** (cible absente, type inconnu, paramètres invalides) : non exécutée (`Error`).
- **Garde-fous** : profondeur maximale de déclenchements en chaîne synchrone (64) ; plafond de 100 000 tâches par réveil, au-delà duquel le moteur fait un arrêt général de sécurité.
- **Robustesse** : les fins d'action et les arrêts demandés *par une cue* sont différés au même instant logique. Une cue ne peut ainsi jamais être détruite pendant sa propre exécution (exemple : une cue Arrêter qui arrête son propre groupe). Vérifié sous AddressSanitizer et UBSan.
- **Copie figée** : une cue en cours garde la copie du projet avec laquelle elle a démarré. Une modification du projet n'affecte que les déclenchements suivants.
  - Conséquence pour le glisser-déposer (décision du 2026-11-22) : un groupe garde sa copie pour **toute** son exécution, boucles comprises. Une cue déposée dans un groupe en cours ne rejoint ni la passe en cours ni les passes suivantes de cette exécution ; elle joue au déclenchement suivant du groupe. Une cue sortie d'un groupe en cours joue encore dans l'exécution en cours. Une cue en cours que l'on déplace continue sans être relancée. Tout cela est testé dans `tst_mainwindow::dragDropDuringPlayback`.

## 5. Format de projet JSON v1

### 5.1 Fichiers et emplacements
- **[DÉCIDÉ]** Extension `.cueba` (JSON UTF-8). Paquet de projet facultatif : dossier `NomDuSpectacle.cuebapkg/` contenant `project.cueba`, `media/`, `thumbnails/`, `backups/`.
- Configuration **machine** (jamais dans le projet) : **décidé le 2026-11-26, elle est dans `preferences.json`** (format 2 des préférences, pas de `machine.json` séparé). `audioPatch` : par `projectId`, puis par identifiant de sortie logique, le périphérique (identifiant persistant PipeWire) et le premier canal physique (à partir de 1), avec les noms du projet et de la sortie au moment du réglage (propositions entre projets). L'ancien réglage par nom (`audioOutputs`, format 1 des préférences) est gardé tel quel ; il ne relie que les projets lus au format 1 ou 2 tant qu'ils ne sont pas enregistrés au format 3. Avant la première écriture au format 2, copie `preferences.json.v1.bak`, jamais écrasée. « Enregistrer sous » garde le `projectId` : la copie reste reliée sur cette machine ; un paquet exporté aussi.
- Préférences utilisateur : `$XDG_CONFIG_HOME/cueba-libre/preferences.json`.

### 5.2 Exemple commenté
Les commentaires `//` sont **explicatifs** : le fichier réel est du JSON strict, sans commentaires.
```jsonc
{
  "format": "cueba-libre-project",        // identifiant de format, refus si absent
  "formatVersion": 1,                      // entier ; lecteur v1 : refuse > 1 avec un message clair
  "application": { "name": "Cueba - Libre", "version": "0.1.0" }, // informatif
  "projectId": "6f1c2a8e-3b0d-4c4e-9a51-0d7f6c2e8b11",
  "name": "Le Songe — création 2027",
  "savedAt": "2026-11-21T14:03:12Z",

  // Sorties audio LOGIQUES (format 3, phase 3 étape 6c) : le projet décrit ce qu'il attend, pas le
  // matériel d'une machine. Identifiant immuable, nom modifiable et unique (casse confondue),
  // 1 à 32 canaux. Aucun périphérique, aucun canal physique.
  "audioOutputs": [
    { "id": "a7e0…", "name": "Façade", "channels": 2 },
    { "id": "c311…", "name": "Retours plateau", "channels": 4 }
  ],
  "videoSurfaces": [
    { "id": "5d2b…", "name": "Écran principal", "width": 1920, "height": 1080 }
  ],

  "cueLists": [
    { "id": "e4a9…", "name": "Liste principale", "children": ["11aa…", "22bb…"] }
  ],

  "cues": [
    {
      "id": "11aa…", "number": "1", "name": "Ouverture", "type": "group",
      "color": "none", "description": "", "notes": "Attendre le noir salle",
      "enabled": true, "preWait": 0, "postWait": 0,      // durées en microsecondes (entiers)
      "continueMode": "none",
      "children": ["33cc…"],                 // enfants (types conteneurs)
      "params": { "mode": "parallel", "loop": { "count": 1 } }
    },
    {
      "id": "33cc…", "number": "1.1", "name": "Ambiance forêt", "type": "audio",
      "enabled": true, "preWait": 500000, "postWait": 0, "continueMode": "none",
      "media": {
        "path": "media/foret.wav",          // relatif au dossier du fichier projet, séparateur '/'
        "size": 52428800, "modified": "2026-11-02T10:00:00.000Z" // facultatifs : aide à la reliaison
      },                                     // hors du dossier : chemin absolu et "absolute": true
      "params": { "output": "a7e0…", "level": -6.0, "loops": 0, "in": 0,  // sortie par identifiant (format 3)
                  "routing": [ { "from": 1, "to": 2, "gain": -6.0 } ] }  // matrice : canal source → canal de la
                                             // sortie (à partir de 1), −60 … +6 dB ; absente : direct
    },
    {
      "id": "22bb…", "number": "2", "name": "Coupe ambiance", "type": "stop",
      "targets": ["33cc…"],                  // toujours des id, jamais des numéros
      "enabled": true, "preWait": 0, "postWait": 0, "continueMode": "none",
      "params": { "fadeOut": 2000000 }
    }
  ]
}
```

### 5.3 Règles
- **Versionnage** : `formatVersion` entier, **3 depuis la phase 3, étape 6c** (2 depuis l'étape 7). Une migration `vN → vN+1` est appliquée en mémoire à l'ouverture.
  - **1 → 2** : le fichier d'une cue Audio passe de `params.file` (absolu) à la référence de média `media` de la cue (relative au dossier du projet si le média s'y trouve).
  - **2 → 3** : chaque nom de sortie d'une cue Audio (`params.output`, « Principale » par défaut) devient une sortie logique de 2 canaux dans `audioOutputs` (« Principale » toujours présente, en premier, comme dans un projet neuf), et la cue la vise par identifiant. Matrice vide (direct).
  - L'original n'est jamais écrasé sans « Enregistrer » explicite. Au premier enregistrement migré au même endroit, une copie `<fichier>.v<N>.bak` (N : version lue) est faite d'abord, et n'est jamais écrasée ensuite (`backupBeforeMigratedSave`, réalisée à l'étape 7).
  - Fragments du presse-papiers : même version que le projet ; ils emportent les sorties qu'utilisent leurs cues. Au collage (`InsertFragmentCommand`), une sortie de même identifiant est gardée, sinon une sortie de même nom (casse confondue) la remplace, sinon elle est ajoutée au projet, dans la même étape d'annulation.
  - Un format plus récent que celui du logiciel est refusé, sans modifier le fichier.
- **Chemins** : relatifs au dossier du projet quand le média est sous ce dossier, sinon absolus avec un indicateur `"absolute": true`. Séparateur `/` dans le fichier, conversion par la plateforme. Média introuvable : la cue est marquée « média manquant » et l'outil de reliaison cherche par nom, taille et date.
- **Projet / machine** : le projet ne contient **aucun** identifiant de périphérique physique. Les préférences de la machine (`audioPatch`) associent `audioOutputs[].id` à un périphérique et ses canaux ; `videoSurfaces[].id` le sera à un ou plusieurs écrans (phase 4). Sur une nouvelle machine, les sorties non associées sont signalées « non reliées » (message à l'ouverture, jamais masqué). **Aucun repli** : depuis la 6c.2, le moteur audio refuse une cue sans sortie ou dont la sortie n'est pas reliée (« rien n'a été joué »), au lieu de la jouer sur la première sortie du patch.
- **Écriture atomique** : écriture complète dans un fichier temporaire du même dossier (`QSaveFile`), vidage, `fsync`, renommage atomique, puis `fsync` du dossier. Vérifié en phase 1 avec `strace` (Qt 6.12, Linux) : `QSaveFile` écrit dans un fichier anonyme (`O_TMPFILE`), appelle `fdatasync`, puis `linkat`/`rename` vers la cible ; Cueba - Libre ajoute un `fsync` explicite avant la validation et un `fsync` du dossier après. Windows/macOS : non vérifié. Rotation des sauvegardes (N dernières dans `backups/`).
- **Regrouper pour l'export** (phase 3, étape 7b ; cahier §10, « paquet de projet ») : `project/ProjectBundle`.
  - Paquet : `<nom>/<nom>.cueba`, `Rapport de regroupement.txt`, `medias/Sons|Vidéos|Images|Autres/` (créés seulement quand utiles), selon le genre reconnu par le contenu (bibliothèque multimédia), à défaut celui que lit le type de la cue. Le projet est écrit par `serializeProject` avec une table `MediaRemap` (chemin d'origine → place dans le paquet) : tous les chemins sont relatifs, y compris ceux des introuvables, qui pointent à leur place attendue. Rien ne vient des préférences de la machine (mot de passe, patch audio) ; aucun chemin de la machine n'est écrit (testé).
  - Noms : un fichier utilisé par plusieurs cues est copié une fois ; homonymes et noms qui ne diffèrent que par la casse reçoivent « (2) », « (3) » (casse toujours confondue, pour rester valable sur FAT, exFAT, NTFS et macOS). Destination FAT32, exFAT ou NTFS (type relevé par `QStorageInfo`) : caractères et noms réservés de Windows remplacés ; FAT32 : un fichier de plus de 4 Go bloque, avant toute copie.
  - `planBundle` est rapide et ne copie rien (noms, contrôles, espace libre) ; `runBundle` copie dans le fil de l'appelant. Chaque fichier : lecture unique de la source avec calcul du SHA-256, écriture, `fsync`, demande d'oubli des pages (`posix_fadvise`), relecture et comparaison (K28). Le tout dans un dossier de travail `<nom>.regroupement-inacheve-XXXXXX` du **même dossier parent** (même disque), renommé à la fin ; annulation ou erreur : le dossier de travail est supprimé, rien ne reste.
  - Ce n'est pas une modification du projet : pas de commande, rien à annuler. L'interface (`MainWindowBundle.cpp`) refuse hors du Mode Édition dans la logique, examine les médias par la bibliothèque multimédia, montre le résumé, puis lance la copie dans un `std::thread` ; progression et fin reviennent par le relais de la fenêtre. Priorité basse (nice 10 et classe disque « best effort » 7) dès que des cues jouent ou que le spectacle commence.
- **Sauvegarde auto / récupération** : fichier `.<nom>.cueba.autosave` écrit périodiquement (même procédure atomique) par le thread d'E/S, et proposé à l'ouverture s'il est plus récent.

---

## 6. Interfaces abstraites des moteurs (`cueba_media_api`)

Principe : le moteur de cues et l'interface ne manipulent que des **handles** d'instances de lecture. Le panneau de transport déporté (section 28) s'abonne au **registre des instances réelles** et agit sur elles par leur identifiant. Il n'existe pas de copie d'état côté interface : seulement des instantanés en lecture, publiés par le moteur.

**État (phase 1, étape 7)** : les en-têtes existent dans `src/media_api/` (cible CMake `INTERFACE` `cueba_media_api`, dépendance : `cueba_core` seulement). **Aucune implémentation** : elles arrivent en phase 3 (audio) et 4 (vidéo, écrans). Les signatures sont provisoires jusque-là. Écarts par rapport à l'esquisse ci-dessous :
- `MediaSource { absolutePath }` remplace `MediaRef`, et `PlaybackLoop` remplace `LoopConfig`, pour que `media_api` ne dépende pas de `cueba_model`. La conversion depuis le modèle se fera dans les exécuteurs de cues.
- `IAudioBackend` et `IRealtimeRenderer` ne sont pas dans `media_api` : ce sont des détails internes de `cueba_audio` (seul endroit qui change si l'on remplace miniaudio).
- `preview()` devient `openPreview(SurfaceId) -> PreviewId` et `closePreview()`. `openOutput()` reçoit `allowControlScreen` (refus par défaut de l'écran de régie).
- `Transform` et `Geometry` sont nommés `OutputTransform` et `Placement`, avec un contenu minimal à figer en phase 4.
- `cueba_engine` ne lie pas encore `cueba_media_api` (aucun type média exécutable en phase 1).

### 6.1 Instance de lecture (commune audio / vidéo)
```cpp
enum class PlaybackState { Unloaded, Loading, Ready, Running, Paused, Fading, Stopping, Stopped, Error };
using InstanceId = std::uint64_t;            // unique pour la durée de la session

struct PlaybackSnapshot {                    // copie de lecture, publiée à fréquence bornée (~30 Hz)
    InstanceId id; CueId cue; PlaybackState state;
    MediaTime position;                      // position réellement jouée dans la passe en cours (début de zone = 0)
    std::optional<MediaTime> duration;       // vide tant que le média n'a pas été réellement sondé
    double levelDb; int loopIndex;           // passe réellement jouée (0 = première)
    std::optional<Error> error;
};

class IPlaybackInstance {
public:
    virtual InstanceId id() const = 0;
    virtual Result<void> load() = 0;                       // préchargement (décodeur ouvert, tampons remplis)
    virtual Result<void> start(ClockTime at) = 0;          // démarrage à un instant d'horloge donné
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void stop(StopMode, Duration fade = {}) = 0;
    virtual Result<void> seek(MediaTime) = 0;
    virtual void setLevel(double db, Duration ramp = {}) = 0;
    virtual void setLoop(LoopConfig) = 0;
    virtual PlaybackSnapshot snapshot() const = 0;          // sans verrou bloquant (double tampon atomique)
};

class IPlaybackRegistry {                    // utilisé par le moteur et par le transport déporté
public:
    virtual std::vector<PlaybackSnapshot> active() const = 0;
    virtual IPlaybackInstance* find(InstanceId) = 0;
    virtual Subscription subscribe(std::function<void(const PlaybackEvent&)>) = 0; // événements livrés sur le thread du moteur
};
```

### 6.2 Audio
```cpp
struct AudioDeviceInfo {
    QString persistentId;      // identifiant fourni par le backend (stable autant que le backend le permet)
    QString name; QString backend;   // "jack", "alsa", "pulseaudio", "wasapi", "coreaudio"
    int maxOutputChannels; int maxInputChannels;
    std::vector<int> sampleRates; std::vector<QString> channelNames; // si disponibles
    bool connected; bool isDefault;
};
struct AudioDeviceConfig { QString persistentId; int sampleRate; int bufferFrames; int outputChannels; };

class IAudioBackend {          // enveloppe miniaudio ou RtAudio ; seul fichier à changer si on change de bibliothèque
public:
    virtual std::vector<AudioDeviceInfo> enumerate() = 0;   // toujours issu du système, jamais codé en dur
    virtual Result<DeviceHandle> open(const AudioDeviceConfig&, IRealtimeRenderer*) = 0;
    virtual void close(DeviceHandle) = 0;
    virtual Subscription onDeviceChange(std::function<void(const DeviceEvent&)>) = 0;
};

class IAudioEngine {
public:
    virtual std::vector<AudioDeviceInfo> devices() const = 0;
    virtual Result<void> applyPatch(const AudioPatch&) = 0; // sorties logiques → périphériques/canaux physiques
    virtual Result<std::unique_ptr<IPlaybackInstance>> createInstance(const AudioSourceSpec&) = 0;
    virtual void setMasterLevel(double db) = 0;
    virtual void panic(Duration fade) = 0;                 // coupe toutes les instances audio
    virtual AudioDiagnostics diagnostics() const = 0;      // xruns, latence annoncée, taux, buffer par périphérique
};
struct AudioSourceSpec { MediaRef media; MediaTime in, out; LoopConfig loop;
                         RoutingMatrix routing;          // canaux source × canaux des sorties logiques (gains)
                         double levelDb; };
```
Chaque périphérique ouvert a sa propre horloge matérielle. **Aucune synchronisation à l'échantillon près entre périphériques n'est supposée** (§10, risque R3).

### 6.3 Vidéo
```cpp
struct VideoSourceSpec {
    MediaRef media; MediaTime in, out; LoopConfig loop;
    SurfaceId surface; int layer; double opacity; Geometry geometry; // placement dans la surface
    std::optional<AudioSourceSpec> audio;  // audio d'une cue AV, joué par IAudioEngine
};
class IVideoEngine {
public:
    virtual Result<std::unique_ptr<IPlaybackInstance>> createInstance(const VideoSourceSpec&) = 0;
    virtual void panic(Duration fade) = 0;
    virtual VideoDiagnostics diagnostics() const = 0;  // images perdues, retard de décodage, par instance
};
```
Horloge : chaque instance vidéo suit une `IMediaClock`. Pour une cue AV, l'horloge maîtresse est la position audio réellement jouée sur le périphérique de sortie ; sinon, l'horloge monotone du système. Le rendu choisit à chaque synchronisation verticale l'image dont le PTS correspond à l'horloge. Il ne décide jamais du rythme lui-même.

### 6.4 Écrans, surfaces, sorties
```cpp
struct ScreenInfo {
    QString persistentId;      // dérivé de l'EDID (fabricant, modèle, numéro de série) + connecteur
    QString systemName;        // « DP-4 »
    QString customName;        // nom donné par l'opérateur (configuration machine)
    QRect geometry; std::optional<double> refreshHz;
    bool connected; bool hostsControlUi;
};
struct OutputConfig {          // une sortie = une surface affichée sur un écran
    QString screenId; SurfaceId surface;
    Transform transform;       // échelle, recadrage, rotation, position, correction d'aspect
    QSize resolution;          // résolution de rendu propre à la sortie
};
class IDisplayManager {
public:
    virtual std::vector<ScreenInfo> screens() const = 0;          // issu de QScreen/QGuiApplication, jamais codé en dur
    virtual Subscription onScreensChanged(std::function<void()>) = 0;
    virtual Result<void> configureSurface(const SurfaceConfig&) = 0;
    virtual Result<OutputId> openOutput(const OutputConfig&) = 0;  // fenêtre plein écran sur l'écran choisi
    virtual void closeOutput(OutputId) = 0;                        // fermeture sûre, sans interrompre la lecture
    virtual Result<void> reopenOutput(OutputId) = 0;
    virtual PreviewHandle preview(SurfaceId) = 0;                  // rendu séparé, jamais la sortie réelle
    virtual void setRehearsal(bool) = 0;                           // en Répétition, sorties réelles inactives
};
```
- Nombre de surfaces et de sorties **non borné** (conteneurs dynamiques). Une surface peut alimenter plusieurs sorties (duplication).
- **Protection** : refus d'ouvrir une sortie sur l'écran qui porte l'interface de régie, sauf confirmation explicite. Les fenêtres de régie ne sont jamais déplacées vers un écran affecté à une sortie.
- Mapping avancé (fusion des bords, correction géométrique) : extensions branchées sur `Transform`, hors du chemin de lecture de base.

---

## 7. Couche de commandes et verrouillage du Mode Spectacle

> **Écart de la phase 1 par rapport à l'esquisse ci-dessous** : `ICommand` ne représente que les **modifications** du projet, et il n'y a pas de `CommandKind`. GO, STOP et les autres opérations d'exploitation sont appelés directement sur le moteur (`CueEngine`), qui ne modifie jamais le projet. Le verrou porte sur `CommandDispatcher::execute/undo/redo/replaceProject`. **Le Mode Répétition autorise l'édition** (hypothèse à valider). Implémentation : `src/commands/`.

```cpp
enum class CommandKind {
    Edit,        // structure, propriétés, routage, matériel → annulable, interdit en Spectacle
    Operation,   // GO, STOP, PAUSE, RESUME, PANIC, transport, niveaux en direct, Cue Cart → jamais dans la pile
    ModeChange   // changement de mode → jamais dans la pile
};
class ICommand {
public:
    virtual CommandKind kind() const = 0;
    virtual QString text() const = 0;                          // « Renommer la cue 3 » (fr), pour le menu Annuler
    virtual Result<void> apply(ModelMutator&) = 0;
    virtual void revert(ModelMutator&) = 0;
    virtual bool mergeWith(const ICommand&) { return false; }  // ex. glissement continu d'un fader en Édition
};
class CommandDispatcher {
public:
    Result<void> execute(std::unique_ptr<ICommand>);   // SEUL point d'entrée de modification
    Result<void> undo();  Result<void> redo();
    void setMode(AppMode);                             // Edit, Show, Rehearsal
};
```
**Verrouillage dans la logique, pas dans l'interface** :
1. `Project` n'expose publiquement que des accesseurs `const`. Les mutations passent par `ModelMutator`, que seul `CommandDispatcher` peut construire (constructeur privé, classe amie). Un menu, un raccourci, un message OSC ou un script ne peut donc **pas** modifier le projet sans passer par `execute()`.
2. `execute()` refuse toute commande `Edit` quand le mode vaut `Show` (`Error::LockedInShowMode`, message en français, journalisé), **quelle que soit l'origine** : interface, MIDI, OSC.
3. `undo()` / `redo()` sont également refusés en Spectacle, puisqu'ils modifient la structure.
4. Les commandes `Operation` passent toujours. Les niveaux modifiés en direct sont des **surcharges d'exécution** (moteur), pas des modifications du projet.
5. `setMode()` ne touche jamais aux instances en cours. Quitter le Spectacle avec des médias actifs ne les arrête pas. Arrêter un média lors d'un changement de mode exige une commande `Operation` séparée, confirmée par l'opérateur.
6. Le mode `Rehearsal` est transmis au moteur, au gestionnaire d'écrans (`setRehearsal`) et à la porte de sortie de `cueba_control` (MIDI/OSC/DMX sortants coupés). Le verrou est donc appliqué **dans ces modules**.

Tests associés (phase 1-2) : chaque commande `Edit` est rejetée en Spectacle, l'état du modèle est identique avant et après la tentative, `apply` puis `revert` restitue un modèle égal (comparaison de la sérialisation JSON).

**Interface des modes (phase 2, étape 5)** :
- **Bascule** : menu Mode, « Passer en Mode Spectacle » / « Revenir en Mode Édition ». Le retour demande le mot de passe s'il est défini (préférences, empreinte salée, voir `cueba_settings`). Aucune cue n'est arrêtée par la bascule.
- **En Spectacle** :
  - les actions d'édition sont grisées et l'édition directe dans la liste est désactivée ;
  - un éditeur ouvert est fermé sans valider ;
  - bandeau « MODE SPECTACLE », cadre orange foncé, titre « [SPECTACLE] ».
- **Le refus reste celui du dispatcher.** Les tests réactivent de force chaque action d'édition et la déclenchent, appellent le modèle et les opérations publiques, et tapent les raccourcis. Le projet reste identique octet pour octet (`tst_mainwindow::showModeLocksEveryEditingPath`).
- Les gardes de l'interface (`refuseInShowMode`) évitent seulement d'ouvrir une boîte de dialogue inutile. Enregistrer reste possible, puisque cela ne modifie pas le projet.
- Le menu contextuel, le couper/coller, dupliquer, regrouper, dissocier, renuméroter et les couleurs sont couverts par ce test depuis l'étape 7 ; l'inspecteur est couvert depuis l'étape 8 (`tst_inspector::showModeIsReadOnlyAndLocked`) ; le glisser-déposer depuis l'étape 9 (vue en `NoDragDrop`, drapeaux sans glisser ni dépôt, `dropMimeData` et `dropCues` forcés en déplacement, en copie et avec des fichiers).
- **Inspecteur** (étape 8) : `Inspector` suit la cue courante et le signal `projectChanged` du dispatcher. Les champs passent par les fabriques `edit::*` (les notes sont validées après 500 ms sans frappe, en une seule étape d'annulation). Les sections propres aux types sont fournies par `InspectorSectionRegistry` : un nouveau type ajoute sa section sans modifier l'inspecteur (test avec un type défini dans le test).
- **Glisser-déposer** (étape 9) :
  - `CueTreeModel` produit le paquet glissé : le fragment (format du presse-papiers) et un en-tête `application/x-cueba-libre-drag`, avec le jeton de la fenêtre et les UUID glissés.
  - Le modèle ne modifie rien. `dropMimeData` traduit la position en conteneur et en repère `before`, puis émet `dropRequested`. `MainWindow::dropCues` exécute alors une seule commande :
    - `edit::move` pour un déplacement venu de la même fenêtre (UUID conservés) ;
    - `edit::paste` pour une copie (Ctrl) ou un paquet venu d'une autre instance (nouveaux UUID) ;
    - `edit::createFromFiles` pour des fichiers.
  - `removeRows` n'est pas implémenté : la suppression que Qt tente après un déplacement est sans effet (testé).
  - Seuls les listes et les groupes acceptent un dépôt « sur » leur ligne.
  - Un groupe glissé vers lui-même ou l'un de ses descendants est refusé dès le survol (curseur interdit), puis par `edit::move`.
  - **Position avec un filtre actif** : la cue est posée juste avant la cue *visible* suivante (donc après les cues masquées qui la précèdent). S'il n'y a pas de cue visible suivante, elle est posée à la fin du conteneur, après les cues masquées. C'est la traduction faite par `QSortFilterProxyModel`, testée dans `tst_mainwindow::dragDropWithActiveFilter`.
  - **Sélection et tête de lecture** : comme pour Coller, les cues déposées sont sélectionnées et la première devient la cue courante, donc la tête de lecture. Une cue déposée masquée par le filtre n'est pas sélectionnée, et la tête de lecture n'est pas modifiée.
  - **Remarque d'enchaînement** : `edit::move` signale une cue en Auto-Continue ou Auto-Follow qui entre dans un groupe parallèle (son enchaînement y est ignoré, R7) ou qui en sort.
  - **Fichiers** : `ICueType::acceptsMediaFile(path)` (faux par défaut) et `assignMediaFile(cue, path)`, avec `CueTypeRegistry::typeForFile`. Aucun type intégré n'accepte de fichier : tout dépôt de fichiers est refusé avec un message en français, jusqu'aux types Audio et Vidéo de la phase 3. **La signature pourra évoluer en phase 3** pour sonder le contenu du fichier et pas seulement son nom (un `.mp4` peut ne contenir que de l'audio). `FileDropLayout` (cues indépendantes, groupe séquentiel, groupe parallèle) est prêt et testé avec un type défini dans le test. La boîte de choix sera affichée en phase 3, quand elle aura une action réelle.
- **Filtre** (étape 7) : `CueFilterProxy` (`QSortFilterProxyModel` récursif) entre le modèle et la vue. Il n'agit que sur l'affichage. La tête de lecture reste celle du moteur : après un GO, la sélection suit la tête de lecture sans la lui renvoyer, et elle est vidée si la cue suivante est masquée.

---

**Opérations de liste (phase 2, étape 3)**, dans `src/commands/ListCommands.h`. Chacune est une seule étape d'annulation :
- `CompositeCommand` : suite de commandes, défaite en cas d'échec d'une étape.
- `MoveCuesCommand` : déplacement de plusieurs cues avant une cue repère, positions calculées à l'application.
- `InsertFragmentCommand` (coller, dupliquer) et `RenumberCuesCommand` (unicité vérifiée avant toute modification, deux passes).
- Fabriques `edit::paste/duplicate/group/ungroup/move/renumber/colorMany/enabledMany/createFromFiles`. Elles renvoient la commande, les cues à sélectionner et des remarques pour l'opérateur.
- **Fragment** (`model/Fragment.h`, sérialisé par `cueba_project`) : sous-arbres de cues au format `cueba-libre-cues` v1, avec la même écriture des cues que le projet.
- **Collage** : nouveaux UUID ; cibles internes remappées ; cibles externes absentes du projet retirées et signalées ; numéro déjà pris remplacé par le prochain numéro entier libre (`nextFreeNumber`).
- **Regrouper** : le groupe prend la place de la première cue dans l'ordre d'affichage. **Dissocier** : les enfants prennent la place du groupe.

## 8. Modèle de threads

| Thread | Rôle | Règles |
|---|---|---|
| **UI** (thread principal Qt) | Widgets, saisie, affichage | Ne bloque jamais sur un moteur ; reçoit des instantanés ou événements en file ; ne décode rien |
| **Moteur de cues** (1, `QThread` + boucle d'événements) | Possède l'état d'exécution, le planificateur (horloge monotone `steady_clock`), les exécuteurs | Reçoit les commandes `Operation` en file ; programme les démarrages à un instant d'horloge (`start(at)`) |
| **Audio temps réel** (1 par périphérique ouvert, créé par le backend) | Mixage, routage, gains, fondus, application des démarrages à la trame près **dans ce périphérique** | Aucune allocation, aucun accès disque, aucun verrou bloquant, aucun Qt ; communication par files SPSC sans verrou (commandes entrantes, événements sortants) ; tampons préalloués |
| **Décodage audio** (pool) | FFmpeg + swresample vers la fréquence du périphérique, remplissage de tampons circulaires d'avance | `Load` = remplissage préalable ; sous-alimentation comptée et signalée, jamais masquée |
| **Décodage vidéo** (1 par instance active) | Démultiplexage, décodage (matériel si fiable), file d'images horodatées | Gère les PTS manquants, la VFR, les images corrompues (journalisées) |
| **Rendu** (à déterminer : 1 par sortie ou 1 partagé, voir R2) | Composition des surfaces, swap synchronisé sur le vblank | Choisit l'image selon l'horloge ; n'impose aucun rythme au décodage |
| **E/S** (1) | Enregistrement, sauvegarde auto, sondage des médias, miniatures, journal asynchrone | Jamais appelé depuis le thread audio |
| **Regroupement pour l'export** (1, seulement pendant une copie, étape 7b) | `runBundle` : copie vérifiée des médias | Passe en priorité basse dès qu'une cue joue ; l'annulation est lue entre deux blocs de 1 Mio ; joint à la fin, à l'annulation ou à la fermeture |
| **Contrôle externe** | Callbacks RtMidi, sockets UDP (OSC, Art-Net, sACN) | Traduit les messages en commandes vers le dispatcher ou le moteur |

---

**État (phase 1, étape 9)** :
- `EngineHost` (`src/engine/EngineHost.h`) héberge le `CueEngine` dans un fil dédié (`cueba-engine`, priorité `TimeCriticalPriority`), avec `SteadyClock`. **Depuis le 2026-12-13 (K36), ce fil n'a pas de boucle d'événements Qt** : les opérations de l'interface entrent dans une file protégée par un verrou, et le fil attend soit cette file, soit la prochaine échéance du moteur, par une variable de condition (`std::condition_variable::wait_for`, arrondi au-dessus à la milliseconde, jamais en avance). Avant, un `QTimer` précis était livré par la file de messages du fil ; sous Windows, Qt peut alors différer la livraison jusqu'à son minuteur de secours (10 à 16 ms, vu dans `qeventdispatcher_win.cpp` de Qt 6.12), d'où les retards mesurés sur un vrai PC. Les opérations bloquantes (`sync`, `wakeupStats`, destruction) attendent leur tâche par `std::promise`. Les événements et l'état repartent vers l'interface par `QMetaObject::invokeMethod`, comme avant. Il mesure le retard de chaque réveil sur cette échéance (`EngineWakeupStats`) et en écrit le bilan au journal à sa destruction (K35, K36) ; chaque retard de 5 ms ou plus est aussi écrit sur le moment, au plus une ligne par seconde (`EngineWakeupStats::shouldDetail`).
- Toutes les opérations (GO, STOP, Tout arrêter, tête de lecture, nouveau projet) sont déposées dans la file Qt du thread moteur. Les événements et l'état (`EngineStatus` : tête de lecture, cues actives) reviennent par signaux, dans le thread de l'interface. Le gestionnaire d'événements du moteur ne fait que collecter : il ne rappelle jamais le moteur.
- Le moteur reçoit la copie immuable du projet (`CommandDispatcher::snapshot()`) après chaque commande. L'interface affiche la même copie partagée : une seule copie par modification.
- Mesures (Linux Mint 22, Release) : copie d'un projet de 5 000 cues **0,7 ms** de médiane (2,1 ms au pire). Modification d'une cue jusqu'à la liste reconstruite **7,7 ms** de médiane (35 ms en Debug). Fin d'une attente de 60 ms reçue par l'interface après **60,4 ms**.
- Raccourcis d'exploitation (Espace = GO, Échap = PANIC, F12 = Tout arrêter, Suppr) : ils ne s'appliquent **pas** quand le focus est dans un champ de saisie. Un filtre d'événements accepte `ShortcutOverride` pour les touches sans Ctrl/Alt/Méta, et la touche reste à la saisie. Depuis la correction de K18, il fait de même pour **tout** raccourci de portée « fenêtre » du catalogue (Dupliquer, Alt+flèches, réglages personnels…). Une telle touche que le champ n'utilise pas est aussi arrêtée pendant sa remontée vers les widgets parents, sinon la liste déplacerait sa sélection. La livraison au champ, qui passe d'abord par la fenêtre système, n'est jamais bloquée.
- **Raccourcis configurables** (phase 2, étape 10) : `ui/ShortcutCatalog` est une table pure (identifiant stable, libellé, catégorie, séquences par défaut, portée `Window` ou `Anywhere`, obligatoire ou non), testée sans fenêtre (`tst_shortcuts`). Les préférences n'enregistrent que les écarts aux valeurs par défaut, et gardent les identifiants inconnus (réglages d'une version future). `validateShortcuts` refuse les conflits (préfixes de séquences compris), une touche imprimable seule ou plusieurs accords en portée `Anywhere`, et un raccourci obligatoire vide (Tout arrêter partout, PANIC). `MainWindow::applyShortcuts` affecte les séquences aux actions et remplit la liste des raccourcis globaux à partir des entrées `Anywhere`. Un réglage enregistré invalide est remplacé par les valeurs par défaut, avec un message, sans réécrire le fichier.
- **Préférences** (phase 2, étape 10) : la boîte `ui/PreferencesDialog` modifie une copie et ne change rien elle-même. Sa validation appelle `MainWindow::applyPreferences`, qui refuse en Mode Spectacle, revérifie les raccourcis et vérifie le mot de passe actuel si le mot de passe change. Elle écrit d'abord le fichier, puis applique en mémoire : si l'écriture échoue (lecture seule, disque plein), rien ne change et le message en français est renvoyé. Le journal ne reçoit jamais le mot de passe, son empreinte ni le sel (testé). Ce ne sont pas des modifications du projet, elles ne passent donc pas par la couche de commandes ni par la pile d'annulation. `changeShowPassword` passe par le même chemin : il n'existe aucun chemin qui change le mot de passe sans le mot de passe actuel.
- **Raccourcis globaux** (phase 2, étape 2) : **Maj+Échap** (PANIC) et **Maj+F12** (Tout arrêter) agissent quel que soit le focus (jusqu'au 2026-12-13 : Maj+Échap = Tout arrêter, F12 = PANIC ; inversés après l'essai sur un vrai Mac, où F12 règle le volume sans Fn), y compris dans un champ de saisie ou une boîte de dialogue modale. Le filtre d'événements de l'application les traite avant tout widget, puisque les raccourcis d'action Qt sont bloqués par une fenêtre modale. Ils sont configurables depuis l'étape 10. Seule exception : quand le focus est dans un champ de saisie de raccourci (`QKeySequenceEdit`, boîte Préférences, Mode Édition seulement), la touche est enregistrée au lieu d'agir (K17).
- **PANIC** (`CueEngine::panic`) : arrêt immédiat de toutes les cues, puis retrait de **toutes** les tâches programmées (continuations, arrêts différés), sans traiter ce qui était dû. Tout arrêter, lui, arrête les cues. En phase 2, sans média, la différence se limite à ce retrait des tâches. À partir de la phase 3, PANIC appellera aussi `IAudioEngine::panic()` et `IVideoEngine::panic()`, et Tout arrêter suivra les fondus de chaque cue. PANIC est toujours disponible, même sans cue en cours.
- **Saisie protégée** : un champ que l'opérateur a modifié n'est jamais rechargé par un rafraîchissement de la liste (changement d'état d'une cue). Défaut de phase 1 trouvé et corrigé à l'étape 2 de la phase 2.

## 9. Stratégie de test

### 9.1 Automatisable (ctest, Qt Test, `QT_QPA_PLATFORM=offscreen`)
- Modèle : création, UUID uniques et stables, validation et comparaison des numéros, arbre des groupes, détection de cycles et de références invalides.
- Commandes : `apply`/`revert` symétriques pour chaque commande, rejet en Spectacle, fusion, limites de la pile.
- Projet : aller-retour JSON exact, migrations, refus des versions futures, conservation des types inconnus, écriture atomique (interruption simulée en tuant un processus enfant pendant l'écriture), chemins relatifs.
- Moteur et planificateur : séquences GO/STOP, groupes séquentiels/parallèles imbriqués, boucles, pré/post-attente. Tests pilotés par une **horloge injectée** (`IClock`) et un `IAudioEngine` de test. C'est une doublure de test **limitée aux tests**, jamais présentée comme un périphérique dans l'application.
- Décodage : fichiers de test **générés pendant les tests** (sinus de fréquence connue, vidéo avec compteur d'images et horodatage), avec vérification de la durée réelle, du nombre d'échantillons, des PTS, de la VFR, et de la dérive A/V calculée sur l'horloge.
- Mixage hors temps réel : rendu de l'audio dans un tampon mémoire et comparaison numérique (gains, fondus, routage).

### 9.2 À vérifier par l'utilisateur sur matériel réel (procédures écrites dans `TESTING.md` à chaque phase)
- Sortie audio réelle sur chaque carte (HDMI NVIDIA/AMD, USB Razer, ALC897), xruns sous charge, débranchement/rebranchement USB.
- Plusieurs cartes simultanées et **mesure de dérive** entre cartes indépendantes (enregistrement de clics sur une durée longue).
- Sorties vidéo plein écran sur les 3 écrans, affectation indépendante, duplication, débranchement d'un écran, non-apparition de l'interface sur une projection.
- Synchronisation A/V perçue (claquette de synchronisation), fluidité à 60 Hz et 240 Hz (DP-4).
- MIDI, OSC, Art-Net/sACN avec un matériel réel.
- Windows, macOS : **non disponibles ici**. Rien ne sera déclaré « testé » sur ces plateformes sans exécution réelle.

---

## 10. Contraintes propres aux plateformes
- **Linux** : PipeWire (via ses couches ALSA, Pulse et JACK), X11 aujourd'hui. Wayland restreint le placement des fenêtres sur un écran précis et le contrôle du plein écran par l'application, ce qui pose un risque pour les sorties vidéo (R4).
- **Windows** : WASAPI (miniaudio et RtAudio). ASIO non prévu (licence du SDK Steinberg à évaluer avant toute décision).
- **macOS** : CoreAudio ; OpenGL déprécié par Apple (toujours présent, mais risque à long terme, R6).

## 11. Risques techniques (par gravité)
| # | Gravité | Risque | Atténuation |
|---|---|---|---|
| R1 | **Critique** | FFmpeg système GPL : toute redistribution en l'état violerait la politique LGPL | Compilation LGPL dédiée, vérification `*_license()` au démarrage |
| R2 | **Élevé** | Moteur vidéo maison : synchronisation A/V, VFR, décodage matériel, vsync multi-fenêtres avec le pilote NVIDIA sous X11 (une fenêtre bloquée en swap peut ralentir les autres sur un même thread) | Prototype de rendu sur 3 écrans au début de la phase 4, tests de dérive automatisés |
| R3 | **Élevé** | Plusieurs cartes son = horloges indépendantes ; dérive inévitable sans horloge commune | Compensation par rééchantillonnage adaptatif à évaluer, mesure réelle, documentation des limites ; jamais de promesse « à l'échantillon près » |
| R4 | Moyen | Wayland : placement des fenêtres de sortie | Développer et tester sous X11, signaler la limite, évaluer en phase 9 |
| R5 | Moyen | Aucune bibliothèque audio retenue n'a de backend PipeWire natif | JACK via `pipewire-jack` ; prototype de la phase 3 |
| R6 | Moyen | OpenGL déprécié sur macOS | Rendu isolé derrière `cueba_render` ; RHI de Qt ou autre API à réévaluer si besoin |
| R7 | Moyen | Brevets des codecs (H.264, HEVC, AAC…) | Avis juridique avant distribution publique |
| R8 | Faible | Qt installé hors apt (installateur), donc chemin propre à chaque machine | `CMAKE_PREFIX_PATH` documenté ; aucun chemin codé en dur |
| R10 | Moyen | Repli libmpv : l'audio des cues audiovisuelles contournerait notre routage | N'arrive qu'en cas d'échec du prototype vidéo ; à traiter à ce moment-là |
| R9 | Faible | Callback temps réel violé par inadvertance (allocation cachée) | Revue, file SPSC préallouée, test sous `-fsanitize=realtime` si disponible dans le compilateur retenu (à vérifier) |
