# Changelog — Cueba - Libre

## [Non publié] — 0.3.1 (en préparation : correction K36, puis retours des essais Mac)
### Ajouté
- Un fichier déposé n'importe où dans la fenêtre (et pas seulement sur la liste) s'ajoute à la fin de la liste courante (demande de l'essai sur un vrai Mac).
- L'inspecteur signale qu'une cue en cours ne prend ses changements qu'à son prochain départ (K44, décision de l'auteur).
- **Enchaînements** : colonne « Départ » dans la liste (« ⇉ pendant 1 », « ↳ après 2 ») ; dans l'inspecteur, « Départ de cette cue » règle l'enchaînement depuis la cue suivante, et « Après cette cue » depuis la précédente ; libellés en clair à la place d'Auto-Continue et Auto-Follow (décision de l'auteur). Nouveau `model/Continuation` : la règle du moteur lue sur le projet.
- Boutons « Pause cible » et « Tout en pause » dans le panneau du haut, qui basculent en « Reprendre la cible » et « Tout reprendre » (demande de l'auteur).
- **PANIC en fondu** : le premier appui arrête toutes les cues et baisse le son pendant la durée réglée dans les Préférences (1 s par défaut) ; un second appui pendant le fondu coupe tout. Clé facultative `panicFadeMs` des préférences. Un STOP qui suit un fondu en cours ne le relance plus et ne le coupe plus (décision de l'auteur après l'essai sur un vrai Mac).
- Fichier › Fichiers récents, et derniers dossiers retenus (projets ; fichiers audio choisis par « Choisir… »), dans les préférences de la machine : clés facultatives `recentProjects` et `lastFolders`, sans changement de version du fichier de préférences (demande de l'essai sur un vrai Mac).

### Ajouté (version B de la préversion 3 seulement, expérimental)
- **Synchronisation entre plusieurs cartes son** (K49, demande de l'auteur) : un GO fait partir les cues de toutes les cartes au même instant d'écoute, en tenant compte du retard annoncé par le système pour chaque carte, plus une correction réglable par carte (fenêtre Périphériques, colonne « Correction du retard », clé facultative `latencyCorrections` des préférences). Pendant la lecture, la dérive des horloges est corrigée en continu par un très léger rééchantillonnage. Le journal donne les retards utilisés, la vitesse de chaque carte et l'écart restant de chaque cue. Vérifié sur cartes simulées et sur deux vraies cartes sous PipeWire (sans son) ; pas encore mesuré par enregistrement.
- Fenêtre Périphériques (version B) : Entrée dans la case « Correction du retard » valide la case sans actionner « Ajouter une sortie » (une sortie s'ajoutait au projet, essai de l'auteur) ; la correction est appliquée à la fin de la saisie ou après une pause des flèches, et non plus à chaque pas de 0,1 ms.
- Synchronisation entre cartes (version B) : seules les cartes reliées par le patch actuel comptent pour le départ commun. Une carte qui n'est plus dans le patch reste ouverte, mais ne retarde plus chaque GO (Mac réel : 0,22 s d'attente sur une seule carte jouée, après déplacement de la sortie vers un casque Bluetooth).

### Modifié
- Raccourcis (essai sur un vrai Mac, où F12 règle le volume sans Fn) : **Échap = PANIC** hors saisie et **Maj+Échap = PANIC** partout ; **F12 = Tout arrêter** hors saisie et **Maj+F12** partout. Dans un champ de saisie, Échap annule seulement la saisie. Les raccourcis déjà personnalisés dans les Préférences sont gardés.

### Corrigé
- Fichiers lâchés **sur une cue** de la liste (essai sur un vrai Mac) : refusés, seule la fine bande entre deux lignes acceptait le dépôt. Ils vont désormais juste après cette cue ; sur un groupe, dans le groupe, comme avant.
- Fichiers glissés dans la **zone vide** de la liste (Linux réel) : le curseur montrait l'interdiction et le dépôt n'arrivait jamais, Qt refusant le survol d'une racine qui ne se déclare pas « déposable ». La correction de la préversion 3 n'avait été vérifiée qu'en appelant le modèle ; l'essai simule maintenant un vrai glisser (survol puis dépôt) sur la vue.
- Plantage quand une sortie disparaît pendant la lecture (K50, Mac réel : casque Bluetooth éteint). Le système pouvait continuer d'appeler le rendu d'une sortie déclarée arrêtée, après que le moteur avait libéré les cues qui y jouaient. La sortie perdue est maintenant fermée avant toute libération.
- Windows : réveils du moteur de cues en retard de 5 à 27 ms (K36). Le fil du moteur n'a plus de boucle d'événements Qt. Il attend ses opérations ou sa prochaine échéance directement auprès du système, sans passer par la file de messages de Windows, où Qt pouvait différer la livraison du minuteur. Sous Linux : retard maximal 1,05 ms sur 200 échéances, pendant que l'interface dépose une opération par milliseconde (`manyWakeupsStayPunctualWhileOperationsArrive`). Pas encore vérifié sur un vrai Windows.
- TSan : `tst_enginehost` passe sans aucun rapport (203 auparavant, K29).
- Le fondu de sortie d'une cue Audio s'entend aussi à sa fin naturelle : fin du fichier ou de la zone raccourcie, à la dernière passe (K46, trouvé lors de l'essai sur un vrai Mac). Jusqu'ici, il ne servait qu'au STOP.
- Deux cues lancées ensemble pouvaient partir à quelques millisecondes d'écart (K47, essai sur un vrai Mac). Tout ce qu'un GO lance (la cue, le contenu de ses groupes, la chaîne d'enchaînements, 8 cues au plus) est maintenant préchargé. Surtout, les ordres d'une même action (GO, Tout en pause, Tout reprendre, enchaînements au même instant) sont appliqués d'un bloc par la sortie : sur une même sortie, deux cues lancées ensemble partent au même échantillon, même si la carte calcule un tampon entre leurs deux ordres.
- Windows : la case « Lancer Cueba - Libre » de la fin de l'installation ne lançait rien (chemin `bin\bin\cueba-libre.exe`, trouvé lors de l'essai sur un vrai Windows). La CI relit désormais ce chemin dans le script de l'installateur.
- Dépôt de fichiers « n'importe où » (essai sur un vrai Windows) : refusé dans la zone vide de la liste, sous les cues, et pris pour du texte par les champs de l'inspecteur. Les deux vont désormais à la fin de la liste courante. L'indication du champ « Fondu de sortie » mentionne la fin de la cue.
- Les toutes dernières trames d'un fichier pouvaient être perdues quand le décodage finissait avant qu'elles soient rendues (`SourceReader::finished()`).
- macOS : double-clic sur un projet `.cueba`, l'application s'ouvrait sans le projet (K43, essai sur un vrai Mac). L'événement d'ouverture est capté dès le démarrage et gardé jusqu'à ce que la fenêtre soit prête ; chaque demande est notée au journal.
- macOS : la police à chasse fixe des temps du panneau du haut est celle du système ; Qt cherchait au démarrage une famille « monospace » absente du Mac (60 à 90 ms perdues, vu dans les journaux du Mac).
- Préversion d'essai `essai-0.3.1-1` publiée (correction K36 seulement), pour un essai E3/E4 sous Windows.

## [0.3.0] — 2026-12-13 — Étape de portabilité (Linux, Windows, macOS)
Première version installable. Essayée sur un vrai Windows (E1 à E10) et sous Linux Mint 22 ; **jamais essayée sur un vrai Mac**. Problème connu sous Windows : K36.

### Ajouté (point 4 : paquets)
- Version **0.3.0**. Paquets fabriqués sur GitHub : `.deb` (Debian, Ubuntu, Linux Mint ; installé dans `/opt/cueba-libre` avec entrée de menu ; installation et désinstallation vérifiées sur GitHub), AppImage Linux, installateur Windows (NSIS), images disque macOS pour Mac Apple et Mac Intel (macOS 14.4 minimum pour les deux). FFmpeg LGPL et Qt embarquées en bibliothèques séparées, runtime Visual C++ à côté du `.exe`, signature ad hoc sous macOS. Chaque paquet est démarré une fois tel quel par la CI.
- Icône de l'auteur dans les fenêtres, le `.exe`, le paquet macOS et le lanceur Linux (`tools/make-icons.sh`).
- Licence du projet : **GPL-3.0-or-later** (`LICENSE`).
- Préversion d'essai `essai-0.3.0-1` publiée (les quatre paquets). Jamais essayée sur un vrai Windows ni un vrai Mac.
- Lancement manuel de la CI pour un seul système (`-f systeme=Windows`, etc.).

### Ajouté (point 5 : licences)
- Chaque paquet contient ses licences : `LISEZMOI.txt` (composants, accès aux sources, remplacement des bibliothèques), GPL-3.0 de Cueba - Libre, LGPL-3.0 et composants tiers de Qt (60 composants, liste tirée du SBOM de Qt), LGPL-2.1 de FFmpeg, ICU (Linux), miniaudio (Windows, macOS), runtime de l'AppImage (libfuse LGPL-2.1, musl, squashfuse, zstd, zlib, mimalloc).
- Archives source jointes à chaque version (`tools/make-source-archives.sh`, job « Sources » de la CI) : Cueba - Libre, FFmpeg 9.0.2, Qt 6.12.0 (qtbase, qtsvg, qtwayland), libfuse 3.15.0 et runtime de l'AppImage, vérifiées par SHA-256.
- Contrôle des licences de chaque paquet par la CI (`tools/check-package-licenses.py`) : fichiers présents, aucun module Qt non revu.

### Ajouté (point 6 : procédures d'essai)
- Procédures d'essai sur Windows et macOS (`docs/ESSAIS_WINDOWS_MACOS.md`, E1 à E10), à suivre sans aide, avec le tableau des résultats à renvoyer.
- Préversion d'essai `essai-0.3.0-2` publiée pour ces essais (commit `9433441`, passage de CI `48971332107` réussi sur les trois systèmes) : cinq paquets et archives source. Jamais essayée sur un vrai Windows ni un vrai Mac.
- Le moteur de cues mesure le retard de chacun de ses réveils sur l'échéance demandée et écrit un bilan au journal à la fermeture : nombre, retard moyen et maximal, réveils de 5 ms ou plus (critère D5 ; avertissement s'il y en a). Sert aux mesures de K35/K36 sur vraies machines (`tst_enginehost`).

### Corrigé (après l'essai sur un vrai Windows, 2026-12-12)
- Mesure « en retard » des sorties audio comparée à la vraie période du système (K40) : sous WASAPI, qui appelle par rafales d'environ 10 ms, la moitié des rendus passait pour « en retard » sans aucun défaut. Nouveau `IRenderer::setSystemPeriod`, donné par le backend miniaudio.
- Une sortie absente est désignée par son dernier nom connu, et non plus par l'identifiant du système, au journal comme dans le message d'échec des cues (K42). `AudioPatchEntry` porte ce nom.

### Ajouté (après l'essai sur un vrai Windows, 2026-12-12)
- Journal : chaque réveil du moteur de cues de 5 ms ou plus est écrit au moment où il se produit, au plus une ligne par seconde (K36) ; la réduction et le rétablissement de la fenêtre principale aussi, pour rapprocher les retards de cette cause possible.
- Journal : chaque sous-alimentation d'une voix est écrite au moment où elle se produit, avec le fichier et la sortie, au plus une ligne par seconde et par voix (K41, cause encore inconnue).
- Préversion d'essai `essai-0.3.0-3` publiée (commit `ad0f4e6`, passage de CI `49027440336` réussi sur les trois systèmes) : cinq paquets et archives source. Corrections pas encore essayées sur un vrai Windows.
- Essai E3/E4 sur un vrai Windows (2026-12-13) avec cette préversion : réussi. K40 vérifié corrigé, aucune sous-alimentation (K41) ; K36 toujours ouvert, la fenêtre réduite n'en est pas la cause.

### Corrigé (CI)
- macOS : la version minimale visée et annoncée était 13.0, alors que les binaires de Qt 6.12 exigent 14.4 sur processeur Apple comme sur Intel (84 avertissements de l'éditeur de liens sur Mac Apple ; aucun sur Intel, erreur trouvée en lisant les binaires du paquet). Minimum de 14.4 pour les deux ; nouveau contrôle `tools/check-macos-minimum.py` en CI : aucun binaire du paquet ne doit exiger plus que le minimum annoncé.
- macOS Intel : `brew install` ne met plus à jour les paquets déjà présents (échec de Homebrew sur la machine de GitHub).
- Vérification de l'association des `.cueba` sous Linux : `desktop-file-utils` installé sur la machine de GitHub (présent sur tout bureau Linux).
- Essai instable `seekDuringFadeInContinuesTheFade` sur la machine macOS de GitHub : noté (K39), cause non trouvée.

### Ajouté (point 4b : ouverture des projets par double-clic)
- Les paquets déclarent le type de fichier `.cueba` : `.deb` (type `application/x-cueba-libre`, icône de l'application), installateur Windows (registre, retiré à la désinstallation), macOS (type de document de l'application). `cueba-libre <projet.cueba>` ouvre le projet au lancement.
- Une seule copie de l'application par utilisateur : un projet ouvert depuis le gestionnaire de fichiers alors que Cueba - Libre tourne est remis à la copie ouverte (refusé en Mode Spectacle, sans rien arrêter ; confirmations habituelles sinon). Une copie qui ne répond pas n'est pas doublée : message, et rien ne démarre.
- Nouveau module Qt utilisé : Qt Network (canal local entre copies, aucune connexion réseau).

### Ajouté (point 2 : son sous Windows et macOS)
- `MiniaudioBackend` (miniaudio 0.11.26 : WASAPI, CoreAudio), branché dans l'application sous Windows et macOS. Même contrat que PipeWire : sorties réelles, aucune bascule vers une autre sortie, perte signalée en français, canal n = canal physique n sans remixage, rappel sans allocation ni verrou, MMCSS « Pro Audio ».
- `TimerResolution` (K36) : minuteurs de Windows à 1 ms pendant toute la vie de l'application.
- `tst_miniaudio` : backend et chaîne complète du moteur audio avec le périphérique « null » de miniaudio, dans une cible de test jamais liée à l'application. ASan et TSan sans rapport. **Aucun essai sur une vraie carte pour l'instant.**

### Ajouté (point 3 : compilation automatique)
- GitHub Actions (`.github/workflows/build.yml`), à la demande et aux versions : Linux, Windows (MSVC) et macOS ; FFmpeg LGPL compilée par `tools/build-ffmpeg.sh` sur les trois systèmes et mise en cache ; Qt Windows par `tools/ci/install-qt-windows.py` (dépôt officiel, empreintes vérifiées). Résultat : 0 avertissement, tests à 100 % sur les trois.
- Options CMake `CUEBA_BUILD_TOOLS` et `CUEBA_TEST_LOG_FILES`.

### Corrigé (point 3)
- Tri naturel des fichiers déposés faux en langue « C » (« 10 Final » avant « 2 Ouverture ») : `QCollator` y ignore le mode numérique. Remplacé par `naturalCompare`, identique sur tous les systèmes.
- 12 avertissements MSVC (masquages de variables, retours après `qFatal`, remplissage voulu signalé).

### Modifié (point 1 : isoler le code propre à Linux)
- Appels au système regroupés dans `core/FileSync` (forcer un fichier ou un dossier sur le disque, oublier le cache) et `core/ThreadPriority` (priorité basse d'un fil de fond) ; auparavant répétés dans `AtomicFile`, `ProjectBundle` et `MediaProbeService`. Comportement Linux inchangé (296 `fsync`/`fdatasync` vus par `strace` pendant `tst_project`).
- Blocage de la veille : un fichier par système (`SleepInhibitorLogind`, `SleepInhibitorWindows`, `SleepInhibitorMac`) derrière `createSystemSleepInhibitor()`. Sous Windows et macOS, l'extinction de l'écran est aussi bloquée en Mode Spectacle.
- CMake : PipeWire, DBus et les outils de mesure ne sont demandés que sous Linux ; options MSVC (`/utf-8`, `/permissive-`, `/W4`). Sous Windows et macOS, pas encore de son (backend miniaudio : point 2).
- Tests : passages propres à Unix ou à Linux protégés (`RLIMIT_FSIZE`, `/proc/self/maps`, logind, PipeWire).
- Vérifié sous Linux seulement : 30/30 en Debug, Release, ASan/UBSan, 0 avertissement ; logind réel (`tst_platform`) réussi. **Le code Windows et macOS n'a encore jamais été compilé.**

## [Non publié] — Phase 3 (terminée et validée le 2026-12-11, commencée le 2026-11-22)
### Fin de phase (étape 8)
- Mesures P3-10 : sauts sur le Razer sans trou (≤ 0,06 ms) ; 30 min sur deux cartes : 0 xrun, 1 appel en retard sur 374 861 (accepté) ; dérive entre cartes ≈ 1 ppm (~3,6 ms/h) sur le PC de développement.
- Constatés et documentés : K33 (fréquence réelle faussée les premières minutes), K34 (pertes de périodes dans la capture par monitor de PipeWire 1.0.5, aussi sans Cueba).
- P3-4 (veille) reportée sur la machine de spectacle ; N8b (vraie interface multicanal) reste ouvert.
- Recompilation complète : 0 avertissement, 30/30 en Debug, Release, ASan/UBSan ; TSan propre sur l'audio.

### Ajouté (étape 8.d : compteurs réels pour les mesures P2 et N11)
- Par sortie ouverte, mesurés sans allocation ni verrou dans le temps réel : appels de rendu, **appels en retard** (plus de 1,5 période après le précédent), **charge maximale** du rendu (durée / période), **sous-alimentations des voix** (décodage en retard), et **fréquence réellement consommée** (compteur de trames contre l'horloge monotone du système, depuis le premier rendu) ; la différence entre deux cartes donne leur dérive (N11). Une ligne « Mesures « … » » au journal par sortie, chaque minute.

### Corrigé (8.d)
- La colonne « Décrochages » de la fenêtre Périphériques affichait toujours **0** sans rien mesurer (aucun compteur derrière) : elle montre désormais les appels en retard et les sous-alimentations réels.

### Ajouté (étape 8.c : reliaison par carte physique, K31)
- Le backend PipeWire donne la **carte physique** de chaque sortie (`device.name` de la carte, par exemple `alsa_card.pci-0000_01_00.1`) ; elle est retenue dans le patch (clé facultative `card`, comme `deviceName` ; aucun changement de version des préférences).
- Quand le périphérique d'une sortie est absent et qu'un périphérique présent est **sur la même carte**, avec assez de canaux, la fenêtre Périphériques propose « Relier à « … » (même carte) » (cas réel : la HDMI NVIDIA passée de `…hdmi-stereo-extra1` à `…hdmi-stereo`, et de « HDMI 2 » à « HDMI »). À défaut, un périphérique présent **du même nom lisible** sur une autre carte est proposé, avec un avertissement. **Jamais appliqué sans clic** ; refusé en Mode Spectacle (bouton inactif, et refus dans la logique).

### Corrigé (étape 8.b : saisie des nombres décimaux)
- **Niveau (dB) de l'inspecteur** : la case suivait le format français et ignorait le point (« -6.5 » devenait **-65 dB**). Elle accepte désormais la virgule et le point (`DecimalSpinBox`), quel que soit le format du système.
- Vérifié champ par champ, avec un test chacun : Début, Fin, fondus d'entrée et de sortie, pré- et post-attente, durée d'une Attente, « Aller à », « Lancer à… », « reprendre N secondes avant » acceptent `30.5`, `30,5`, `1:02,5`, `1:02.75`, et refusent clairement (message, rien d'enregistré, champ remis) `30;5`, `30,`, `30.5.1`, `30,5,1`, `trente`, `3O,5`, `1:75`, `-30,5`. Le gain de la grille de routage acceptait déjà les deux.

### Corrigé (P3-9)
- « Relancer à… » : la case « secondes avant » suivait le format français et ignorait le point (« 2.0 » devenait 20 s) ; elle accepte désormais, comme les autres temps, secondes ou m:ss avec point ou virgule, et refuse un texte illisible au lieu de le deviner.
- L'annulation d'un glissement sur la barre de saut (Échap) est notée au journal.
- Le journal note l'origine de chaque saut (par la barre ou par « Aller à ») et chaque clic sur la barre verrouillée.
- « Verrouiller la barre de saut en Mode Spectacle » cochée dans les Préférences n'était ni appliquée ni enregistrée (la fenêtre ne reprenait pas ce réglage) : corrigé, avec un test par le vrai chemin de la boîte Préférences.

### Ajouté (étape 6b.3 : interface du déplacement)
- **Barre de saut** dans le panneau des commandes : clic ou glissement sur la barre de la cible, le saut n'a lieu qu'**au relâchement** (un seul saut) ; une infobulle montre le temps visé ; **Échap pendant le glissement annule** le saut et ne déclenche pas « Tout arrêter » (testé avec la touche passée par la fenêtre). La barre montre désormais la **passe en cours** (celle où l'on se déplace) ; les temps affichés à côté restent ceux de toute la cue (« passage 2/3 »).
- Champ **« Aller à »** (mm:ss.t, ou secondes) et bouton « Aller » ; action Exécution › « Aller à… (dans la cible) » qui y place le curseur.
- Exécution › **« Lancer « … » à… »** : la cible arrêtée (ou la sélection quand rien ne joue) part à la position saisie ; le Début enregistré ne change pas ; rien dans l'historique d'annulation.
- Exécution › **« Relancer à 01:23.4… »**, et un bouton dans le panneau après un échec : demande combien de secondes reprendre avant (0 par défaut) ; rappelle que la position notée est celle remise à la sortie, ce qui a été entendu étant un peu avant ; jamais automatique.
- **La cible est notée au début du geste** (clic sur la barre, saisie dans « Aller à », boîte « Lancer à… » ou « Relancer à… ») : si elle a changé à la validation, rien n'est fait et un message le dit.
- Préférences › Général › **« Verrouiller la barre de saut en Mode Spectacle »** (non coché par défaut) : en Spectacle, la barre ne répond qu'après un clic sur son cadenas (« Barre verrouillée » → « Déverrouillée (1 saut) »), pour un seul saut ; « Aller à » n'est pas concerné.
- Raccourcis configurables, sans touche par défaut : « Aller à… », « Lancer à… », « Relancer à la position de l'échec… ». Toutes ces commandes restent actives en Mode Spectacle.
- Après un échec, « échec à … » dans le panneau donne la position notée par le moteur (la même que « Relancer à… »).

### Ajouté (étape 6b.2 : commandes du moteur de cues)
- `CueEngine::seek` : déplacement dans une cue en cours ou en pause (la vraie instance, jamais une copie) ; refus clairs (cue qui ne joue pas, en pré-attente, qui se termine, sans média), avec le nom de la cue.
- `CueEngine::startAt` (« Lancer à… ») : déclenche une cue Audio arrêtée à une position, sans modifier le projet ni son Début ; pré-attente et continuation comme un déclenchement ordinaire ; la tête de lecture ne bouge pas ; même sortie, même matrice, et jamais de repli si la sortie n'est pas reliée.
- Position d'un échec : quand une cue Audio échoue (sortie perdue…), la position remise au périphérique à cet instant (passe comprise) est retenue pour la session ; `CueEngine::restartAtFailure` la relance de là, moins N secondes (borné au Début), **jamais automatiquement**. Oubliée quand la cue est relancée, modifiée ou supprimée, ou quand un autre projet est chargé. Ce qui a été réellement entendu est un peu avant (latence du périphérique et tampons).
- Journal (`cueba.engine`) : position de chaque cue Audio qui joue toutes les 5 s (« position 01:23.4 / 05:00.0, passe 2/3 »), position à la pause, à l'échec, au lancement à une position, et chaque déplacement (de, à).
- `EngineHost` : `seek`, `startAt`, `restartAtFailure` (un refus arrive par `operationFailed`) ; l'état publié contient les positions d'échec.
- `formatClock` (mm:ss.t) déplacé de l'interface vers `core` : le journal des moteurs et l'interface écrivent les temps au même format.

### Ajouté (étape 6b.1 : déplacement dans une cue en cours, moteur audio)
- Le moteur audio sait déplacer une cue **pendant la lecture ou en pause** (jusqu'ici : seulement avant le démarrage). Une source neuve est préparée à la position demandée, sur le même périphérique, avec la même sortie, la même matrice, le même niveau et la même balance ; le mixeur lui passe la main (commande temps réel `Handover`) : l'ancienne voix baisse en 5 ms, la nouvelle commence à la trame exacte où l'autre se tait et monte en 5 ms. Mesuré : silence le plus long au passage 3 trames (0,06 ms), aucun clic, puis le fichier à l'échantillon près. Le fondu d'entrée en cours et les rampes de niveau continuent dans le temps ; la passe en cours d'une boucle est gardée.
- En pause : la position change tout de suite, rien ne joue ; la reprise part de là.
- Refus clairs : avant le Début, au-delà de la Fin (bornes données), pendant un STOP en fondu, cue arrêtée ou en échec. La cue continue.
- Journal : chaque saut (de, à) et le temps entre la demande et le premier échantillon remis au périphérique (mesuré en trames ; la latence du périphérique s'y ajoute).
- Interface et commandes : 6b.2 et 6b.3.

### Corrigé (6b.1, trouvé par la mesure de précision)
- **Début et retours de boucle faux dans les fichiers avec perte** (défaut présent depuis l'étape 4) : le délai de l'encodeur n'était pas compté et le décodeur n'était pas remis en route après un positionnement. Mesuré avant correction : MP3, Début 1 105 trames (25 ms) trop tôt, puis ~46 ms de silence et ~1 000 trames déformées à chaque positionnement ou retour au Début d'une boucle dont le Début n'est pas à zéro ; AAC décalé de 386 trames ; Vorbis de 128 ; Opus faux juste après. Désormais : positions comptées depuis le vrai début du contenu, et pré-lecture de 0,5 s pour les formats avec perte. Mesuré après : **décalage 0 et son identique au décodage complet dès la première trame** pour WAV, FLAC, MP3 constant et variable (44,1 et 48 kHz), AAC, Vorbis et Opus (`tst_audiodecode`).
- Une pause demandée dans les 5 ms où une voix attend de reprendre après un saut était ignorée par le mixeur : elle met désormais la voix en pause.

### Corrigé (K31, vu pendant P3-7)
- Pendant l'absence d'un périphérique relié, son état (journal, témoin, liste des cues, fenêtre Périphériques) citait l'identifiant PipeWire (`alsa_output.usb-…`) au lieu de son nom lisible. Le nom lisible des périphériques reliés présents est désormais retenu dans le patch des préférences (clé facultative `deviceName`, sans changement de version ; les fichiers écrits avant restent lisibles et l'apprennent au premier passage du périphérique) et montré pendant une absence. L'identifiant reste dans l'infobulle. Faute de nom connu (périphérique jamais vu présent depuis), l'identifiant est montré.

### Corrigé (P3-7, mesure sur 8 canaux)
- **Canaux posés au mauvais endroit sur un périphérique multicanal** (défaut présent depuis l'étape 4) : le flux PipeWire annonçait ses canaux comme un 7.1 fixe (FL, FR, FC, LFE, RL, RR, SL, SR) et PipeWire les replaçait selon les positions du périphérique : sur un périphérique rangé autrement, le canal 3 d'une sortie arrivait sur le canal physique 5. Le flux prend désormais les positions du périphérique, dans son ordre : le canal n est le canal physique n (mesuré : 8 canaux, −∞ sur les autres). Sorties stéréo ordinaires inchangées.
- Test d'intégration PipeWire : il comptait sur l'ancien repli vers la première sortie ; sortie désormais explicite.

### Ajouté (étape 6c.4 : sortie et matrice dans l'inspecteur, marque dans la liste, confirmation)
- Inspecteur d'une cue Audio : **choix de la sortie** parmi celles du projet (refusé avec un message si la matrice n'y tient pas) ; **grille de routage** « canaux du fichier × canaux de la sortie » (une case : gain en dB, de −60 à +6 ; vide : coupé), le direct montré en gris, une case modifiée rend la matrice explicite, « Direct » y revient ; un gain hors limites ou illisible est refusé avec un message et la grille revient à l'état enregistré ; nombre de lignes d'après le fichier (sondé), 2 s'il est inconnu.
- Liste des cues : colonne État « Sortie non reliée », « Périphérique absent » ou « Canaux insuffisants », en rouge, avec le détail dans l'infobulle.
- Passer en Mode Spectacle alors que des sorties sont inutilisables demande confirmation (liste des sorties) ; « Non » reste en Mode Édition ; « Oui » est noté au journal.

### Ajouté (étape 6c.3 : fenêtre Périphériques, témoin permanent)
- **Fenêtre › Périphériques…** (non modale) :
  - périphériques réels : état (présent, absent, utilisé), nombre de canaux, noms des canaux s'ils sont fournis, format en cours et décrochages pour ceux qu'ouvre l'application, sorties du projet qui les utilisent (canaux, nombre de cues) ; un périphérique relié mais débranché reste montré, « absent » ;
  - sorties du projet : nom et canaux (modifiables, commandes annulables), périphérique, premier canal, état ; ajout et suppression (une sortie utilisée demande la sortie vers laquelle diriger ses cues) ;
  - propositions « Relier comme dans « Le Songe » », une par sortie, et « Appliquer les propositions » : **jamais appliquées sans clic** ;
  - verrouillée en Mode Spectacle (consultation seulement) ; le patch reste refusé dans la logique.
- **Témoin permanent** dans la barre d'état quand des sorties ne sont pas reliées ou que leur périphérique est absent ; un clic ouvre la fenêtre.
- La liste réelle des périphériques est relue chaque seconde : un branchement ou un débranchement met à jour le patch, le témoin et la fenêtre (sans plantage, testé).
- Préférences › Audio renvoie vers la fenêtre Périphériques (le choix provisoire de la 6c.2 y est remplacé, il n'est pas perdu).
- Le nom montré dans les propositions est celui du fichier du projet (mis à jour à l'enregistrement).

### Corrigé (6c.3)
- À l'ouverture d'un projet au format 2, le patch était d'abord calculé avant que la version du fichier soit connue : la sortie était vue « non reliée » pendant quelques millisecondes (journal). La version est désormais connue avant le remplacement du projet (test).

### Ajouté (étape 6c.2 : patch audio par projet, préférences au format 2)
- Patch de la machine **par projet** (identifiant du projet, puis de la sortie) : périphérique et premier canal, dans `preferences.json` (format 2), jamais dans le projet ni dans un paquet exporté (test étendu avec deux marqueurs).
- Nouveau module `cueba_hardware` : état de chaque sortie (reliée, périphérique absent, canaux insuffisants, non reliée), propositions depuis les autres projets (jamais appliquées d'elles-mêmes), **refus de toute modification du patch en Mode Spectacle dans la logique**.
- **Plus aucun repli** : une cue sans sortie, ou dont la sortie n'est pas reliée, échoue avec « Sortie « Façade » non reliée sur cette machine : rien n'a été joué. » ; rien n'est joué sur une autre sortie.
- Migration transparente : l'ancien réglage « Principale → périphérique » relie encore les projets lus au format 1 ou 2 tant qu'ils ne sont pas enregistrés ; à l'enregistrement au format 3, il devient le patch du projet (même sortie). Il reste dans les préférences. Copie `preferences.json.v1.bak` avant la première écriture au format 2, jamais écrasée.
- « Enregistrer sous » garde l'identifiant du projet : la copie reste reliée sur cette machine (testé).
- Message des sorties non reliées à l'ouverture d'un projet, ajouté au message d'ouverture (il était masqué).
- Préférences › Audio règle, provisoirement, la première sortie du projet ouvert (fenêtre Périphériques à la 6c.3).

### Ajouté (étape 6c.1 : sorties audio logiques, format de projet 3)
- Le projet déclare ses **sorties audio logiques** (identifiant immuable, nom unique, 1 à 32 canaux). Un projet neuf a « Principale » (2 canaux).
- Une cue Audio vise sa sortie **par identifiant** (renommer une sortie ne casse rien) et porte une **matrice de routage** : canal source → canal de la sortie, gain de −60 à +6 dB ; vide : direct.
- Commandes annulables, refusées en Mode Spectacle : ajouter, renommer, régler les canaux, supprimer une sortie (une sortie utilisée ne se supprime qu'avec une sortie de remplacement, et réduire ses canaux est refusé si une matrice irait au-delà) ; choisir la sortie d'une cue ; modifier sa matrice.
- **Format de projet 3** : `audioOutputs`, `params.output` (identifiant), `params.routing`. Les projets au format 2 (et 1) s'ouvrent : chaque nom de sortie devient une sortie de 2 canaux ; copie `.v2.bak` avant le premier enregistrement, jamais écrasée. Jeu de test : un vrai projet au format 2 (`tests/data/projet-format2`).
- Copier-coller : les fragments (format 3) emportent leurs sorties ; au collage dans un autre projet, sortie de même identifiant, puis de même nom, sinon ajoutée (une seule annulation).

### Corrigé (P3-6)
- Regrouper pour l'export : le résumé et le rapport désignent le projet par le nom de son fichier, comme la barre de titre, et non plus par son nom interne « Sans titre ».
- Regrouper pour l'export : l'annulation provoquée par la fermeture de l'application est inscrite au journal.

### Ajouté (étape 7b)
- Regrouper pour l'export, partie logique (7b.1, `ProjectBundle`), sans interface pour l'instant :
  - le projet et tous ses médias dans un dossier : `medias/Sons/`, `medias/Vidéos/`, `medias/Images/` selon le genre reconnu par le contenu, créés seulement quand utiles ; chemins tous relatifs ; « Rapport de regroupement.txt » (copiés, renommés avec nom d'origine et nom dans le paquet, introuvables), sans aucun chemin de la machine ;
  - homonymes et noms qui ne diffèrent que par la casse : « (2) », « (3) » ; introuvables gardés, pointant dans le paquet ;
  - contrôles avant la copie : FAT32 (4 Go par fichier), caractères et noms refusés par FAT32, exFAT et NTFS, espace libre, destination non vide ;
  - copie vérifiée : empreinte SHA-256 calculée pendant la lecture de la source, copie forcée sur le disque puis relue ; dossier de travail dans le même dossier parent, renommé à la fin ; annulation ou erreur sans reste ;
  - priorité basse (processeur et disque) quand des cues jouent.
- Regrouper pour l'export, fenêtre (7b.2) : Fichier › Regrouper pour l'export… ;
  - un dossier vide devient le paquet ; sinon, le paquet est créé dedans, au nom du projet ;
  - genre des médias examiné en arrière-plan, puis résumé (fichiers, taille, espace libre, disque FAT32/exFAT/NTFS, renommés, introuvables, avertissement si des cues jouent) ; un problème bloquant est expliqué avant toute copie ;
  - copie dans un fil à part, progression non modale avec « Annuler » ; l'interface reste utilisable ; passage en priorité basse dès qu'une cue joue ou que le spectacle commence ;
  - à la fin : message, rapport complet, « Ouvrir le projet regroupé » ;
  - refusé hors du Mode Édition dans la logique ; quitter pendant un regroupement demande confirmation et n'en garde rien.
- Documentation (7b.3) : `ARCHITECTURE.md` §5.3 et §8 (paquet, copie vérifiée, fil de copie), `ROADMAP.md`, `FEATURES.md`, `KNOWN_ISSUES.md` (K28, K29), procédure manuelle P3-6 dans `TESTING.md`.

- **Format de projet 2** :
  - le fichier d'une cue Audio est sa référence de média, écrite relative au dossier du projet si le média s'y trouve (sous-dossiers compris), absolue sinon ;
  - les projets au format 1 s'ouvrent : leur fichier est repris sans perte ;
  - au premier enregistrement au même endroit, l'original est gardé en `.v1.bak` ;
  - un format plus récent est refusé sans modifier le fichier ;
  - les fragments du presse-papiers passent aussi au format 2 ;
  - jeu de test : un vrai projet au format 1, produit par la version d'avant l'étape 7 (`tests/data/projet-format1`).
- Bibliothèque multimédia (étape 7.2) :
  - le genre du média est reconnu **par le contenu** (`probeStreams`) : audio ; vraie vidéo ; image ; pochette d'album (image attachée, ignorée : le fichier reste audio) ;
  - les messages d'un fichier illisible, d'un dossier ou d'un fichier introuvable donnent le nom du fichier ;
  - les résultats arrivent en deux temps : l'en-tête d'abord (genre, flux, durée si l'en-tête la donne exactement), puis la durée exacte après un décompte complet ;
  - nouvelle méthode `inspect` : elle répond toujours, même pour un fichier déjà connu ;
  - colonne Durée : « sondage… » pendant le décompte.
- Dépôt de fichiers audio depuis le gestionnaire de fichiers (étape 7.3, GD3) :
  - le contenu est examiné en arrière-plan (« Analyse de N fichiers… ») ;
  - un fichier : la cue est créée là où on l'a déposé ;
  - plusieurs fichiers : boîte des 4 choix (cues indépendantes, groupe séquentiel, groupe parallèle, à la fin du groupe sélectionné), avec la liste des refus ;
  - une seule annulation ; nom pris du fichier ; tri naturel par nom ; noms accentués et avec espaces ;
  - dépôt sur un groupe réduit : le groupe se déplie ;
  - refus nommés : vidéo et image (phase 4), contenu illisible, dossier, fichier introuvable, et fichier venu d'une page web (« enregistrez-le d'abord sur le disque ») ;
  - refusé en Mode Spectacle, y compris si l'on y passe pendant l'analyse ;
  - modèle : `ICueType::acceptsMedia(MediaKind)` remplace `acceptsMediaFile(chemin)`.
- Fichiers introuvables (étape 7.4) :
  - colonne État : « Fichier introuvable », « Fichier illisible » ou « Pas un fichier audio », en rouge, avec le chemin attendu dans l'infobulle ;
  - à l'ouverture : « N fichiers introuvables : Cue › Rechercher les fichiers manquants… » ;
  - inspecteur : message rouge, et bouton « Relier… », qui ouvre dans le dossier du projet si celui du fichier n'existe plus ;
  - « Choisir… » et « Relier… » vérifient le contenu avant d'enregistrer ; un fichier qui n'est pas du son est refusé, avec son nom, et la cue ne change pas ;
  - Cue › Rechercher les fichiers manquants… : recherche par nom dans un dossier et ses sous-dossiers, en arrière-plan ; tout ce qui est trouvé une seule fois est relié en **une** annulation ; un nom trouvé plusieurs fois reste à relier à la main ; indisponible en Spectacle.
- « Choisir… » (étape 7.5) :
  - filtre par défaut « Fichiers lisibles », avec les extensions des démultiplexeurs de notre FFmpeg et celles de ses multiplexeurs qui portent du son (sans les images fixes) ; 273 extensions sur la machine de développement ;
  - second filtre « Tous les fichiers » ;
  - le contenu est toujours vérifié après le choix.
### Ajouté
- Étape 0 : FFmpeg **9.0.2** compilée en LGPL 2.1+ par `tools/build-ffmpeg.sh`, hors du dépôt : signature GPG et SHA-256 vérifiés, configuration et dépendances contrôlées. CMake exige `CUEBA_FFMPEG_ROOT` et ne consulte que ce préfixe. Cible `cueba_ffmpeg`, contrôle de licence au démarrage (refus de démarrer avec `CUEBA_DISTRIBUTION`), test `tst_ffmpeg_license`.
- miniaudio 0.11.26 intégrée au dépôt (`third_party/miniaudio/`), pour le prototype de l'étape 1.
- Étape 1 : outil de mesure `tools/audio-probe` (miniaudio, backends ALSA, PulseAudio et JACK, sans backend « null ») : énumération, plusieurs sorties, 8 canaux avec analyse automatique, charge, débranchement, dérive. Procédure P3-0.
- Étape 1 (suite) : RtAudio 6.0.1 intégrée (`third_party/rtaudio/`) et outils `audio-probe-rtaudio` et `audio-probe-pipewire` (libpipewire 1.0.5), mêmes mesures silencieuses P1, P3, P5 ; relevé de l'ordonnancement réel du callback dans les trois outils ; analyse commune (`probe_common.h`).
- Étape 2 : cœur temps réel `cueba_audio_rt` (files sans verrou, mixeur), `tst_mixer`, configuration TSan.
- Étape 3 : décodage FFmpeg (`SourceReader`, `probe`, `countFrames`), `tst_audiodecode` ; MP3 de test dans `tests/data` (provenance documentée).
- Étape 4 : backend PipeWire natif et moteur audio (`PipeWireBackend`, `AudioEngine`), priorité temps réel par rtkit (K21 contourné), `tst_audioengine`, `tst_pipewire` (avec `CUEBA_TEST_PIPEWIRE=1`).
- Étape 5 : pause / reprise / tout mettre en pause / tout reprendre / redémarrer dans le moteur de cues ; type de cue Audio et son exécuteur ; chemin minimal pour entendre un son (Nouvelle cue Audio, section Audio de l'inspecteur, Préférences › Audio, moteur audio créé au démarrage) ; `tst_audioexecutor`, chaîne complète sans son dans `tst_pipewire`.
### Modifié (étape 6a)
- Saisie en cours : un point unique (`MainWindow::flushPendingEdit`) valide le champ de l'inspecteur qui a le focus, les notes et l'éditeur ouvert dans la liste, pour la cue qu'ils concernent. Il est appelé :
  - avant **chaque** action de la fenêtre : menus, boutons, raccourcis même reconfigurés, raccourcis « partout ». Toutes les actions passent par `MainWindow::onTriggered`, et un test le vérifie pour chaque élément de menu et chaque bouton du panneau ;
  - avant tout changement de cue courante fait par programme (sélection qui suit la tête de lecture, sélection par programme) ;
  - à l'entrée en Mode Spectacle ;
  - à la fermeture, avant la question sur les modifications non enregistrées.
- Nom automatique d'une cue Audio : au choix du fichier, le nom devient le nom du fichier sans sa dernière extension. Il suit les changements de fichier tant qu'il n'a pas été modifié à la main (nom vide, ou égal au nom tiré de l'ancien fichier). La règle ne demande aucun changement du format de projet. Une seule étape d'annulation (`edit::audioFile`), refusée en Spectacle dans la logique.
- Journal :
  - chaque modification, annulation et rétablissement est noté avec l'intitulé de la commande (`cueba.commands`) ;
  - au démarrage d'une cue Audio, les réglages réellement joués sont notés (fichier, lectures, niveau, sortie) ;
  - la perte d'une sortie est notée sous `cueba.audio` (elle l'était sous « default »), avec le nom lisible et l'identifiant ;
  - le retour d'une sortie est désormais noté (« revenue : rouverte »), ou son échec avec la cause.
- Mode Spectacle : la mise en veille du système est bloquée auprès de systemd-logind (verrou « sleep:idle », mode « block », module `cueba_platform`). Le verrou est relâché au retour en Édition. L'indicateur « Veille bloquée » apparaît dans la barre d'état, et un refus du système est signalé dans la barre d'état et dans « Dernière erreur », sans empêcher le Mode Spectacle. Le verrou a été vérifié avec le vrai logind (`tst_platform`, `CUEBA_TEST_LOGIND=1`). **Non vérifié** : que la mise en veille automatique de Cinnamon respecte ce verrou (procédure manuelle).
- Durée réelle et progression :
  - nouveau module `cueba_media_library` (`MediaProbeService`, interface `IMediaProbe`) : sondage en arrière-plan dans un seul fil de priorité basse, avec un cache par chemin, taille et date de modification ;
  - durée exacte lue dans l'en-tête pour WAV, AIFF et FLAC (`exactFrameCount`, toujours égale au décompte complet dans les tests), décompte complet pour MP3, AAC, Opus et Vorbis ;
  - nouvelle colonne **Durée** : « sondage… », « 01:23.4 », « 3 × 01:23.4 », « ∞ (passe de 01:23.4) », « fichier introuvable », « illisible », « inconnue » ;
  - colonne État d'une cue Audio en cours : temps écoulé et restant (mm:ss.t), passage (« passage 2/3 », « passage 5/∞ ») et barre de progression ;
  - panneau des commandes : cible du transport (numéro et nom en grand, temps, barre de progression, choix parmi les cues en cours). La ligne de la cible est mise en évidence dans la liste ;
  - relevé environ 30 fois par seconde des instantanés du moteur audio (`IPlaybackRegistry::active`), jamais par le thread temps réel ;
  - moteur audio : la position est donnée **dans la passe réellement jouée**, et le numéro de passage est celui qui est joué. Avant, la position était un cumul, et le passage était celui du décodeur, qui a de l'avance.
- Panneau des commandes, après l'étape 2 de P3-2 :
  - après un arrêt, la cible affiche « arrêtée à 00:07.2 » (et non plus « terminée »), barre figée et grisée ; une fin normale affiche « terminée », un échec « échec à 00:07.2 » ;
  - quand aucune cue ne joue, le panneau montre la cue sélectionnée, atténuée, sous « Sélection » : nom, durée réelle et 00:00.0 ; commandes de transport désactivées ;
  - un geste explicite sur une ligne (sélection, ou clic sur la ligne déjà sélectionnée) efface une cible qui ne joue plus. Une cible qui joue n'est jamais remplacée par une ligne qui ne joue pas.
- Début et Fin de la zone dans l'inspecteur de la cue Audio (mm:ss.t ; Fin vide = fin du fichier), une étape d'annulation chacun (`edit::audioRegionStart`, `edit::audioRegionEnd`). Une zone inversée est refusée avec un message et rien n'est modifié. Une Fin au-delà du fichier est acceptée : la durée est ramenée à la fin réelle, et l'infobulle de la colonne Durée le dit. Refusé en Spectacle dans la logique. Le modèle, le format et le moteur géraient déjà la zone.
- Vumètres (crêtemètres) :
  - un par canal de chaque sortie ouverte, dans le panneau ;
  - un par cue, dans la nouvelle colonne Niveau ;
  - celui de la cible, dans le panneau ;
  - échelle en dBFS de −60 à 0, montée instantanée et retombée de 20 dB/s, crête maintenue 1,5 s ;
  - témoin d'écrêtage allumé jusqu'à « Exécution › Réinitialiser les crêtes » (action d'exploitation, active en Spectacle ; bouton dans le panneau ; clic sur un témoin). Le témoin d'une cue reste visible dans la liste après sa fin ;
  - mesures : le mixeur les écrit déjà en atomiques dans le thread temps réel. Le thread de contrôle du moteur les relève (`IAudioMeters`), et l'interface les lit environ 30 fois par seconde (2 fois par seconde au repos).
- Correction trouvée par TSan pendant ce travail : la voix d'une source est désormais écrite sous le verrou des sources, que le thread de contrôle lit.
- Message de refus d'un dépôt de fichiers : il n'annonce plus les cues audio « en phase 3 » (le type Audio existe). Il dit que le dépôt de fichiers audio n'est pas encore disponible (étape 7), et comment créer la cue en attendant.
- **Changement de comportement** : à l'entrée en Mode Spectacle, un nom ou un numéro en cours de saisie dans la liste est désormais **validé**. En phase 2, il était abandonné. Le test `showModeIsVisibleAndClosesEditors` est mis à jour en conséquence.
- Défaut corrigé au passage : une saisie dans l'inspecteur, puis un changement de cue courante par programme, appliquait la valeur tapée à la **nouvelle** cue.
### Résolu
- K2 (FFmpeg système GPL) et K3 (`pipewire-jack` absent, installé par l'utilisateur).
- Après P3-1 : le message de sortie perdue affiche le nom lisible de la sortie, et le détail technique va au journal. « Dernière erreur » tient sur une ligne. Un GO après le retour d'une sortie ne réutilise plus une instance préparée qui a échoué. Le message d'échec donne la vraie cause. GO, Redémarrer et Enregistrer valident d'abord la saisie en cours de l'inspecteur : une valeur « Lectures : ∞ » tapée sans quitter le champ n'était pas prise en compte.
### Vérifié
- Étape 0 : `ctest` 17/17 en Debug, Release et ASan/UBSan, Linux Mint 22.
- Étape 1 : mesures P1 à P6 de miniaudio (P1 et P3 par Claude sans son ; P2, P4, P5 par l'utilisateur). Échec sur P5 (K20, problème connu chez miniaudio : ticket #881), P2 non concluant (callback en priorité normale, K21), P1, P3 et P4 réussis.
- Mesures silencieuses de RtAudio et de PipeWire natif (P1, P3, P5) : voir le tableau comparatif dans `TESTING.md`.
- Étape 5 : `ctest` 22/22 en Debug, Release et ASan/UBSan (0 avertissement) ; TSan propre sur l'audio ; `tst_pipewire` (vrai PipeWire, sans son) réussi, y compris sous ASan. Rien n'a encore été écouté : procédure P5 réelle à faire.
- P3-1 (débranchement réel de la Razer, moteur PipeWire, Linux Mint 22) : réussi, exécuté par l'utilisateur. Les défauts relevés sont corrigés (voir Résolu).

## [Non publié] — Phase 2 (2026-11-22, terminée et validée)
### Ajouté
- Étapes 1 à 8 : Auto-Continue et Auto-Follow dans le moteur ; PANIC et Tout arrêter globaux ; opérations de liste (coller, dupliquer, regrouper, dissocier, déplacer, renuméroter, couleurs, activation) ; préférences machine ; modes Édition et Spectacle ; thème, commandes générales et états visibles ; liste des cues complète ; inspecteur.
- Étape 9 : glisser-déposer dans la liste. On peut réordonner, entrer dans un groupe et en sortir, déplacer plusieurs cues, et dupliquer avec Ctrl. Chaque dépôt est une seule étape d'annulation et les UUID sont conservés. Le glisser est désactivé en Mode Spectacle et refusé par la logique.
- Dépôt de fichiers du système : refus explicite en français jusqu'à la phase 3 ; structure prête (`ICueType::acceptsMediaFile`, `edit::createFromFiles`, `FileDropLayout`).
- Remarque en barre d'état quand une cue en Auto-Continue ou Auto-Follow entre dans un groupe parallèle ou en sort.
- Procédure de secours S1 en cas d'oubli du mot de passe du Mode Spectacle (`docs/TESTING.md`), testée.
- Étape 10 : raccourcis configurables (Préférences › Raccourcis), avec détection des conflits et retour aux valeurs par défaut. Tout arrêter (partout) et PANIC restent obligatoires et ne peuvent pas être une touche imprimable.
- Monter / Descendre (Alt+Haut / Alt+Bas) dans le conteneur, en une étape d'annulation.
- Raccourcis par défaut utilisables sur AZERTY : Mettre dans le groupe précédent passe à Alt+Droite et Sortir du groupe à Alt+Gauche (avant : Ctrl+] et Ctrl+[, qui demandent AltGr).
- Boîte Préférences (Édition › Préférences…, Ctrl+virgule) : confirmation de suppression, écart de numérotation, raccourcis, mot de passe du Mode Spectacle.
- Indicateur « Mot de passe Spectacle actif » (texte, sans emoji) dans la barre d'état, mention dans le bandeau Spectacle et dans le menu Mode.
### Modifié
- « Mettre dans le groupe précédent » et « Sortir du groupe » agissent sur toute la sélection, plus seulement sur la cue courante, et signalent l'enchaînement ignoré en groupe parallèle.
- Changer ou retirer le mot de passe du Mode Spectacle demande le mot de passe actuel (K14 résolu). Le menu Mode › « Mot de passe du Mode Spectacle… » ouvre désormais l'onglet Mode Spectacle des Préférences.
- Dans un champ de saisie, les raccourcis de la fenêtre (Dupliquer, Alt+flèches, Ctrl+S…) n'agissent plus : seuls Tout arrêter (partout) et PANIC agissent, et Ctrl+Z/X/C/V vont au texte (K18 résolu).
- Étape 11 : mesures à 5 000 cues en Release ajoutées pour Monter / Descendre et pour l'inspecteur ; tests ajoutés pour la règle R4 (cue en erreur), les états pré-attente / post-attente, et Tout arrêter et Précédente / Suivante en Spectacle ; `README.md`.
### Décisions
- Préférences verrouillées en Mode Spectacle. Avec un filtre actif, Monter / Descendre sautent la voisine visible (comme le glisser-déposer). Pendant la saisie d'un raccourci, F12 et Maj+Échap s'inscrivent au lieu d'agir (K17) (2026-11-22).
- Une cue déposée dans un groupe en cours ne rejoint pas l'exécution en cours de ce groupe (copie figée, boucles comprises) ; elle joue au déclenchement suivant (2026-11-22).
### Vérifié
- Étape 9 : `ctest` 14/14 en Debug, Release et ASan/UBSan, Linux Mint 22 uniquement. Procédures P2-1 à P2-5 réussies (utilisateur, 2026-11-22).
- Étape 10 : `ctest` 16/16 en Debug, Linux Mint 22 uniquement, y compris : échec d'écriture des préférences sans changement en mémoire, secrets absents du journal, touches d'édition limitées au texte dans un champ (K18). P2-6 réussie (utilisateur).
- Fin de phase 2 : `ctest` 16/16 en Debug, Release et ASan/UBSan après recompilation complète de chaque configuration, 0 avertissement. Mesures Release à 5 000 cues : modification 8,9 ms, filtre 4,2 ms, dépôt 7,5 ms, Monter / Descendre 7,1 ms, inspecteur 0,03 ms (sélection) et 9,4 ms (modification). Critères F1 à M3 cochés, sauf GD3 (partiel). Linux Mint 22 uniquement ; Windows et macOS non compilés.

## [Non publié] — Phase 1 (2026-11-21 au 2026-11-22)
### Ajouté
- `cueba_core` : identifiants UUID typés, `Result<T>`, horloges (`IClock`, `SteadyClock`).
- `cueba_model` : cues (UUID immuable, numéro alphanumérique à tri naturel, nom, notes, couleur, pré/post-attente), listes, groupes imbriqués, registre de types extensible, validation (cibles invalides, boucles de déclenchement).
- Types de cues Mémo, Attente, Groupe (séquentiel, parallèle, boucles 1/n/infini), Démarrer, Arrêter.
- `cueba_commands` : couche de commandes, annuler/rétablir avec fusion des saisies, verrou logique du Mode Spectacle.
- `cueba_project` : format JSON v1 (`.cueba`), refus des versions futures, conservation des types inconnus, chemins de médias relatifs, enregistrement atomique avec `fsync`.
- `cueba_scheduler` et `cueba_engine` : moteur déterministe en temps logique (GO, STOP, Tout arrêter, tête de lecture), hébergé dans un thread dédié (`EngineHost`).
- `cueba_media_api` : interfaces des moteurs audio, vidéo et écrans (en-têtes seulement).
- `cueba_log` : journal par catégories, un fichier par session dans `~/.local/state/cueba-libre/logs`.
- Fenêtre minimale : liste des cues, création, modification directe, groupes, suppression, annuler/rétablir, GO/STOP, fichiers.
### Modifié
- Un enfant arrêté de l'extérieur interrompt la séquence de son groupe, qui passe à l'état arrêté (décision du 2026-11-22).
- Les raccourcis d'exploitation (Espace, Échap, Suppr) n'agissent pas dans un champ de saisie.
### Vérifié
- `ctest` 11/11 en Debug, en Release et sous ASan/UBSan ; mesures dans `docs/TESTING.md`. Plateforme : Linux Mint 22 uniquement. Procédures manuelles P1-1 à P1-3 à exécuter par l'utilisateur.

## [Non publié] — Phase 0 (2026-11-21)
### Ajouté
- Documents d'architecture : `docs/ARCHITECTURE.md`, `ROADMAP.md`, `FEATURES.md`, `DEPENDENCIES.md`, `THIRD_PARTY_LICENSES.md`, `BUILD_INSTRUCTIONS.md`, `TESTING.md`, `KNOWN_ISSUES.md`.
- Socle CMake (C++20, Qt 6.12) : fenêtre principale vide « Cueba - Libre » et un test Qt Test (`tst_mainwindow`).
### Vérifié
- Compilation sans avertissement avec Qt 6.12.0 / GCC 13.3 / Ninja ; `ctest` : 1/1 réussi.
### Décisions
- FFmpeg compilée en LGPL par nos soins ; miniaudio provisoire ; vidéo maison derrière `IVideoEngine`, avec prototype chiffré et libmpv en repli ; Qt Core autorisé hors interface ; `.cueba` / `.cuebapkg` ; numéros de cues alphanumériques avec tri naturel.
