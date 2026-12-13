# Cueba - Libre — Tests

Framework : **Qt Test**, lancé par `ctest`. Les tests d'interface s'exécutent avec `QT_QPA_PLATFORM=offscreen`. Aucun test n'utilise de matériel audio, vidéo ou MIDI ; aucun faux périphérique n'existe dans l'application.

## Tests automatisés

Dernière exécution complète : **2026-11-22** (fin de phase 2), Linux Mint 22 (x86_64), Qt 6.12.0, GCC 13.3, plateforme offscreen. `ctest` : **16/16 réussis** en Debug, en Release et sous AddressSanitizer + UBSan. Chaque configuration a été entièrement recompilée : 0 avertissement `-Wall -Wextra -Wpedantic`, aucune erreur de sanitizer, aucune fuite.

GitHub Actions, étape de portabilité (2026-12-11, passage `48766793035`, RelWithDebInfo) : **0 avertissement et `ctest` à 100 %** sur Linux (Ubuntu 24.04, GCC, 30/30), Windows (Server 2022, MSVC 2022, 27/27) et macOS (`macos-latest`, Apple Clang, arm64, 27/27). Suites absentes hors Linux : `tst_pipewire`, `tst_channelpositions`, `tst_platform`. Tests sautés, avec leur raison affichée : précision du réveil (D5) sur machine virtuelle (macOS 85 ms, Windows 13,5 ms : K35, K36), délai de `tst_enginehost` (macOS 116 ms), `/proc/self/maps` (Linux seulement), priorité basse du regroupement (vérifiée sous Linux seulement), test FAT/exFAT (sources impossibles sous Windows), partie « source illisible » de `errorsLeaveNothing` (pas de droits Unix sous Windows). Défauts trouvés par ces passages et corrigés : tri naturel ignoré en langue « C » (`naturalCompare`), 12 avertissements MSVC. **Rien n'a encore été lancé sur un vrai Windows ni un vrai Mac**, et ces versions n'ont pas encore de son.

Bilan de fin de phase 3 (2026-12-11), recompilation complète (`--clean-first`) : **0 avertissement** dans les quatre configurations ; `ctest` **30/30** en Debug, Release et ASan/UBSan ; `tst_pipewire` réussi avec le vrai PipeWire. TSan (`setarch -R ctest`, toutes les suites) : **24 suites sans aucun rapport**, dont toutes celles de l'audio et du moteur (`tst_mixer`, `tst_audiodecode`, `tst_audioengine`, `tst_pipewire`, `tst_channelpositions`, `tst_audioexecutor`, `tst_engine`, `tst_audiopatch`…). 6 suites d'interface ou de relais échouent sous TSan : `tst_mainwindow` (2 565 rapports), `tst_enginehost` (331, plus son test de chronométrage, trop lent sous TSan comme en 6b.2), `tst_preferencesdialog` (9), `tst_inspector` (4), `tst_shortcuts` (4), `tst_log` (2). Tous ces rapports mettent en jeu le fil de l'interface et le fil `cueba-engine` (relais par la file d'événements de Qt, données du faux moteur des tests), **jamais le fil temps réel de l'audio** : K29. Sortie complète gardée pendant la session (K32 : aucun échec intermittent cette fois).

Étape 8.d, compteurs (2026-11-27) : `ctest` **30/30** en Debug, Release et ASan/UBSan ; TSan sans rapport sur `tst_audioengine`, `tst_mixer`, `tst_audioexecutor`. `tst_audioengine::realCountersForP2AndDrift` : 0 appel en retard et 48 000,000 Hz mesurés avec l'horloge du test (12 s), 1 appel en retard après un trou de 20 ms (et la fréquence mesurée baisse : une dérive n'est valable qu'avec 0 retard), sous-alimentations comptées avec un anneau de 10 ms, ligne « Mesures » au journal.

Étape 8.c (2026-11-27) : `ctest` **30/30** en Debug, Release et ASan/UBSan (second arbre ASan, le premier servant à la boucle K32), 0 avertissement. `tst_audiopatch::sameCardProposalAfterAPortOrProfileChange` (cas réel de la HDMI ; même carte ; canaux insuffisants : rien ; même nom sur une autre carte : avertissement ; la même carte l'emporte ; refus en Spectacle), `tst_mainwindow::devicesWindowProposesTheSameCardAfterAPortChange`, `tst_settings` (clé `card`), `tst_pipewire` avec le vrai PipeWire : Razer → `alsa_card.usb-Razer…`, AMD → `alsa_card.pci-0000_10_00.6`, HDMI → `alsa_card.pci-0000_01_00.1`, sortie virtuelle : aucune carte.

Étape 8.b (2026-11-27) : saisie décimale vérifiée champ par champ (`tst_inspector::timeFieldsAcceptPointAndCommaAndRefuseTheRest`, `levelAcceptsPointAndComma`, `tst_mainwindow::transportTimeFieldsAcceptPointAndComma`) ; défaut trouvé et corrigé sur le niveau (dB) : « -6.5 » enregistré à -65 dB avant correction (test constaté en échec, puis réussi).

Étape 6b.3 (2026-11-27) : `ctest` **30/30** en Debug, Release et ASan/UBSan, 0 avertissement ; TSan sans rapport sur `tst_engine`, `tst_audioexecutor`, `tst_audioengine`, `tst_mixer`, `tst_audiodecode`, `tst_settings` ; `tst_preferencesdialog` : 9 rapports dans Qt (K29, déjà connus). Captures hors écran du panneau vérifiées à l'œil (Spectacle avec verrou ; après un échec) : un écart trouvé et corrigé (« échec à 00:00.0 » alors que « Relancer à 00:00.7 » : le panneau prend désormais la position du moteur).

Étape 6b.2 (2026-11-27) : `ctest` **30/30** en Debug, Release et ASan/UBSan, 0 avertissement ; TSan sans rapport sur `tst_engine`, `tst_audioexecutor`, `tst_audioengine`, `tst_mixer`. `tst_enginehost` sous TSan : le test de chronométrage échoue (TSan ralentit le réveil : constaté aussi avant la 6b.2) et les rapports sont du type K29 (relais par la file de Qt) : 203 avant, 58 de plus dans le nouveau test (la table des positions d'échec publiée par le même relais), aucun dans le moteur de cues.

Étape 6b.1 (2026-11-27) : `ctest` **30/30** en Debug, Release et ASan/UBSan, 0 avertissement ; TSan sans rapport sur `tst_mixer`, `tst_audioengine`, `tst_audiodecode`, `tst_channelpositions` (4 rapports trouvés par TSan dans la première version de la mesure de latence, qui lisait l'horloge depuis le fil de contrôle : mesure refaite en trames, corrigé). Précision des positionnements mesurée par format (voir `tst_audiodecode`), défaut ancien des formats avec perte trouvé et corrigé.

P3-7, parties silencieuses (2026-11-26) : défaut de positions de canaux trouvé par la mesure sur 8 canaux et corrigé ; `ctest` **30/30** en Debug, Release et ASan/UBSan, 0 avertissement ; `tst_pipewire` réussi avec le vrai PipeWire ; TSan sans rapport sur `tst_channelpositions`, `tst_audioengine`, `tst_mixer`, `tst_audioexecutor`, `tst_audiopatch`, `tst_outputcommands`, `tst_project`, `tst_settings` ; `tst_pipewire` sous TSan : 24 rapports, tous sur des données du projet transmises par la file d'événements de Qt (`EngineHost`, K29), aucun dans le backend ni dans le fil temps réel.

Étape 6c.4 (2026-11-26) : `ctest` **29/29** en Debug, Release et ASan/UBSan, 0 avertissement. Nouveaux cas : `tst_inspector::audioOutputAndRoutingGrid` (sortie, grille, direct, case modifiée, case vidée, gain hors limites et illisible refusés, « Direct », fichier mono, sortie trop étroite refusée) ; `tst_mainwindow::unpatchedOutputIsMarkedAndConfirmedBeforeShowMode` (marque dans la liste, confirmation refusée puis acceptée, plus de question une fois reliée, débranchement en Spectacle). Captures hors écran vérifiées à l'œil (fenêtre Périphériques avec les 3 vraies sorties PipeWire et leurs noms de canaux ; inspecteur) : texte du mode de routage déplacé sur sa propre ligne après la première capture.

Étape 6c.3 (2026-11-26) : `ctest` **29/29** en Debug, Release et ASan/UBSan, 0 avertissement ; TSan sans rapport sur `tst_audiopatch`, `tst_outputcommands`, `tst_settings`. Nouveaux cas dans `tst_mainwindow` : fenêtre Périphériques (liste réelle du moteur de test, noms des canaux, choix du périphérique, débranchement et rebranchement pendant que la fenêtre est ouverte, verrou du Mode Spectacle, ajout, renommage et annulation d'une sortie), témoin permanent et clic, propositions appliquées seulement par un clic, onglet Préférences › Audio ; ouverture d'un projet au format 2 sans état transitoire « non reliée » (journal vérifié).

Étapes 6c.1 et 6c.2 (2026-11-26) : `ctest` **29/29** en Debug, Release et ASan/UBSan, 0 avertissement. TSan : sans rapport sur `tst_audiopatch`, `tst_outputcommands`, `tst_project`, `tst_projectbundle`, `tst_audioengine`, `tst_mixer`, `tst_audioexecutor`, `tst_settings`, `tst_medialibrary`. Les autres suites d'interface (`tst_inspector`, `tst_shortcuts`, `tst_preferencesdialog`, `tst_mainwindow`, `tst_enginehost`) et `tst_log` (gestionnaire de messages du test lui-même) donnent des rapports dans Qt (fil de QtDBus, file d'événements) ou dans le code du test, jamais dans le code de la 6c (K29). Vérification sans son sur **copies** des préférences réelles et de `MonSpectacle-copie` avec la vraie liste PipeWire (3 sorties) : projet lu au format 2, « Principale » → Razer par l'ancien réglage, 4 cues sur « Principale » ; fichiers réels non modifiés.

Contrôle de l'utilisateur à l'arrêt de la 6c.2 (2026-11-26, Razer BlackShark V2 X USB, Linux Mint 22), sur la copie `~/Documents/MonSpectacle-6c` : ouverture au format 2, « Principale » → Razer par l'ancien réglage (journal), enregistrement (copie `.v2.bak`, patch retenu pour le projet, `preferences.json.v1.bak` créée), réouverture au format 3 : « Principale » → Razer par le patch du projet, cue 1 entendue dans le Razer. **Réussi.** Constat : à l'ouverture d'un fichier au format 2, un premier calcul du patch, fait avant que la version du fichier soit connue, donne « non reliée » pendant 7 ms, puis le bon patch (sans effet audible ; à corriger à la 6c.3).

Étape 6a de la phase 3 (2026-11-23) : `ctest` **25/25 réussis** en Debug, en Release et sous ASan/UBSan, avec 0 avertissement ; `tst_audioengine`, `tst_medialibrary`, `tst_audiodecode` et `tst_mixer` sans rapport sous TSan ; `tst_pipewire` et `tst_platform` réussis avec le vrai PipeWire et le vrai logind (Linux Mint 22). Étape 7 (2026-11-23) : `ctest` **26/26** en Debug, Release et ASan/UBSan, 0 avertissement ; TSan sans rapport sur `tst_medialibrary`, `tst_audioengine`, `tst_mixer` ; `tst_pipewire` réussi. Après les vumètres : `ctest` **26/26** en Debug, Release et ASan/UBSan, 0 avertissement ; TSan sans rapport sur `tst_audioengine` (une course introduite par la première version du relevé des vumètres a été trouvée par TSan et corrigée), `tst_mixer` et `tst_medialibrary` ; `tst_pipewire` lit la crête réelle (0,2) sur la sortie virtuelle. Étape 7b (2026-11-23) : `ctest` **27/27** en Debug, Release et ASan/UBSan, 0 avertissement ; TSan sans rapport sur `tst_projectbundle`, `tst_project`, `tst_medialibrary` et `tst_audioengine` ; sur `tst_mainwindow` (tests du regroupement), aucun rapport dans le code du regroupement, mais 53 rapports liés aux relais par la file d'événements de Qt et au faux moteur audio des tests, de même nature que les 203 de `tst_enginehost` depuis la phase 1 (K29).

| Exécutable | Cas de test (lignes de données incluses) | Couvre (critères de la ROADMAP) |
|---|---|---|
| `tst_channelpositions` | 2 | Positions des canaux du flux PipeWire (P3-7) : celles du périphérique, dans son ordre (7.1 rangé autrement, AUX d'une interface professionnelle, stéréo, mono) ; positions inconnues, en double ou manquantes : AUX distincts ; aucune position connue : disposition d'avant ; sans serveur PipeWire |
| `tst_audiopatch` | 4 | Patch audio par projet (6c.2) : états (reliée, absente, canaux insuffisants, non reliée), patch du moteur sans les sorties inutilisables, premiers canaux, autre projet non relié et proposition validée, ancien réglage tant que le projet migré n'est pas enregistré puis retenu (même sortie), refus en Mode Spectacle dans la logique (N10), entrées invalides ; propre sous TSan |
| `tst_outputcommands` | 10 | Sorties audio logiques (6c.1) : projet neuf avec « Principale », cue neuve sur la première sortie, aller-retour de chaque commande, renommage sans casser les cues, noms uniques, réduction des canaux refusée si une matrice irait au-delà, suppression avec remplacement (une annulation), matrice (−60 … +6 dB, canaux, doublons, NaN), refus en Mode Spectacle, fragments avec leurs sorties (et format 2), collage entre projets (même identifiant, même nom, sinon ajoutée), projet sans réglage de machine ; propre sous TSan |
| `tst_core` | 9 | UUID, `Result<T>`, horloges, entiers JSON exacts (A1) |
| `tst_cuenumber` | 23 | Analyse, tri naturel, unicité sans casse (A3, A4) |
| `tst_model` | 19 | Arbre, imbrication sur 8 niveaux, cycles de contenance, validation, boucles Start (A2, A5 à A8) |
| `tst_commands` | 20 | Toutes les commandes : apply/revert identiques en JSON, 100 opérations aléatoires, verrou Spectacle ; **mesure** de copie du projet à 5 000 cues (B1 à B4) ; nom automatique d'une cue Audio, Début et Fin de la zone, journal des commandes (étape 6a) |
| `tst_project` | 30 | Aller-retour complet, noms Unicode (accents, combinants, hors BMP), version future, type inconnu, fichiers corrompus, processus tué pendant l'enregistrement, chemins relatifs (C1 à C6) ; étape 7 : format 2, vrai projet au format 1 ouvert, enregistré et rouvert sans perte, chemins relatifs au dossier du projet ou absolus, « Sans titre » enregistré sous deux dossiers, dossier copié, format plus récent refusé sans toucher au fichier |
| `tst_projectbundle` | 9 | Regrouper pour l'export (étape 7b.1) : rangement par genre (Sons, Vidéos, Images, créés seulement quand utiles) ; fichier utilisé par deux cues copié une fois ; homonymes de deux dossiers et noms qui ne diffèrent que par la casse renommés « (2) », « (3) » ; copie complète identique, contenu exact du paquet, chemins tous relatifs, introuvable pointant dans le paquet, projet en mémoire inchangé, paquet déplacé rouvert ; aucun chemin de la machine dans le projet ni dans le rapport ; FAT32 (fichier creux de plus de 4 Go refusé avant la copie, caractères interdits, noms réservés, casse), exFAT, ext4, nom du paquet refusé ; dossier non vide, espace insuffisant, dossier vide accepté, parent absent ; dossier de travail à côté de la destination, annulation sans reste ; source illisible ou modifiée : erreur sans reste ; priorité basse (nice 10) ; propre sous TSan |
| `tst_listcommands` | 19 | Opérations de liste : aller-retour de chaque opération, dupliquer et coller (nouveaux UUID, cibles remappées, entre projets), regrouper une sélection discontinue, dissocier, déplacer, renuméroter (permutations, conflits), incrément, fragment JSON du presse-papiers, création depuis des fichiers (refus sans type média, trois dispositions avec un type de test), remarque d'enchaînement en entrant dans un groupe parallèle ou en sortant, Monter / Descendre (une cue, une suite, une sélection discontinue, bord du conteneur, voisine masquée), Entrer dans le groupe précédent / Sortir du groupe, refus en Mode Spectacle ; étape 7 : dépôt par genre de média (refus nommés, emplacement disparu, 4 dispositions, vraie cue Audio, tri naturel, accents), reliaison en une annulation |
| `tst_settings` | 6 | Préférences machine : aller-retour, version future et fichier corrompu jamais écrasés, mot de passe salé et vérifié, chemin par défaut, procédure de secours S1 et erreur de manipulation |
| `tst_ffmpeg_license` | 4 | FFmpeg en LGPL 2.1+ : licence de chaque bibliothèque, options de `./configure`, bibliothèques réellement chargées depuis `CUEBA_FFMPEG_ROOT`, refus d'une licence GPL / LGPL 3, d'une option interdite ou d'une autre FFmpeg (critère N1) |
| `audio-probe` (outil, hors ctest) | — | Prototype de mesure P1 à P6 ; énumération vérifiée sans son le 2026-11-22 ; mesures de lecture : procédure P3-0 |
| `tst_mixer` | 17 | Files sans verrou (bord de l'anneau, plein / vide, 2 millions d'échantillons sur deux threads), mixeur : identité, niveau, balance, niveau général avec rampe, matrice de routage, courbes de fondu exactes, démarrage à la trame 300, arrêt avec fondu (rien lu après), STOP pendant un fondu d'entrée sans saut, pause / reprise exacte, fin exacte, sous-alimentation, crêtes, écrêtage, arrêt de toutes les voix, **0 allocation dans `render`** (critères N3, N5) ; saut (`Handover`, 6b.1) : baisse et montée de 240 trames, la voix qui reprend à la trame exacte où l'autre se tait, rien lu après la baisse ; niveau, balance et fondu d'entrée continués dans le temps ; en pause (et pendant le micro-fondu de pause) sans son ; pendant un STOP : la voix qui reprend ne joue pas ; après une fin : départ immédiat ; 0 allocation avec deux sauts ; ordres groupés (K47) : Hold, départ, rendu, départ, Release : les deux voix partent à la même trame, pauses et reprises groupées aussi, sans allocation ; horloge filtrée d'une carte (50 ppm, ±300 µs de gigue : vitesse au ppm, instant à 50 µs ; saut de 100 ms) |
| `tst_audiodecode` | 27 | Fichiers fabriqués pendant le test par les encodeurs natifs de notre FFmpeg (WAV 16 / 24 / 32 bits flottant, AIFF, FLAC, AAC, Opus, Vorbis) et MP3 de `tests/data` : sondage, durée exacte à ± 1 trame, fréquence de chaque canal, rééchantillonnage 44,1 → 48 kHz, 1 / 6 / 8 canaux, zone et 3 boucles (72 000 trames, jonction sans saut), boucle infinie, positionnement exact, erreurs en français ; `Wozzie.mp3` de l'utilisateur s'il est présent (1 685 262 trames, 38,215 s) (critère N4) ; durée exacte lue dans l'en-tête (WAV, AIFF, FLAC) égale au décompte, MP3 décompté ; débuts de passe exacts, et après un positionnement (étape 6a) ; **précision d'un positionnement par format** (6b.1, balayage de fréquence, comparaison au décodage complet) : WAV 16 bits et FLAC 44,1 / 48 kHz, MP3 constant et variable 44,1 / 48 kHz (`tests/data`), AAC, Vorbis, Opus 48 kHz, 4 positions chacun : **décalage 0 et écart 0** (Opus : 6·10⁻⁸) ; zone [1 s, 2 s[ d'un MP3 en deux passes, identique au décodage complet ; rapport de vitesse 1,0001 / 0,9999 / 1 (synchronisation entre cartes) : trames en plus ou en moins à 4 près, contenu propre, trames nominales exactes ; rapport de vitesse 1,0001 / 0,9999 / 1 (synchronisation entre cartes) : trames en plus ou en moins à 4 près, contenu propre, trames nominales exactes |
| `tst_audioengine` | 18 | Moteur audio avec un backend de test (rendu piloté par le test) : lecture complète et fin exacte, contenu identique à la source, niveau −6 dB, pause / reprise, STOP avec fondu, routage vers les canaux 2-3 d'une sortie logique, refus d'une cue sur deux périphériques, démarrage à l'instant demandé (480 trames pour 10 ms), perte de sortie puis retour avec un mixeur neuf, PANIC, fichier absent ; 20 passages sans échec, propre sous TSan et ASan ; position dans la passe jouée, jonction à 5 ms près, figée en pause ; journal de la perte et du retour d'une sortie (étape 6a) ; vumètres : crête de chaque canal de sortie et de chaque cue (0,5 → −6 dBFS), écrêtage à +12 dB, saut pendant la lecture (6b.1) : à l'échantillon près, silence le plus long 3 trames (0,06 ms), plus grand saut d'échantillon 0,043 (la pente du signal), même instance, aucune fin annoncée, latence au journal ; saut en pause puis reprise exacte ; boucle infinie et de 3 passes (passe gardée, aucune passe en plus) ; refus avant le Début, au-delà de la Fin, pendant un STOP, cue arrêtée ; fondu d'entrée continué ; sortie et matrice gardées (« Retours », canaux 2-3) ; sortie perdue : position de l'échec gardée, saut refusé, relance à cette position ; crêtes remises à zéro par la lecture, écrêtages jamais ; deux départs d'un même groupe avec un rendu entre les deux : même échantillon (sortie = deux fois le fichier dès la première trame ; sans le groupe, un tampon d'écart, K47) ; deux cartes simulées (100 ppm, 3 et 11 ms de retard) : même échantillon au départ (0,12 trame) et après une minute (1,1 trame ; 288 sans correction) |
| `tst_pipewire` | 2 | **Seulement avec `CUEBA_TEST_PIPEWIRE=1`** (sinon ignoré) : vrai serveur PipeWire, sortie virtuelle créée et retirée par `pactl`, sans son. Énumération, lecture, `SCHED_RR` 20, perte signalée en 55 ms, réouverture en 132 ms, nouvelle cue jouée (critère N7) ; **chaîne complète** moteur de cues → exécuteur Audio → moteur audio → PipeWire : une cue de 300 ms se termine après 352 ms et lance la suivante en Auto-Follow |
| `tst_audioexecutor` | 9 | Exécuteur Audio avec un moteur audio de test : démarrage à l'instant logique et paramètres transmis, fin réelle → Auto-Follow, STOP avec fondu, pause / reprise transmises (fin non relevée pendant la pause), PANIC sans fondu, arrêt venu du moteur audio, erreurs avec leur message, sans moteur audio, préchargement réutilisé au GO et préparation de la suivante, cache invalidé si les paramètres changent ; propre sous TSan (critère N6) ; étape 6b.2 : déplacement transmis à la vraie instance en lecture et en pause, journal (de, à, passe, en pause), refus avec le nom de la cue (moteur audio, pré-attente, cue qui ne joue pas) ; position au journal toutes les 5 s pendant la lecture seulement (horloge simulée : rien à 4,99 s, une ligne à 5 s, 3 lignes à 15 s, rien en pause) ; « Lancer à… » : position transmise, Début, sortie et matrice inchangés, projet identique, tête de lecture immobile, refus (déjà en cours, au-delà de la Fin, avant le Début, cue sans média), sortie non reliée sans repli ; échec : position et passe retenues, aucune relance automatique (3 s), relance à la position moins 3 s dans la même passe, bornée au Début, oubliée après relance, cue modifiée, autre projet ; départs d'un GO (Auto-Continue) et d'un enchaînement dû au même instant faits dans un groupe d'ordres, toujours refermé (K47) |
| `tst_medialibrary` | 6 | Sondage en arrière-plan : durées exactes, fichier introuvable ou illisible, cache (fichier inchangé non relu, fichier remplacé relu), une heure de WAV et une heure de MP3 (l'appelant rend la main en moins de 5 ms ; sondage des deux en 1,2 s ; en-tête du MP3 : 4 157,5 s annoncées, 3 949,7 s décomptées), destruction pendant un décompte ; étape 7 : genre reconnu par le contenu (MP4 audio seul, MP4 avec vidéo, MP3 avec pochette, texte nommé .mp3, dossier), recherche par nom, extensions lisibles tirées de notre FFmpeg |
| `tst_platform` | 1 | **Seulement avec `CUEBA_TEST_LOGIND=1`** : verrou de mise en veille auprès du vrai systemd-logind, visible dans `systemd-inhibit --list` (« sleep:idle », « block »), puis relâché ; demande relâchée avant sa réponse |
| `tst_levelmeter` | 3 | Logique des vumètres : dBFS (plancher −60), montée instantanée, retombée de 20 dB/s, crête maintenue 1,5 s, témoin d'écrêtage allumé par une hausse du compteur (même entre deux relevés) et éteint seulement par la réinitialisation |
| `tst_playbacktext` | 3 | Format mm:ss.t (et h:mm:ss.t), texte de la colonne Durée, temps écoulé / restant / passage (1, n, infini, durée inconnue) |
| `tst_scheduler` | 4 | Ordre des tâches, annulation |
| `tst_media_api` | 2 | Chaque en-tête compile seul ; interfaces abstraites ; `Subscription` |
| `tst_log` | 7 | Format, transfert au gestionnaire précédent, erreur écrite avant retour, 8 threads × 2 000 messages, rotation, dossier inaccessible |
| `tst_engine` | 47 | GO, séquentiel, parallèle, imbriqués, pré/post-attente (horloge injectée **et** horloge réelle), STOP, arrêt externe qui interrompt la séquence, relance ignorée, cue désactivée, boucles, cycles, type ajouté sans toucher au moteur, Auto-Continue / Auto-Follow (règles R1 à R9, dont une cue en erreur qui n'enchaîne pas), pause / reprise (temps restant exact, pré-attente, post-attente, groupe, tout mettre en pause), redémarrage, échec avec message, PANIC transmis aux exécuteurs, préparation de la cue sous la tête de lecture, PANIC et Tout arrêter globaux (A9, D1 à D8) |
| `tst_enginehost` | 5 | Moteur dans son thread, horloge réelle, échec de GO signalé, STOP/Tout arrêter, destruction avec cues en cours ; commandes de la 6b par l'hôte (refus par `operationFailed`, « Lancer à… », déplacement) |
| `tst_mainwindow` | 68 | Titre et état modifié, **chaque élément de menu a une action** (E2, partie automatisable), création/édition/annuler, Espace et Échap sans effet dans un champ de saisie, GO qui avance la sélection, groupes, cibles, suppression, fichiers, modes Édition / Spectacle (verrou par chaque voie, bascule sans arrêt, mot de passe, procédure S1), commandes générales, états visibles, liste complète (menu contextuel, copier-coller, renuméroter, filtre), glisser-déposer par le modèle de la vue (déplacer, entrer et sortir d'un groupe, copie avec annuler/rétablir, refus, filtre actif, cues et groupe en cours, cibles Démarrer et Arrêter conservées après déplacement), raccourcis enregistrés appliqués (GO sur Entrée hors saisie, PANIC sur F11 partout) ou remplacés par les valeurs par défaut s'ils sont invalides, chaque entrée du catalogue portée par une action, préférences appliquées tout ou rien et relues, Monter / Descendre / Entrer / Sortir sur la sélection, mot de passe changé seulement avec l'actuel et indicateur, F12 saisi dans la boîte sans déclencher PANIC, écriture des préférences impossible (dossier en lecture seule, dossier impossible à créer, écriture interrompue par `RLIMIT_FSIZE`) sans aucun changement en mémoire, mot de passe / empreinte / sel absents du journal, Ctrl+Z/X/C/V dans un champ de saisie limités au texte, raccourcis de liste sans effet dans quatre champs, PANIC toujours actif (K18, touches envoyées par la fenêtre comme un vrai clavier), états pré-attente / post-attente, Tout arrêter et Précédente / Suivante en Spectacle, cue Audio de bout en bout avec un moteur audio de test (création, fichier choisi dans l'inspecteur et annulable, GO, pause / reprise en Spectacle, fin), sans moteur audio (message clair), sortie choisie dans Préférences › Audio (patch appliqué, enregistré, relu, verrouillé en Spectacle), **mesures** à 5 000 cues (modification, filtre, dépôt, Monter / Descendre, inspecteur) ; étape 6a : saisie validée sur chaque chemin, veille bloquée en Spectacle, colonne Durée, progression et cible du transport, Début et Fin dans l'inspecteur, GO pendant le sondage d'une heure de MP3, vumètres (sorties, cue, cible, témoin persistant, réinitialisation en Spectacle) ; étape 7 : Enregistrer sous deux fois, copie .v1.bak, dépôt réel de fichiers (un, plusieurs, refus, page web, groupe réduit, Spectacle), fichiers introuvables et reliaison, filtre de « Choisir… » ; étape 7b.2 : Regrouper pour l'export depuis la fenêtre avec la vraie bibliothèque multimédia (paquet créé dans le dossier choisi au nom du projet, vidéo rangée dans medias/Vidéos, homonymes, introuvable, projet ouvert inchangé, paquet rouvert), **mot de passe du Mode Spectacle et patch audio absents du paquet** (empreinte et sel en brut, hexadécimal et base64, identifiant du périphérique), aucun chemin de la machine ; refus en Mode Spectacle dans la logique et action désactivée ; FAT32 : fichier de plus de 4 Go refusé avant la copie ; des cues jouent : avertissement, puis annulation sans reste, la cue joue toujours | ; étape 6b.3 : barre de saut (un seul saut au relâchement, à la moitié de la passe : 0,75 s ; Échap pendant le glissement, passée par la fenêtre comme un vrai clavier : annulé et « Tout arrêter » non déclenché, alors qu'il l'est hors glissement ; sans la protection, le test échoue), « Aller à » (Entrée, saisie illisible, refus du moteur), cible changée pendant la saisie (refus, rien n'est fait), Mode Spectacle (permis), verrou de la barre en Spectacle (rien sans le cadenas, un seul saut après, « Aller à » non concerné, plus de verrou en Édition), « Lancer à… » (position transmise, Début et projet inchangés, historique d'annulation inchangé, annulé : rien), « Relancer à 00:00.7… » (bouton visible, infobulle sur la latence, jamais automatique, 0,2 s avant, permis en Spectacle, position oubliée après) ; 60 actions de menu
| `tst_shortcuts` | 5 | Catalogue des raccourcis : identifiants uniques, valeurs par défaut sans conflit, lecture et enregistrement des écarts (identifiant inconnu conservé), conflits (y compris préfixe), règles de la portée « partout », raccourcis obligatoires, séquence illisible (L2) |
| `tst_preferencesdialog` | 4 | Boîte Préférences : champs remplis depuis les préférences, vraie saisie d'une touche, conflit qui désactive Valider, « Par défaut », « Aucun », « Tout rétablir », touches secondaires gardées, mot de passe (confirmation, actuel, retrait), refus qui laisse la boîte ouverte (L2, H4) | ; case « Verrouiller la barre de saut en Mode Spectacle » (non cochée par défaut, lue et rendue, 6b.3)
| `tst_inspector` | 7 | Sections Général, Minutage et enchaînement, Notes et section du type ; modifications par la couche de commandes, annuler/rétablir, numéro en double refusé, lecture seule en Spectacle et pour un type inconnu, saisie en attente validée avant le Spectacle, règle d'enchaînement après un déplacement et un passage séquentiel ↔ parallèle |

### Mesures (2026-11-22, fin de phase 2, Linux Mint 22, machine non chargée)
| Mesure | Debug | Release | Seuil du test |
|---|---|---|---|
| Pré-attente de 20 ms sur l'horloge réelle, écart maximal sur 100 essais (D5) | ≈ 80 µs | 74 µs | < 5 ms |
| Copie immuable d'un projet de 5 000 cues (médiane / max sur 30) | 2,8 / 4,5 ms | 0,7 / 1,7 ms | médiane < 200 ms |
| Modification d'une cue jusqu'à la liste reconstruite, 5 000 cues (médiane / max sur 20) | 40 / 42 ms | 8,9 / 9,6 ms | médiane < 500 ms (critère M2 : < 50 ms en Release) |
| Dépôt (déplacement) jusqu'à la liste reconstruite, 5 000 cues (médiane / max sur 20) | 43 / 43 ms | 7,5 / 7,8 ms | médiane < 500 ms |
| Filtre (recherche) sur 5 000 cues (médiane / max sur 10) | 8,8 / 13,2 ms | 4,2 / 4,4 ms | médiane < 500 ms (critère M2 : < 50 ms en Release) |
| Monter / Descendre au clavier, 5 000 cues, jusqu'à la liste reconstruite (médiane / max sur 20) | 40 / 42 ms | 7,1 / 8,2 ms | médiane < 500 ms |
| Inspecteur, 5 000 cues : changement de sélection (inspecteur rempli) (médiane / max sur 20) | 0,1 / 0,3 ms | 0,03 / 0,14 ms | médiane < 500 ms |
| Inspecteur, 5 000 cues : modification du nom jusqu'à la liste reconstruite (médiane / max sur 20) | 40 / 42 ms | 9,4 / 9,9 ms | médiane < 500 ms |
| Attente de 60 ms dans le thread moteur, fin reçue par le thread de l'interface | 60,5 ms | 60,5 ms | < 80 ms |

Les seuils sont volontairement larges : ils détectent une régression grossière, pas une performance fine.

## Procédures manuelles

Elles demandent un vrai serveur d'affichage. **À exécuter par l'utilisateur** (Linux Mint 22, X11), sans matériel spécifique.

### P0-1 — Ouverture de la fenêtre
1. Compiler (voir `BUILD_INSTRUCTIONS.md`), lancer `./build/src/app/cueba-libre`.
2. Attendu : la fenêtre « Sans titre — Cueba - Libre » s'ouvre ; la fermeture quitte le processus sans erreur.
Résultat : **réussi** (validé par l'utilisateur le 2026-11-21, fenêtre de phase 0).

### P1-1 — Fichiers (critère C7)
1. Cue › Nouvelle cue Mémo (Ctrl+1), puis Nouvelle cue Attente (Ctrl+2). Attendu : cues « 1 » et « 2 », titre suivi de « * ».
2. Fichier › Enregistrer (Ctrl+S). Attendu : boîte « Enregistrer le projet sous » ; saisir `essai` dans un dossier de test ; le fichier `essai.cueba` est créé, le titre devient « essai — Cueba - Libre » sans « * ».
3. Modifier le nom de la cue 1 (double-clic sur la colonne Nom), puis Fichier › Nouveau (Ctrl+N). Attendu : demande « modifications non enregistrées » ; « Annuler » ne change rien ; « Ne pas enregistrer » donne un projet vide.
4. Fichier › Ouvrir (Ctrl+O), choisir `essai.cueba`. Attendu : les 2 cues reviennent, sans la modification de l'étape 3.
5. Fichier › Enregistrer sous (Ctrl+Maj+S) sous `essai2` dans le même dossier. Attendu : nouveau fichier, titre « essai2 ».
6. Ouvrir un fichier texte renommé en `.cueba`. Attendu : message « Ouverture impossible » en français, le projet ouvert reste inchangé.
7. Modifier une cue, puis fermer la fenêtre. Attendu : demande d'enregistrement ; « Annuler » garde la fenêtre ouverte.

Résultat : **réussi** (exécuté par l'utilisateur le 2026-11-22, Linux Mint 22, X11).

### P1-2 — Exploitation au clavier
1. Créer une cue Attente, mettre sa durée (colonne Action) à `10`. Sélectionner la cue, appuyer sur Espace. Attendu : la ligne passe « En cours » (fond vert), la sélection passe à la cue suivante (ou se vide en fin de liste).
2. Pendant l'attente, double-cliquer sur un nom, taper des espaces puis Échap. Attendu : les espaces s'écrivent, aucun GO ; Échap annule la saisie et **ne déclenche pas** PANIC.
3. Cliquer dans la liste, appuyer sur Échap. Attendu : PANIC, tout s'arrête en fondu.
4. Exécution › Tout arrêter et Arrêter la sélection ne sont actifs que si des cues tournent.
5. Fermer la fenêtre pendant qu'une cue tourne. Attendu : demande de confirmation avant d'arrêter les cues.

Résultat : **réussi** (exécuté par l'utilisateur le 2026-11-22, Linux Mint 22, X11).

### P1-3 — Revue de l'interface (critère E2)
Parcourir chaque menu. Attendu : tout est en français ; chaque élément actif agit réellement ; les éléments sans objet sont grisés (Annuler sans historique, Supprimer sans sélection, Mettre dans le groupe précédent sans groupe juste au-dessus, GO sans cue sélectionnée).

Résultat : **réussi** (exécuté par l'utilisateur le 2026-11-22, Linux Mint 22, X11).

### P2-1 — Mode Spectacle visible et sans interruption (phase 2, étape 5)
1. Créer une Attente de 30 s et la lancer avec Espace.
2. Mode › Passer en Mode Spectacle. Attendu : bandeau orange « MODE SPECTACLE », cadre orange autour de la liste, titre « [SPECTACLE] … » ; l'attente continue.
3. Essayer : double-clic sur un nom, Suppr, Ctrl+1, Ctrl+Z. Attendu : rien ne change ; les menus d'édition sont grisés.
4. Espace (GO), Échap (PANIC), F12 (Tout arrêter) : actifs.
5. Mode › Mot de passe… est grisé. Revenir en Mode Édition : retour immédiat sans mot de passe.
6. Définir un mot de passe, repasser en Spectacle, essayer de revenir avec un mot de passe faux (refus), puis le bon.
Résultat : **réussi** (exécuté par l'utilisateur le 2026-11-22, Linux Mint 22, X11).

### P2-2 — Thème, panneaux et commandes générales (phase 2, étape 6)
1. Lancer l'application. Attendu : thème sombre, panneau « Commandes générales » en haut (GO, Arrêter la sélection, Tout arrêter, PANIC, Cue précédente, Cue suivante), icône par type de cue dans la colonne Type.
2. Créer Mémo, Attente (30 s), Arrêter. Sélectionner l'attente : marque ▶ dans la colonne Numéro, « Prochaine : 2 ». Cliquer GO : ligne verte « En cours », « 1 cue en cours ».
3. Lancer la cue Arrêter sans cible valide (supprimer sa cible d'abord) : « Échec » en rouge, infobulle avec le message, « Dernière erreur » dans le panneau.
4. Affichage › Commandes générales : masquer, déplacer le panneau (en bas par exemple), quitter, relancer. Attendu : la disposition est retrouvée.
5. Cue précédente / suivante : sautent les cues désactivées.
Résultat : **réussi** (exécuté par l'utilisateur le 2026-11-22, Linux Mint 22, X11).

### P2-3 — Liste complète (phase 2, étape 7)
1. Créer 5 cues. Clic droit sur une sélection : couper, copier, coller, dupliquer, supprimer, regrouper, dissocier, renuméroter, couleur, activer/désactiver, mettre dans un groupe / sortir, développer/réduire tout. Chaque entrée agit, et Ctrl+Z l'annule en une étape.
2. Copier des cues, Fichier › Nouveau, Coller : les cues arrivent avec de nouveaux identifiants ; les cibles absentes sont retirées avec un message dans la barre d'état.
3. Couleur : pastille devant le nom et teinte légère de la ligne.
4. Recherche (Ctrl+F) : « ete » ne trouve pas « été » ; un groupe contenant une cue trouvée reste affiché. Filtre par type.
5. Avec un filtre qui masque la cue suivante : GO, puis regarder « Prochaine » (cue masquée) ; GO lance bien cette cue.
6. En Mode Spectacle : le menu contextuel n'offre plus que Copier et Développer/Réduire.
Résultat : **réussi** (exécuté par l'utilisateur le 2026-11-22, Linux Mint 22, X11).

### P2-4 — Inspecteur (phase 2, étape 8)
1. Sélectionner une cue : l'inspecteur (à droite) montre Général, Minutage et enchaînement, Notes, et la section du type (Attente : durée ; Groupe : mode et passages ; Démarrer/Arrêter : cibles).
2. Modifier chaque champ (Entrée ou changement de focus pour valider) ; la liste suit ; Ctrl+Z annule champ par champ ; la saisie des notes s'annule en une seule étape.
3. Saisir un numéro déjà pris : message dans la barre d'état, le champ reprend l'ancienne valeur.
4. Enchaînement : la règle affichée change selon le choix, et selon que la cue est dans un groupe séquentiel ou parallèle.
5. Cue Arrêter : ajouter des cibles par numéro, en retirer.
6. Sélection multiple : « n cues sélectionnées ». Mode Spectacle : tous les champs grisés.
7. Taper une note puis passer aussitôt en Mode Spectacle : la note est gardée.
Résultat : **réussi** (exécuté par l'utilisateur le 2026-11-22, Linux Mint 22, X11).

### P2-5 — Glisser-déposer (phase 2, étape 9)
Les tests automatiques passent par le modèle de la vue ; le geste réel à la souris n'est vérifié qu'ici.
1. Réordonner à la souris : la ligne d'insertion est visible et la cue arrive à l'endroit indiqué.
2. Déposer sur un groupe déplié, puis sur un groupe réduit (à la fin du groupe), puis entre ses enfants ; ressortir une cue d'un groupe.
3. Sélectionner trois cues non contiguës (Ctrl+clic) et les glisser : leur ordre relatif est conservé ; Ctrl+Z annule tout en une fois, Édition › Rétablir le refait.
4. Ctrl + glisser : curseur « + », copie à l'endroit du dépôt, message en barre d'état si un numéro change ; Ctrl+Z retire la copie.
5. Glisser un groupe dans l'un de ses sous-groupes : curseur interdit, rien ne change.
6. Glisser un fichier audio depuis le gestionnaire de fichiers : message de refus en français (barre d'état et boîte), rien n'est créé.
7. Avec une recherche active : glisser une cue visible entre deux cues visibles ; effacer la recherche et vérifier qu'elle est juste avant la cue visible suivante.
8. Lancer une Attente longue, puis la déplacer : elle continue jusqu'au bout.
9. Mode Spectacle : aucune ligne ne se glisse ; un fichier déposé est refusé.
Résultat : **réussi**, étapes 1 à 9, y compris l'étape 7 avec une recherche active (exécuté par l'utilisateur le 2026-11-22, Linux Mint 22, X11). Couvre les critères GD1, GD2 et GD4.

### P2-6 — Raccourcis, Préférences et mot de passe (phase 2, étape 10)
Les tests automatiques passent sur la plateforme offscreen ; le vrai clavier et le bureau Cinnamon ne sont vérifiés qu'ici.
1. Édition › Préférences… (et Ctrl+virgule) : trois onglets, Général, Raccourcis, Mode Spectacle ; textes en français, rien de coupé.
2. Raccourcis : cliquer dans la case de GO, appuyer sur Entrée : la case affiche « Return » ou « Entrée ». Valider. Dans la liste, Entrée fait GO et Espace ne fait plus rien ; dans le champ du nom d'une cue, Entrée valide la saisie sans GO.
3. Mettre Ctrl+D sur GO : le conflit avec « Dupliquer » s'affiche en rouge et Valider est grisé. « Par défaut » sur la ligne le fait disparaître.
4. Mettre une lettre sur PANIC : message « empêcherait de saisir » ; mettre F11 : accepté. Valider, puis taper F11 dans le champ de recherche pendant qu'une Attente tourne : PANIC. Maj+Échap n'agit plus.
5. Dans la boîte, taper Maj+F12 et Maj+Échap dans une case de raccourci : la touche s'inscrit, rien n'est arrêté.
6. « Rétablir tous les raccourcis par défaut », Valider, fermer puis relancer l'application : Espace refait GO, Échap refait PANIC.
7. Sur le clavier AZERTY : Alt+Haut et Alt+Bas (Monter / Descendre), Alt+Droite (Mettre dans le groupe précédent) et Alt+Gauche (Sortir du groupe), sur une cue puis sur une sélection de plusieurs cues, dans la liste et dans un groupe. Aucune ne doit demander AltGr, et Cinnamon ne doit intercepter aucune de ces touches.
8. Mot de passe : onglet Mode Spectacle, définir « essai » (deux saisies). L'indicateur « Mot de passe Spectacle actif » apparaît en bas à droite, lisible. Passer en Spectacle : le bandeau mentionne la sortie protégée et le menu indique « (mot de passe) ».
9. Revenir en Édition avec « essai ». Mode › Mot de passe du Mode Spectacle… ouvre l'onglet Mode Spectacle. Saisir un mauvais mot de passe actuel et un nouveau : refus, la boîte reste ouverte, rien ne change. Puis le bon et « Retirer le mot de passe » : l'indicateur disparaît.
10. En Mode Spectacle : Édition › Préférences… est grisé.
Résultat : **réussi** (exécuté par l'utilisateur le 2026-11-22, Linux Mint 22, X11, clavier AZERTY). Couvre L2.

### P3-0 — Prototype `audio-probe` : choix de la bibliothèque audio (phase 3, étape 1, critères P1 à P6)
Outil en ligne de commande, hors de l'application : `build/tools/audio-probe/audio-probe` (dans les commandes ci-dessous, `audio-probe` désigne ce chemin). Il joue des **sinusoïdes à −14 dBFS** : **baissez le volume du système vers 20 % avant chaque essai**, et ne gardez pas le casque sur les oreilles pendant les essais longs. Chaque périphérique a sa propre hauteur : le premier `--device` joue 440 Hz, le deuxième 660 Hz.

Constats déjà faits le 2026-11-22, par l'énumération seule et sans aucun son :
- le backend PulseAudio voit les 3 sorties de `pactl list short sinks` ;
- le JACK de miniaudio n'expose qu'un « Default Playback Device » ;
- l'ALC897 analogique n'est pas une sortie PipeWire tant que la carte est en profil numérique (IEC958).

0. **Préparation.**
   - Si des haut-parleurs ou un casque sont branchés sur la prise analogique : `pavucontrol` › onglet Configuration › « Family 17h/19h HD Audio Controller » › profil « Stéréo analogique ».
   - Vérifier ensuite avec `pactl list short sinks` qu'une sortie `analog-stereo` existe.
   - Fermer les applications qui jouent du son.
1. **P1, énumération** (1 min). Joindre les fichiers produits :
   ```
   audio-probe list --backend all --report ~/p1-miniaudio.json
   pw-jack audio-probe list --backend jack --report ~/p1-jack.json
   pactl list short sinks > ~/p1-pactl.txt ; aplay -l > ~/p1-aplay.txt ; pw-cli ls Node > ~/p1-pwcli.txt
   ```
2. **P2 et P6, deux sorties pendant 30 min à 256 trames** (critère : 0 xrun).
   - Dans un second terminal, lancer `pw-top` et noter la colonne **ERR** des deux flux « audio-probe » au début et à la fin.
   - Commande :
     ```
     audio-probe play --backend pulse --device "Razer" --device "analog" --period 256 --seconds 1800 --report ~/p2-256.json
     ```
   - Sans sortie analogique, remplacer `"analog"` par `"HDMI"` (ou une autre sortie écoutable).
   - Pendant l'essai, écouter les deux sorties : chacune doit jouer sa propre hauteur, sans coupure ni craquement.
3. **P2 à 128 trames, pour information** (10 min) : même commande avec `--period 128 --seconds 600 --report ~/p2-128.json`, avec `pw-top` à côté.
4. **P3, 8 canaux** (1 min, **silencieux** : la sortie est un périphérique virtuel).
   - Créer un périphérique PipeWire virtuel de 8 canaux :
     ```
     pactl load-module module-null-sink sink_name=cueba_test8 channels=8 channel_map=front-left,front-right,front-center,lfe,rear-left,rear-right,side-left,side-right sink_properties=device.description=Cueba-Test-8-canaux
     ```
   - La commande affiche un numéro de module : le noter.
   - Lancer la mesure :
     ```
     audio-probe multichannel --backend pulse --play "Cueba-Test-8" --record "Monitor of Cueba-Test-8" --report ~/p3-pulse.json
     ```
   - L'outil analyse lui-même chaque canal et affiche « RÉUSSI » ou « ÉCHEC ».
   - Puis retirer le périphérique virtuel : `pactl unload-module <numéro>`.
   - Si vous avez une interface de plus de 2 canaux, refaire la mesure avec elle, en remplaçant les noms.
5. **P4, charge** (5 min) :
   ```
   audio-probe play --backend pulse --device "Razer" --voices 32 --period 256 --seconds 300 --report ~/p4.json
   ```
   À relever : « callback max … % de la période ». Le critère est < 50 %.
6. **P5, débranchement** (5 min) :
   - Lancer :
     ```
     audio-probe play --backend pulse --device "Razer" --device "analog" --seconds 300 --report ~/p5.json
     ```
   - Vers 60 s, **débrancher** la Razer. Noter si sa sinusoïde (440 Hz) **passe sur une autre sortie** ou se tait.
   - Vers 120 s, la **rebrancher**.
   - Laisser finir. L'outil affiche « DISPARU », « RÉAPPARU » et « rouvert » avec les instants. Vérifier que l'autre sortie n'a eu aucun callback en retard.
7. **JACK servi par PipeWire, pour comparer** (5 min) :
   ```
   pw-jack audio-probe play --backend jack --device 0 --period 256 --seconds 300 --report ~/p2-jack.json
   ```
8. **À me renvoyer** :
   - les fichiers `~/p1-*`, `~/p2-*.json`, `~/p3-pulse.json`, `~/p4.json` et `~/p5.json` ;
   - les valeurs ERR de `pw-top` ;
   - ce que vous avez entendu (coupures, craquements, son déplacé au débranchement) ;
   - les périphériques réellement écoutables.

Résultats du 2026-11-22, miniaudio 0.11.26, Linux Mint 22, PipeWire 1.0.5. P1 et P3 ont été exécutés par Claude (sans son) ; P2, P4 et P5 par l'utilisateur, une étape à la fois. Rapports dans `~/cueba-mesures/`.

| # | Seuil | Mesure | Résultat |
|---|---|---|---|
| P1 | 100 % des sorties, rien d'inventé | PulseAudio : 3/3 sorties de `pactl`. ALSA : les 11 sorties d'`aplay -l`, plus 6 entrées HDMI fantômes (`:0,0`…`:2,2`). JACK : périphérique « par défaut » seulement | Réussi (PulseAudio) |
| P2 | 0 xrun, 256 trames, 30 min | 0 message de sous-alimentation, rien d'audible ; 3 callbacks en retard par sortie (trou max **78 ms** Razer, 35 ms HDMI, soit plusieurs périodes manquées) ; PipeWire impose 384 trames ; callback en **priorité normale** (`SCHED_OTHER`) ; valeurs ERR de `pw-top` **non relevées** | **Non concluant** |
| P3 | séparation ≥ 40 dB | 77 à 79 dB, −12 dBFS sur chaque canal, **après** `config.pulse.channelMap = ALSA` (par défaut : canaux remixés) | Réussi (réglage obligatoire) |
| P4 | callback < 50 % de la période | 32 voix : 0,23 ms max (4,3 % de 256 trames) | Réussi |
| P5 | détection ≤ 2 s, réouverture ≤ 5 s | disparition vue < 0,25 s, autre sortie intacte ; **aucune notification d'arrêt, `ma_device_uninit` bloqué indéfiniment** (attente sans fin de l'opération « cork »), réouverture impossible. Reproduit sans son avec une sortie virtuelle retirée puis recréée | **Échec** |
| P6 | mesure | Razer −25,1 ppm, HDMI NVIDIA −9,2 ppm ; écart 15,9 ppm = 57 ms par heure | Mesuré |

Conséquence prévue par le plan : miniaudio échoue sur P5, donc RtAudio est prototypé à son tour.

**Le blocage de P5 est connu chez miniaudio** : ticket [#881](https://github.com/mackron/miniaudio/issues/881) (2024, PipeWire), « débrancher un périphérique pendant la lecture provoque un interblocage ».
- Le thread de miniaudio reste bloqué dans `pa_mainloop_iterate`, et `ma_device_uninit` attend ce thread.
- Un correctif, une boucle non bloquante activée par `pulse.blockingMainLoop`, a été essayé puis retiré en octobre 2024, parce qu'il provoquait des craquements avec les petits tampons.
- Le ticket a été fermé en janvier 2025 comme « erreur de PipeWire ».
- Il n'y a aucun contournement propre en 0.11.26.
- La branche non publiée `dev-0.12` de miniaudio ajoute un backend PipeWire natif (ticket #1104).

#### Comparaison des trois candidats, mesures silencieuses du 2026-11-22 (Claude, sorties virtuelles PipeWire)
Outils : `audio-probe` (miniaudio 0.11.26), `audio-probe-rtaudio` (RtAudio 6.0.1), `audio-probe-pipewire` (libpipewire 1.0.5). P5 est simulé : une sortie virtuelle A est retirée à 6 s et recréée à 12 s, pendant qu'une sortie B continue.

| Critère | miniaudio (PulseAudio) | RtAudio (PulseAudio) | RtAudio (JACK via `pw-jack`) | PipeWire natif |
|---|---|---|---|---|
| P1, énumération | 3/3 sorties, noms PipeWire | 3/3, nommées par carte (« HDA NVidia ») | 3/3, noms PipeWire, mais des **applications** (Firefox) parmi les périphériques | 3/3 + entrées, noms et classes PipeWire exacts, rien d'inventé |
| P1, ALSA (même bibliothèque) | 11/11 + 6 entrées HDMI fantômes | 10/11 (Razer absente, occupée par PipeWire), aucune fantôme | — | sans objet |
| P3, 8 canaux | réussi **seulement** avec `pulse.channelMap = ALSA` (par défaut : remixé) | **échec** : ouverture refusée au-delà de 6 canaux (aucune carte de canaux passée) | **réussi** (72 à 74 dB), un port par canal | **réussi** (71 à 73 dB), positions explicites |
| P5, détection | 0,25 s, par interrogation de la liste ; aucune notification | 0,1 s, par interrogation ; aucune erreur signalée | 0,1 s, par interrogation ; aucune erreur signalée | **0,01 s, notification du registre** et état d'erreur « target not found » |
| P5, réouverture | **impossible** : `ma_device_uninit` bloqué | 0,3 s | 0,3 s | **0,3 ms** |
| P5, l'autre sortie | continue | continue, 0 sous-alimentation | continue, 0 sous-alimentation | continue (état « streaming » sans interruption) |
| Ordonnancement du callback (mesuré) | normal (`SCHED_OTHER`) | normal | normal | normal, **bien que** rtkit annonce l'accord (voir K21) |
| P4, P2 (vous) | P4 réussi ; P2 non concluant | non mesuré | non mesuré | non mesuré |

### P3-1 — Débranchement réel de la Razer avec le moteur PipeWire (critère P5 réel, N7)
À exécuter une étape à la fois, en suivant les messages de Claude. Avant chaque étape : **volume du système vers 20 %**, et **casque retiré des oreilles** (posé à côté).
1. Lancer l'application :
   ```
   cd "<dossier du dépôt>" && ./build/src/app/cueba-libre
   ```
   Puis Édition › Préférences… › onglet **Audio** › « Razer BlackShark V2 X USB Stéréo analogique » › Valider.
2. Cue › Nouvelle cue Audio. Dans l'inspecteur : Fichier › Choisir… › `~/Documents/Coding/Wozzie.mp3` ; Lectures : ∞ (0). Sélectionner la cue, GO (Espace). On doit entendre la musique dans le casque posé, en boucle.
3. Débrancher le câble USB de la Razer. Attendu :
   - la cue passe en « Échec », avec l'infobulle « Sortie … perdue » ;
   - l'application ne plante pas ;
   - la musique **ne passe pas** sur l'écran.
4. Rebrancher la Razer. Attendu : l'ancienne cue reste en « Échec » et la musique ne reprend pas d'elle-même. Faire GO sur la même cue : la musique revient dans le casque.

Résultat (2026-11-22, Linux Mint 22, Razer BlackShark V2 X USB réelle, exécuté par l'utilisateur) : **réussi**.
| Étape | Observé |
|---|---|
| 1 | Les 3 sorties réelles sont listées : « Family 17h/19h HD Audio Controller Stéréo numérique (IEC958) », « HDA NVidia Digital Stereo (HDMI 2) », « Razer BlackShark V2 X USB Stéréo analogique », chacune avec 2 canaux. Aucune erreur. |
| 2 | Musique entendue dans la Razer ; État « En cours ». |
| 3 | Débranchement : État « Échec », message de perte, aucun son ailleurs, aucun plantage. |
| 4 | Rebranchement : pas de reprise automatique ; après GO, la musique revient et la cue repasse « En cours ». |

Défauts relevés pendant l'essai, corrigés depuis, chacun avec un test qui le reproduit :
- le message montrait l'identifiant technique du nœud et le texte brut de PipeWire (« target not found ») ; il affiche maintenant le nom lisible de la sortie, et le détail technique ne va plus qu'au journal (`tst_audioengine`, `tst_pipewire`) ;
- « Dernière erreur » débordait sur les boutons ; le texte tient maintenant sur une ligne, coupé par « … », et le texte complet est dans l'infobulle (`tst_mainwindow::lastErrorStaysOnOneLine`) ;
- journal, 22:20:56 : un GO juste après le rebranchement a échoué (« La lecture a déjà commencé »). L'instance préparée d'avance avait échoué avec la sortie, et elle était quand même réutilisée. Désormais, seule une instance encore prête est réutilisée ; une instance en échec renvoie sa vraie cause (`tst_audioexecutor::playheadPreloadsAndGoReusesIt`, `tst_audioengine::lostOutputStopsItsCuesAndComesBackEmpty`) ;
- journal, 22:21:30 à 22:22:09 : la cue réglée à ∞ s'est arrêtée au bout de 38,2 s, la durée exacte de Wozzie.mp3. La valeur tapée dans « Lectures » ne se validait qu'en quittant le champ, et le bouton GO ne prend pas le focus. Désormais, GO, Redémarrer, Enregistrer et Enregistrer sous valident d'abord la saisie en cours de l'inspecteur (`tst_mainwindow::pendingInspectorEditIsCommittedBeforeGo`). Le décodeur, lui, boucle correctement (`tst_audiodecode::infiniteLoopOverWholeFile`, WAV et MP3).

Revérification après ces corrections (2026-11-23, Linux Mint 22, Razer réelle, exécutée par l'utilisateur) : **réussie**, et close.
- Boucle infinie entendue : la cue a joué 79 s sans s'arrêter (22:43:43 → 22:45:02, arrêt manuel).
- Débranchement pendant la lecture de « 2 Wozzie » : la lecture s'arrête, et rien ne repart au rebranchement. Après une nouvelle sélection et un GO, la lecture reprend. D'après le journal :
  - 07:55:20.859 : `cueba.audio` « Sortie « Razer BlackShark V2 X USB Stéréo analogique » perdue (…) », avec le détail technique de PipeWire (« target not found ») dans le journal seulement ;
  - 07:55:20.866 : cue en erreur, message affiché « Sortie « Razer BlackShark V2 X USB Stéréo analogique » perdue (débranchée ou retirée). », soit 7 ms plus tard ;
  - 07:55:24.802 : « revenue : rouverte (mixeur neuf, aucune cue ne reprend d'elle-même) » ;
  - 07:55:36.187 : nouveau GO, lecture.
- Le message tient sur une ligne : il est tronqué par « … » si nécessaire, et le texte complet est dans l'infobulle. C'est vérifié par `tst_mainwindow::lastErrorStaysOnOneLine` ; l'utilisateur n'a signalé aucun débordement.
- Aucun son sur une autre sortie : l'utilisateur dit seulement que la lecture s'arrête. Le flux est ouvert avec `node.dont-reconnect` et ne peut pas être déplacé vers une autre sortie, ce qui concorde.
- Défaut mineur relevé dans le journal et corrigé : la ligne « lecture de » indiquait « Cue « 2 » » au lieu du libellé complet « 2 Wozzie ».

### P3-2 — Durée, progression, cible et veille (phase 3, étape 6a, avant les vumètres)
À exécuter une étape à la fois, en suivant les messages de Claude. Avant chaque étape : **volume du système vers 20 %**, et **casque retiré des oreilles**. Sortie : la Razer, choisie dans Préférences › Audio.
1. Nouvelle cue Audio, fichier `~/Documents/Coding/Wozzie.mp3`. Attendu : le nom devient « Wozzie » ; la colonne Durée passe de « sondage… » à « 00:38.2 ».
2. Lectures : 3, puis GO. Attendu : Durée « 3 × 00:38.2 » ; dans État, « En cours », le temps écoulé et le restant, « passage 1/3 », et une barre fine qui avance ; dans le panneau, « Cible : 1 Wozzie » en grand, les mêmes temps et une barre verte.
3. Mettre en pause, puis reprendre. Attendu : les temps se figent en pause (barre orange), puis repartent du même endroit.
4. Lectures : ∞ (nouvelle cue ou après arrêt), GO, attendre 40 s. Attendu : « passage 2/∞ », et le temps écoulé repart de 00:00.
5. Arrêt, fin et sélection : après un arrêt, la cible affiche « arrêtée à … » ; un clic sur une autre ligne (ou sur la ligne déjà sélectionnée) ramène « Sélection : » atténuée, avec la durée et 00:00.0. Deux cues en même temps : la cible ne change pas d'elle-même ; le choix dans la liste déroulante du panneau la change.
6. Passer en Mode Spectacle. Attendu : « Veille bloquée » dans la barre d'état. Dans un terminal : `systemd-inhibit --list` montre une ligne « Cueba - Libre … sleep:idle … block ». Revenir en Édition : la ligne disparaît.

Résultat (2026-11-23, Linux Mint 22, Razer réelle, exécuté par l'utilisateur) : **réussi** (étapes 1 à 6).
| Étape | Observé |
|---|---|
| 1 | Nom « Wozzie » ; Durée « sondage… », puis « 00:38.2 » |
| 2 | Durée « 3 × 00:38.2 » ; musique entendue ; temps de la colonne État qui avancent. Deux défauts du panneau ont été relevés : « (terminée) » affiché après un arrêt, et l'ancienne cible restée affichée avant un GO. Ils sont corrigés, avec un test (`durationProgressAndTransportTarget`) |
| 3 | Temps figés en pause, reprise au même endroit, aucun clic ; barre orange en pause, verte en lecture |
| 4 | Zone Début 00:10.0 / Fin 00:15.0 en boucle infinie : Durée « ∞ (passe de 00:05.0) » ; le même passage de 5 s se répète sans clic à la jonction ; « passage 2/∞ », « 3/∞ », « 4/∞ » ; barre verte |
| 5 | Arrêt : « arrêtée à … » et barre grise ; retour à « Sélection : » atténuée ; deux cues : la cible reste la première ; changement de cible par la liste déroulante |
| 6 | « Veille bloquée » affichée, puis retirée ; `systemd-inhibit --list` en Spectacle : « Cueba - Libre 1000 <utilisateur> <pid> cueba-libre sleep:idle Mode Spectacle block » ; rien après le retour en Édition |

Remarque de l'utilisateur, conforme au fonctionnement prévu : après un GO, la sélection suit la tête de lecture, et « Mettre en pause la sélection » demande donc de resélectionner la cue qui joue. Les commandes qui viseront la cible du transport arrivent en 6b.

Non vérifié : que la mise en veille automatique de Cinnamon respecte le blocage (procédure P3-4, à passer avant le premier spectacle).

### P3-3 — Vumètres (phase 3, étape 6a)
À exécuter une étape à la fois, en suivant les messages de Claude. Avant chaque étape : **volume du système vers 20 %**, et **casque retiré des oreilles** (posé à côté). L'essai d'écrêtage pousse le niveau de la **cue** (signal numérique au-delà de 0 dBFS, écrêté). Avec le volume du système à 20 % et le casque posé, ce que l'on entend reste modéré : le volume du système agit après l'application.
1. Vumètres au repos : sortie Razer choisie, aucune cue en cours. Attendu : deux barres verticales vides à droite des boutons, avec « Razer… » dessous, et des témoins éteints.
2. Lecture de Wozzie.mp3 à 0 dB. Attendu : les deux barres et le vumètre de la cue (colonne Niveau, panneau) bougent avec la musique ; un trait blanc (crête maintenue) reste environ 1,5 s puis redescend ; aucun témoin rouge.
3. Écrêtage, en sécurité : volume du système à 20 %, casque posé. Niveau de la cue à +12 dB pendant 3 s, puis retour à 0 dB. Attendu : les témoins rouges s'allument (sortie et cue) et **restent allumés** après le retour à 0 dB.
4. Exécution › Réinitialiser les crêtes (ou clic sur un témoin), aussi en Mode Spectacle. Attendu : tous les témoins s'éteignent.

Résultat (2026-11-23, Linux Mint 22, Razer réelle, exécuté par l'utilisateur) : **réussi** (étapes 1 à 4).
- étape 1 réussie : deux barres vides, nom de la Razer, témoins gris, colonne Niveau vide ;
- étape 2 : les barres bougent avec la musique. Le témoin d'écrêtage s'allume à 0 dB sur Wozzie.mp3 et reste gris quelques dB plus bas. **Prouvé par la mesure**, avec notre décodeur (`CUEBA_PEAK_FILE=… tst_audiodecode measurePeakOfAFile`) : la crête décodée de Wozzie.mp3 vaut **1,1365, soit +1,11 dBFS**, à 44,1 kHz (80 échantillons au-delà de 0 dBFS). Après conversion à 48 kHz, ce que reçoit le mixeur, elle vaut 1,1374, soit +1,12 dBFS (91 échantillons). Les dépassements sont répartis de 0 à 38 s. Le fichier lui-même dépasse 0 dBFS : le témoin est juste. Il faut au moins −1,2 dB sur la cue pour qu'il reste éteint.
- étape 3 réussie (extrait de 5 s, de 00:11.0 à 00:16.0) : à −3 dB, témoins gris ; à 0 dB, témoins rouges, qui restent allumés après la fin ; « Réinitialiser les crêtes » et un clic sur un témoin les éteignent tous ; aucun témoin rallumé sans raison ni resté allumé après une remise à zéro ;
- étape 4 réussie, en Mode Spectacle : les vumètres bougent comme en Édition ; les témoins s'allument à 0 dB ; « Réinitialiser les crêtes » est actif et les éteint ; le Niveau est impossible à modifier (inspecteur en lecture seule) ; le retour en Édition avec mot de passe fonctionne.
Aucun défaut signalé.

### P3-5 — Dépôt de fichiers, chemins relatifs, fichiers manquants (phase 3, étape 7)
À exécuter une étape à la fois, en suivant les messages de Claude. Avant chaque étape qui joue du son : **volume du système vers 20 %**, **casque posé sur le bureau**, et Échap (PANIC) ou F12 (Tout arrêter).
1. Glisser **un** fichier audio depuis Nemo dans la liste : la cue est créée là où on l'a déposé, avec le nom du fichier ; la durée apparaît ; GO la joue.
2. Glisser **plusieurs** fichiers (dont un nom accentué avec espaces) : la boîte des 4 choix apparaît, dans l'ordre naturel des noms ; choisir le groupe séquentiel ; puis Édition › Annuler : tout disparaît en une fois.
3. Glisser un fichier vidéo et un fichier texte renommé `.mp3` : refus, avec leurs noms.
4. Glisser une image ou un son depuis une page de Firefox : refus qui demande d'enregistrer d'abord le fichier.
5. Créer un dossier `MonSpectacle/` avec un sous-dossier `medias/` ; y déposer des sons ; enregistrer le projet dans `MonSpectacle/` ; **copier tout le dossier** ailleurs ; ouvrir la copie : les sons jouent.
6. Ouvrir une copie du seul fichier de projet, **sans** `medias/` : « Fichier introuvable » dans la liste et dans l'inspecteur ; Cue › Rechercher les fichiers manquants… dans le dossier d'origine : tout est relié en une fois ; la lecture marche.
7. « Choisir… » dans l'inspecteur : le filtre « Fichiers lisibles » est proposé par défaut ; un fichier illisible choisi via « Tous les fichiers » est refusé avec un message clair, et la cue ne change pas.

Résultat (2026-11-23, Linux Mint 22, Nemo et Firefox, sortie audio réelle, exécuté par l'utilisateur) : **réussi**, avec une limite connue acceptée (étape 7).
- étape 1 réussie : cue « Wozzie » créée à l'endroit du dépôt, sans boîte ; durée correcte ; musique entendue ;
- étape 2 réussie : trois fichiers dans l'ordre naturel, groupe séquentiel, une seule annulation ;
- étape 3 réussie : faux MP3 (texte) et vidéo refusés avec le bon message et leur nom ; « 2 Ouverture » seul accepté (donc sans boîte) ;
- étape 4 réussie : image glissée depuis Firefox refusée, aucune cue créée ;
- étape 5 réussie : copie de `MonSpectacle/` dans un autre dossier ; chemins `medias/…` relatifs dans le fichier, chemin absolu pour le fichier hors du dossier ; l'inspecteur pointe vers la copie ; les trois sons jouent ;
- étape 6 réussie : projet sans `medias/` : « Fichier introuvable » ; « Rechercher les fichiers manquants… » relie les deux fichiers en une fois ; une seule annulation défait les deux ; les sons jouent ;
- étape 7 : messages de refus corrects (`notes.txt` via « Tous les fichiers », `faux son.mp3`), dernier choix appliqué et joué. **Écart** : `notes.txt` est visible dès le filtre « Fichiers lisibles », car notre FFmpeg déclare `.txt` pour ses formats de texte et de sous-titres (tty, mpl2, vplayer). L'utilisateur a choisi de laisser ainsi : le contenu est vérifié après le choix (K27).

### P3-10 — Mesures de fin de phase 3 (étape 8) : sauts sur le Razer, P2 et dérive (N11), puis P3-4
À exécuter une étape à la fois, en suivant les messages de Claude. Durée totale : environ 1 h 15 (étape 1 : 5 min ; étape 2 : 35 min sans toucher à l'ordinateur ; étape 3 : 30 min, sans son). Pendant les étapes 1 et 2 : **volume vers 20 %**, **casque posé sur le bureau**, Échap (PANIC) ou F12 (Tout arrêter) ; **tous les autres lecteurs fermés** (Celluloid, Firefox…), aucun autre son. Claude enregistre les monitors, relève `pw-top` (colonne ERR) chaque minute et lit les lignes « Mesures » du journal (une par sortie et par minute).
1. **Sauts sur le Razer, sans fond** (5 min) : `~/Documents/P3-7-deux-sorties` ; GO sur la cue 1 ; trois clics sur la barre et un « Aller à » ; Tout arrêter. Claude mesure le silence au passage sur le monitor du Razer (cette fois sans autre lecteur).
2. **P2 et dérive (N11)** (35 min) : **veille désactivée** (Paramètres système › Gestion de l'alimentation : mise en veille « Jamais », noter la valeur d'avant) ; `~/Documents/P3-10-mesures/P3-10.cueba` (les deux cues en boucle infinie : musique sur le Razer, tonalité sur la sortie numérique AMD) ; Mode Spectacle ; GO ; écouter 30 s ; puis **ne plus toucher à l'ordinateur pendant 30 minutes** ; écouter encore 30 s ; Tout arrêter. Critère P2 : **0 appel en retard, 0 sous-alimentation, ERR à 0** pour les deux flux de Cueba, à 256 trames / 48 kHz. N11 : fréquence réelle de chaque carte (ppm par rapport à l'horloge du système) et leur écart, en secondes par heure ; aucune promesse « à l'échantillon près ».
3. **P3-4, veille de Cinnamon** (30 min, **sans son**) : procédure P3-4 ci-dessous (témoin sans l'application, puis Mode Spectacle sans toucher à l'ordinateur), puis remettre le réglage d'alimentation d'origine.

Résultats (2026-11-27, Linux Mint 22, PipeWire 1.0.5) :
- **Étape 1 réussie (mesure valable)** : fond du monitor du Razer à −∞ avant le GO (aucun autre lecteur) ; quatre sauts (trois par la barre, un par « Aller à », origine notée au journal) : plus long silence sous −60 dBFS au passage **1 à 3 trames (≤ 0,06 ms)** ; le passage est un creux de 16 à 23 dB sur 1 ms, jamais un trou. Remplace la mesure non probante de P3-9, étape 1.
- **Étape 2 faite (2026-12-10), P2 presque atteint, dérive mesurée.** Mode Spectacle à 14:45:31 (« Mise en veille du système bloquée »), GO à 14:45:42, Tout arrêter à 15:17:35 (31 min 53 s, dont 30 min sans toucher à l'ordinateur). Rien entendu de particulier aux deux écoutes.
  - **Compteurs de Cueba** (une ligne « Mesures » par sortie et par minute, 256 trames / 48 kHz) : sortie numérique AMD : 374 861 rendus, **0 en retard, 0 sous-alimentation** ; Razer : 374 861 rendus, **1 en retard** (> 1,5 période, entre 15:00:26 et 15:01:28), **0 sous-alimentation** ; charge max 1,3 %. `pw-top` (33 relevés, un par minute) : **ERR à 0** pour tous les nœuds. Le critère « 0 en retard » n'est donc pas atteint au sens strict (1 appel sur 374 861, sans conséquence mesurée : aucune perte dans l'enregistrement du Razer pendant cette minute).
  - **Enregistrements des monitors** (de 26 s à 1936 s) : aucun bloc de 1 ms sous −60 dB, ni sur le Razer (musique), ni sur l'AMD (tonalité). **Mais** des périodes entières de 256 trames manquent, sans silence : 19 sur l'AMD (déphasage de la tonalité, mêmes instants sur les deux canaux), 7 sur le Razer (repérées en calant les 49 boucles de la musique les unes sur les autres : écart de −256 trames, une fois −512). Les instants tombent sur une grille d'environ 5,12 s (960 périodes). **Témoin sans Cueba** : `pw-play` d'une tonalité de 1 kHz sur l'AMD, enregistrée de la même façon pendant 366 s : 4 pertes de 256 trames, même cadence (une toutes les ~92 s contre ~95 s avec Cueba), même écart de 30,715 s entre deux pertes. Ces pertes ne viennent donc pas de Cueba mais de PipeWire 1.0.5 ou de la capture par monitor ; on ne peut pas dire, sans enregistrer la sortie physique, si elles existent aussi sur la sortie réelle (K34).
  - **Dérive (N11)**, par rapport à l'horloge du système, calculée sur la pente entre la 17ᵉ et la 33ᵉ minute (pour écarter un biais du premier repère, K33) : **Razer −24,2 ppm, AMD −25,2 ppm**. Écart entre les deux cartes : **environ 1 ppm, soit ~3,6 ms par heure** (~7 ms sur un spectacle de 2 h). Le fait que les deux soient vers −25 ppm suggère surtout un écart de l'horloge du système elle-même ; seul leur écart compte entre cartes. Valeur d'une seule séance, sur ce matériel : elle peut changer avec la température et d'une machine à l'autre. Aucune promesse « à l'échantillon près ».
- **Étape 3 non faite, par décision (2026-12-11)** : le PC de test est la tour de bureau de l'utilisateur, qui ne servira jamais en spectacle, et dont la veille est elle-même peu fiable (parfois pas de veille ; au réveil, une sorte de redémarrage de la session). P3-4 reste à faire **sur la machine de spectacle**. Déjà constaté ici : Cueba demande bien le blocage (« Mise en veille du système bloquée pendant le Mode Spectacle » au journal).
- Toutes les mesures de P3-10 (retards, dérive) valent pour ce PC et ce matériel seulement.

### P3-9 — Se déplacer dans une cue en cours (phase 3, étape 6b)
À exécuter une étape à la fois, en suivant les messages de Claude. Avant chaque étape : **volume du système vers 20 %**, **casque posé sur le bureau**, Maj+Échap (Tout arrêter, partout) ou F12 (PANIC). L'utilisateur n'écoute que le Razer ; Claude enregistre les monitors du Razer et de la sortie numérique AMD (comme en P3-7) et mesure. Projet : `~/Documents/P3-7-deux-sorties` (cue 1 « Musique », 38 s en boucle infinie, sur « Principale » = Razer ; elle enchaîne la cue 2, tonalité de 1 kHz de 5 min, sur « Retours » = sortie numérique AMD). Autres sons de la machine coupés.
1. **Saut pendant la lecture** : GO sur la cue 1 (la musique joue ; la tonalité part sur l'AMD). Cliquer au milieu de la barre du panneau ; puis glisser et relâcher ; puis appuyer sur Échap pendant un glissement (rien ne change, rien ne s'arrête) ; puis taper `00:30.0` dans « Aller à » et Entrée. À l'oreille : aucun clic, aucun trou. Mesure (Claude) : sur l'AMD, saut dans la tonalité (étape 7).
2. **En pause** : mettre la cue 1 en pause (Exécution › Mettre en pause la sélection), « Aller à » `00:10.0` (rien ne joue), puis reprendre : la musique repart de 10 s.
3. **Boucle infinie** : « Aller à » `00:36.0` dans la cue 1 : elle passe la fin, reboucle sans arrêt, le passage avance (« passage 2/∞ », puis 3).
4. **Lancer à** : Tout arrêter ; sélectionner la cue 1 ; Exécution › « Lancer « 1 … » à… » `00:20.0` : la musique part de 20 s ; l'inspecteur montre toujours Début 00:00.0 ; Édition › Annuler ne propose rien de nouveau.
5. **Échec puis relance** : pendant la lecture de la cue 1, **débrancher le Razer** : la cue passe en échec, le panneau dit « échec à … » et propose « Relancer à … ». Rien ne repart seul. **Rebrancher** ; cliquer « Relancer à … », répondre 2 : la musique repart 2 s avant l'endroit de l'échec.
6. **Mode Spectacle** : passer en Spectacle ; refaire un clic sur la barre et un « Aller à » : ils fonctionnent. Facultatif : cocher la préférence « Verrouiller la barre de saut en Mode Spectacle » (en Édition), repasser en Spectacle : la barre ne répond qu'après un clic sur « Barre verrouillée », pour un seul saut.
7. **Saut dans « Retours » (mesuré, sans écoute)** : choisir la cue 2 comme cible (liste « cible » du panneau), « Aller à » `02:00.0`. Claude mesure sur le monitor de l'AMD : silence au passage ≤ 30 ms, tonalité continue ; rien de la tonalité sur le Razer (la sortie et la matrice de la cue sont gardées).

Résultats (2026-11-27, Linux Mint 22, PipeWire 1.0.5) :
- **Étape 1 réussie.** Entendu (Razer) : aucun clic, aucun trou aux sauts. Mesure sur le monitor du Razer **non probante** : un autre lecteur (Celluloid) y jouait en fond (~−28 dB RMS, constaté avant le GO et après l'arrêt), ce qui masque tout trou au passage ; la mesure du passage se fait à l'étape 7, sur la sortie numérique AMD, où rien d'autre ne joue. Quatre sauts (barre ×3, « Aller à » 00:30.0) notés au journal. Saisies `30:00.0` (au-delà de la Fin) et `00:90:00` (illisible) refusées avec un message clair. Échap pendant le glissement : le premier essai a laissé un doute (« Tout arrêter » quelques secondes après, peut-être un second Échap ; l'annulation n'était pas notée au journal) ; trace ajoutée (`d4a6254`) ; essai refait avec la nouvelle version : « Glissement sur la barre de saut annulé : aucun saut », rien d'arrêté, aucun saut au relâchement.
- **Étape 2 réussie.** Pause à 00:10.1 ; « Aller à » 00:08.0 en pause (l'utilisateur a choisi 8 s, la pause étant tombée vers 10 s) : journal « Saut de 00:10.1 à 00:08.0, en pause (rien n'est joué avant la reprise) » ; pendant les 30 s de pause, le monitor du Razer reste au niveau du fond de Celluloid (rien de Cueba) ; reprise : la musique repart, sans clic à l'oreille.
- **Étape 3 réussie.** « Aller à » 00:36.0 dans la passe 1 : journal « passe 2/∞ » à 00:02.7 cinq secondes plus tard (rebouclage sans arrêt) ; de nouveau dans la passe 2, rebouclage vers la passe 3 entendu par l'utilisateur (« nickel ») avant l'arrêt. Latence notée par le moteur entre la demande et le premier échantillon remis au Razer : 10,8 et 10,9 ms (latence du périphérique en plus). La position de chaque cue est bien notée toutes les 5 s au journal.
- **Étape 4 réussie.** « Lancer « 1 Musique (Razer) » à 00:20.0 » : journal « lancée à 00:20.0, passe 1/∞ (Début enregistré inchangé) », la musique part de 20 s (entendu), la cue 2 enchaîne depuis son début ; inspecteur : Début toujours 00:00.0 ; Édition › Annuler ne propose rien de nouveau (vu par l'utilisateur).
- **Étape 5, premier essai : défaut trouvé.** Razer débranché à 09:32:53 : « échec à 00:10.1, passe 1/∞ (position remise au périphérique) » ; la tonalité de la cue 2 continue sur l'AMD ; rien ne repart seul (65 s, rebranchement compris) ; à la relance, la cue 2, déjà en cours, n'est pas relancée une seconde fois (« ignorée (déjà en cours) »). **Mais** l'utilisateur a tapé « 2.0 » dans la case « secondes avant » : la case (format français) ignorait le point, d'où 20 s, et la relance est partie du Début (borne respectée). Corrigé : la case accepte secondes ou m:ss, point ou virgule, et refuse un texte illisible (`tst_mainwindow`). À refaire avec la version corrigée.
- **Étape 5 réussie (second essai, version corrigée).** Razer débranché à 09:42:03 : « échec à 00:10.2, passe 1/∞ » ; rebranché à 09:42:09 : « aucune cue ne reprend d'elle-même » ; rien ne repart seul ; « Relancer à… » avec `2.0` : « lancée à 00:08.2 » (10,2 − 2), puis positions 00:13.2, 00:18.2… au journal ; la cue 2, encore en cours, n'est pas relancée une seconde fois.
- **Étape 6, première partie réussie** : en Mode Spectacle, sauts par la barre (latences notées de 7,5 à 10,6 ms) et « Aller à », « Lancer à… » ; PANIC et Tout arrêter actifs. **Verrou de la barre : défaut trouvé.** La case des Préférences n'était pas reprise par la fenêtre (`applyPreferences` ne recopiait pas ce réglage) : en Spectacle, trois clics de suite ont sauté sans cadenas. Le test automatique écrivait la préférence dans le fichier avant d'ouvrir la fenêtre et ne pouvait pas le voir ; test ajouté par le vrai chemin (validation des Préférences, puis Spectacle), qui échoue sans la correction. À refaire.
- **Étape 6, verrou refait avec la version corrigée : réussi selon l'utilisateur** (clic sans effet sur la barre verrouillée, « Déverrouillée (1 saut) », un saut, puis de nouveau verrouillée ; « Aller à » non concerné). Préférence bien enregistrée (`"lockSeekBarInShowMode": true`). Le journal de cet essai ne montre qu'un saut (vers 00:10.0) sans pouvoir dire s'il vient de la barre ou du champ, et ne notait pas les clics sur la barre verrouillée : les deux sont désormais notés (« … (par la barre) », « … (par « Aller à ») », « Clic sur la barre de saut verrouillée… »), testés. Saisie « 00.15.0 » refusée avec un message clair.
- **Étape 7 réussie (mesurée, sans écoute).** Cible choisie dans la liste : « 2 Tonalité 1 kHz (Retours) » ; « Aller à » (lu 00:02.0) puis clic sur la barre (02:21.4), notés au journal avec leur origine ; latence moteur jusqu'au premier échantillon remis à l'AMD : 24,5 et 22,9 ms. Monitor de l'AMD (rien d'autre n'y joue) : **aucun bloc de 1 ms sous −60 dB** autour des deux sauts (le passage est un creux de 5 + 5 ms, au plus bas −16,6 et −21,4 dB sur 1 ms, jamais un silence) ; plus grand pas d'un échantillon au suivant = 0,13 × l'amplitude, soit la pente naturelle d'un sinus de 1 kHz à 48 kHz (2π/48) : **aucun clic**. Sortie et matrice gardées : sur le Razer, 1 kHz à −54,9 dB contre −54,5 dB à 1150 Hz (aucun pic de tonalité) ; HDMI : −∞ sur tout l'enregistrement.

**P3-9 terminée le 2026-11-27.** Trois défauts trouvés et corrigés pendant la procédure : case « secondes avant » qui ignorait le point (`3f48b90`), verrou de la barre non repris depuis les Préférences (`37216ee`), journal sans trace de l'annulation d'un glissement ni de l'origine d'un saut (`d4a6254`, `030f78f`). Ce qui n'est pas prouvé : le passage sur le Razer n'a pas été mesuré (un autre lecteur y jouait en fond) mais écouté ; la latence propre des périphériques n'est pas mesurée (seule celle du moteur l'est).


### P3-7 — Sorties logiques, patch et routage sur le matériel (phase 3, étape 6c)
À exécuter une étape à la fois, en suivant les messages de Claude. Avant chaque étape qui joue du son : **volume du système vers 20 %**, **casque posé sur le bureau**, et Échap (PANIC) ou F12 (Tout arrêter). Projet d'essai : `~/Documents/MonSpectacle-6c`. Matériel : Razer USB (à débrancher et rebrancher) ; la sortie numérique de la carte mère et la HDMI NVIDIA, mesurées par leur monitor (l'utilisateur n'a rien pour écouter la carte mère).

Parties silencieuses, faites par Claude (2026-11-26, Linux Mint 22, PipeWire 1.0.5), sans toucher aux fichiers réels :
- **8 canaux, par mesure (N8b)** : périphérique virtuel de 8 canaux (`pactl load-module module-null-sink … channels=8`, rangé FL, FR, RL, RR, FC, LFE, SL, SR, retiré à la fin) ; vraie application, vrai moteur ; sortie « Multi 8 » reliée à partir du canal 1 ; une cue (sinus 1 kHz mono) routée vers le canal k ; enregistrement par `pw-record` (chaîne étalonnée d'abord avec un fichier de référence de 8 canaux joué par `pw-play`). **Premier essai : échec**, le canal n du flux était posé sur la position 7.1 correspondante et PipeWire le déplaçait (canal 3 → canal physique 5, 5 → 3…). **Corrigé** (le flux prend les positions du périphérique, `streamChannelPositions`, `tst_channelpositions`). Après correction, pour k = 1 à 8 : signal sur le seul canal physique k (−30,0 dBFS), **−∞ sur les 7 autres** (séparation bien au-delà des 40 dB demandés). « Retours » (2 canaux) reliée à partir du canal 3 avec un fichier stéréo (gauche −30 dB, droite −36 dB) : gauche sur le canal 3, droite sur le 4, rien ailleurs.
- **Autre machine simulée** : préférences vides ; la copie du projet s'ouvre, « Principale » non reliée ; GO : cue en « Échec » avec « Sortie « Principale » non reliée sur cette machine : rien n'a été joué. », **aucune voix** dans le moteur. Captures hors écran : marque « Sortie non reliée » dans la liste, témoin permanent, message à l'ouverture.
- **Migration** : faite et écoutée par l'utilisateur à l'arrêt de la 6c.2 (voir plus haut).
- Intégration PipeWire (`CUEBA_TEST_PIPEWIRE=1 tst_pipewire`) : réussie après avoir donné une sortie explicite au test (il comptait sur l'ancien repli).

Étapes de l'utilisateur (écouter, brancher, débrancher) :
1. **Liste et branchements (sans son)** : Fenêtre › Périphériques… ; comparer la liste à `wpctl status` (Razer, carte mère, HDMI NVIDIA, même nombre de canaux). Relier « Principale » au Razer. Débrancher le Razer : en moins de 2 secondes, sa ligne passe « Absent — utilisé », la sortie « Périphérique absent », le témoin rouge apparaît, rien ne plante. Rebrancher : « Présent », témoin éteint.
2. **Deux cartes à la fois (N8a), adaptée** : l'utilisateur n'a pas de casque ni d'enceintes pour la prise de la carte mère. « Retours » est donc reliée à une vraie sortie sans haut-parleur, la sortie numérique de la carte mère (« Family 17h/19h HD Audio Controller Stéréo numérique (IEC958) »), et **mesurée** par l'enregistrement de son monitor ; l'utilisateur n'écoute que le Razer. Projet `~/Documents/P3-7-deux-sorties` : cue 1 « Musique » sur « Principale » (Razer), en boucle, qui enchaîne la cue 2, une tonalité de 1 kHz sur « Retours ». Claude enregistre les monitors du Razer, de la sortie numérique AMD et de la HDMI (témoin) avec `pw-record` (`node.dont-reconnect`, pour qu'un enregistrement ne suive jamais une autre sortie). Déroulé : GO ; arrêter la cue 2 seule ; la relancer ; débrancher le Razer pendant la lecture ; le rebrancher ; tout arrêter.
3. **HDMI NVIDIA, adaptée** : relier « Retours » à la HDMI, jouer la tonalité et la mesurer par le monitor de la HDMI, sans écoute (écran sans haut-parleur, ou son volume coupé).
4. **Verrou et confirmation (sans son)** : délier « Retours », passer en Mode Spectacle : une question liste la sortie non reliée ; « Non » reste en Édition. Relier, passer en Spectacle : plus de question ; fenêtre Périphériques en consultation, inspecteur sans modification ; GO et le niveau général restent actifs.

**P3-7 terminée le 2026-11-27.** Résultats des étapes de l'utilisateur (2026-11-26 et 27, Linux Mint 22, PipeWire 1.0.5) :
- **Étape 1 réussie** : liste conforme à `wpctl status` ; Razer débranché : « Absent — utilisé », « Périphérique absent », témoin rouge, aucun plantage ; rebranché : tout revient.
- **Étape 2 réussie.** Ce qui a été **entendu** (utilisateur, Razer seulement) : la musique au GO, qui continue quand la cue 2 est arrêtée puis relancée, s'arrête au débranchement, ne reprend pas au rebranchement ; message « Sortie « Razer BlackShark V2 X USB Stéréo analogique » perdue (débranchée ou retirée). » Ce qui a été **mesuré** (monitors, fenêtres de 0,5 s, recoupées avec le journal à moins de 0,5 s près) :
  - GO (13:20:56) : la tonalité arrive sur la sortie numérique AMD (−36,1 dB dans la bande de 1 kHz, −99 dB à 1150 Hz) ; la musique sur le Razer ;
  - **aucune tonalité sur le Razer** : dans la bande de 1 kHz, −54,6 dB contre −54,3 dB à 1150 Hz (pas de pic ; la détection reconnaît la tonalité mêlée à la musique, essai d'étalonnage fait avant) ; **aucune musique sur l'AMD** : hors 1 kHz, −74 dB (résidu de la tonalité) pendant la tonalité, −∞ sans elle ;
  - cue 2 arrêtée seule (13:21:16) : −∞ sur l'AMD pendant 17 s, la musique continue sur le Razer ; relancée (13:21:33) : la tonalité revient ;
  - Razer débranché (13:21:47) : la cue 1 passe en erreur (journal), **la tonalité continue sur l'AMD** jusqu'à « Tout arrêter » (13:22:02), sans musique (−88,6 dB hors 1 kHz) : rien n'a basculé vers une autre sortie ; Razer rebranché (13:21:54) : rouvert, aucune cue ne reprend ;
  - **HDMI : −∞ sur toute la durée** (6 min 18 s).
  Ce que cela **prouve** : sur cette machine, l'application alimente deux cartes distinctes (USB et PCI) en même temps, chaque cue sur sa carte et nulle part ailleurs ; arrêter une cue ou perdre une carte n'affecte pas l'autre ; rien n'est redirigé. Ce que cela **ne prouve pas** : que le son sort électriquement de la prise numérique AMD (le monitor est ce que PipeWire remet au pilote ; personne ne l'a écouté) ; la synchronisation ou la dérive entre les deux cartes (N11, étape 8 : « lancées ensemble » signifie un même GO, pas un alignement à l'échantillon) ; plus de deux cartes, d'autres machines ou systèmes, de longues durées, une forte charge. **N8a : mesuré sur deux cartes réelles, écouté sur le Razer seulement ; pas vérifié à l'oreille sur deux cartes. N8b (multicanal réel) : non vérifié sur une vraie interface.**
  - Détail vu dans le journal : pendant l'absence du Razer, l'état de la sortie cite l'identifiant PipeWire au lieu du nom lisible (le périphérique a disparu de la liste) ; sans conséquence sur le son (K31).
- **Étape 3 faite par l'utilisateur (2026-11-27), non mesurée** : les enregistrements de Claude s'étaient arrêtés (limite de 45 min) avant le passage de l'utilisateur. Ce qui est établi, par le journal et l'utilisateur : la HDMI NVIDIA est listée et reliable (« Retours » → « HDA NVidia Stéréo numérique (HDMI) », 07:17:04) ; GO : les deux cues démarrent sans erreur (07:17:13) ; « Tout arrêter » (07:17:23) ; « Retours » remis sur la sortie numérique AMD. **Pas établi** : que le signal est arrivé sur la HDMI (ni mesure, ni écoute). Constat : le nœud HDMI a changé de nom depuis la veille (`hdmi-stereo-extra1` → `hdmi-stereo`), voir K31.
- **Étape 4 réussie (2026-11-27)** : « Retours » déliée : témoin rouge ; passage en Spectacle : « 1 sortie(s) audio ne sont pas utilisables sur cette machine ; leurs cues échoueront, sans son ailleurs : • « Retours » : non reliée sur cette machine. Passer quand même en Mode Spectacle ? » ; « Non » reste en Édition. Reliée de nouveau : plus de question ; en Spectacle, fenêtre Périphériques et inspecteur non modifiables ; GO et niveau général actifs.

### P3-6 — Regrouper pour l'export (phase 3, étape 7b)
À exécuter une étape à la fois, en suivant les messages de Claude. Avant chaque étape qui joue du son : **volume du système vers 20 %**, **casque posé sur le bureau**, et Échap (PANIC) ou F12 (Tout arrêter). Point de départ : la copie `~/Documents/MonSpectacle-copie` de P3-5 (deux sons dans `medias/`, et la cue 3, reliée pendant P3-5 à `~/Musique/essai-cueba/Forêt d'été 01.mp3`, homonyme de la cue 2 pris hors du dossier).
1. Regrouper `MonSpectacle-copie` vers `~/Documents` (dossier non vide : le paquet est créé dedans, au nom du projet). Résumé : 3 fichiers, taille, espace libre, 1 renommé (l'homonyme de la cue 3 devient « Forêt d'été 01 (2).mp3 »), rien d'introuvable. Ensuite : arborescence `medias/Sons/` avec les trois sons, rapport lisible, `grep -rl "/home" <paquet>` ne trouve rien ; « Ouvrir le projet regroupé » : les trois sons jouent.
2. Homonymes et introuvable : ajouter une cue dont le fichier porte le même nom qu'un autre, venu d'un autre dossier, et une cue dont le fichier a été supprimé. Résumé : 1 renommé, 1 introuvable ; paquet : « nom (2).mp3 » ; le rapport les cite avec leur nom d'origine ; la cue introuvable est signalée dans le paquet ouvert.
3. Annulation : avec un long fichier WAV fabriqué pour l'essai (environ 2 Go), lancer le regroupement puis « Annuler » pendant la copie. Rien ne reste dans le dossier de destination (aucun « …regroupement-inacheve-… »).
4. Des cues jouent : lancer un son, puis regrouper. Le résumé avertit ; la progression indique « priorité basse » ; le son continue sans coupure ni craquement.
5. Clé USB (si vous en avez une) : relever son système de fichiers (`lsblk -f`), y regrouper le projet (avec un nom de fichier contenant « : » ou « ? » si la clé est en FAT32 ou exFAT : remplacé par « _ », signalé dans le résumé). Éjecter proprement, rebrancher, ouvrir le projet depuis la clé : les sons jouent.
6. Mode Spectacle : « Regrouper pour l'export… » est grisé.
7. Quitter pendant un regroupement : une question demande d'annuler et de quitter ; « Non » laisse la copie continuer.

Résultats (Linux Mint 22, disque interne ext4, sortie audio réelle de la machine de développement) :
- **Étape 1 réussie (2026-11-25)** : paquet `~/Documents/MonSpectacle` ; 3 sons dans `medias/Sons/` dont « Forêt d'été 01 (2).mp3 » ; `grep -rl "/home"` ne trouve rien (code 1) ; rapport lisible ; les trois sons jouent depuis le paquet. Écart de la procédure, pas du programme : elle supposait « 10 Final » en cue 3 ; texte corrigé ci-dessus. **Défaut trouvé** : le résumé et le rapport nommaient le projet « Sans titre » (nom interne, jamais modifiable dans l'interface) au lieu du nom du fichier ; corrigé (même nom que la barre de titre), vérifié par `tst_mainwindow::bundleForExportFromTheWindow`.
- **Étape 2 réussie (2026-11-25)** : homonyme déjà couvert par l'étape 1 ; choisir `~/Documents` alors que `MonSpectacle` y existe : refus clair (« Le dossier « MonSpectacle » n'est pas vide… »), rien de copié ; paquet dans un dossier vide : résumé « 1 renommé, 1 introuvable », le rapport cite « p3-6 a supprimer.mp3 » avec sa cue et son emplacement attendu dans le paquet ; le projet regroupé ne contient aucun chemin `/home`. Signalement de la cue introuvable à la réouverture : rien d'anormal remarqué, sans relevé précis.
- **Étape 3 réussie (2026-11-26)** : WAV de 2 073 600 078 octets ; annulation pendant la copie (journal : « Regroupement annulé » 1,5 s après le début) ; dossier de destination vide, aucun « …regroupement-inacheve-… ».
- **Étape 4 réussie (2026-11-26)** : avertissement « des cues sont en cours » dans le résumé ; journal : « priorité basse : true » pour la copie (le libellé de la progression n'a pas été regardé) ; aucune coupure, aucun craquement entendus sur le sinus à 440 Hz pendant la copie de 2 Go, médias et destination sur le même disque ; les 4 fichiers copiés et vérifiés.
- **Étape 5 réussie (2026-11-26)** : clé USB, partition FAT32 (la partition exFAT de la même clé n'a pas été essayée) ; dossier vide « Cueba » choisi, devenu le paquet (`Cueba/Cueba.cueba` : le projet prend le nom du dossier, comportement voulu et gardé) ; rapport « Disque de destination : FAT32 », « Projet : MonSpectacle » ; « Acte 1 : entrée ?.mp3 » → « Acte 1 _ entrée _.mp3 » (caractères refusés par FAT32) et l'homonyme renommés, 1 introuvable cité ; aucun chemin `/home` ; clé éjectée, rebranchée, projet ouvert depuis la clé : les sons jouent. Limite de 4 Go non essayée sur la clé (couverte par `tst_mainwindow::bundleRefusedInShowModeAndCheckedForFat`).
- **Étape 6 réussie (2026-11-26)** : « Regrouper pour l'export… » grisé en Mode Spectacle, de nouveau actif en Mode Édition.
- **Étape 7 réussie (2026-11-26)** : question « Un regroupement pour l'export est en cours. L'annuler et quitter ? Rien n'en sera gardé. » ; « Non » laisse la copie continuer ; « Oui » ferme l'application ; dossier de destination vide, aucun « …regroupement-inacheve-… ». **Défaut mineur trouvé** : l'annulation à la fermeture n'était pas inscrite au journal ; corrigé (« Regroupement annulé (fermeture de la fenêtre) »).

**P3-6 réussie.**

### P3-4 — La mise en veille automatique de Cinnamon respecte-t-elle le blocage ? (avant le premier spectacle)
But : vérifier, sur la machine de spectacle, que l'ordinateur ne se met pas en veille pendant le Mode Spectacle, alors qu'il s'y mettrait sans l'application. Ne joue aucun son ; prévoir environ 25 minutes. À faire une étape à la fois, avec Claude.
1. Noter le réglage actuel (Paramètres système › Gestion de l'alimentation : « Mettre en veille après »), puis le régler **temporairement** sur la plus petite durée proposée (par exemple 10 minutes). Noter les deux valeurs.
2. **Témoin sans l'application** : application fermée, ne plus toucher ni souris ni clavier. Après la durée choisie, l'ordinateur doit se mettre en veille. Le réveiller, puis relever l'instant dans un terminal : `journalctl -b -k --since "-30 min" | grep -i "PM: suspend"`. Une ligne « suspend entry » prouve que la veille automatique fonctionne.
3. **Essai** : lancer l'application, passer en Mode Spectacle et vérifier « Veille bloquée ». Ne plus toucher ni souris ni clavier pendant la durée choisie, plus 5 minutes. Attendu : l'ordinateur **ne se met pas** en veille. Ensuite : `journalctl -b -k --since "-30 min" | grep -i "PM: suspend"` ne doit rien montrer de nouveau, et `systemd-inhibit --list --no-pager | grep -i cueba` montre toujours le verrou.
4. Revenir en Mode Édition, puis remettre le réglage d'alimentation noté à l'étape 1.

Si l'étape 3 échoue (veille malgré le verrou), Cinnamon ne respecte pas le verrou de logind en mode « block ». Dans ce cas, avant le spectacle, désactiver la mise en veille dans les réglages d'alimentation, et me le signaler : une demande supplémentaire, propre à la session de bureau, serait à étudier.

Résultat : à exécuter par l'utilisateur, **sur la machine de spectacle** (pas sur le PC de développement, qui ne sert jamais en spectacle), avant le premier spectacle.

## Essais sur Windows et macOS (étape de portabilité, point 6)

Procédures E1 à E10 dans [`ESSAIS_WINDOWS_MACOS.md`](ESSAIS_WINDOWS_MACOS.md), écrites pour être suivies sans Claude (l'auteur sous Windows, une seconde personne sur Mac) ; les journaux renvoyés sont lus ensuite. Les lignes « Réveils du moteur de cues » (K35, K36) et « Mesures » (carte son) du journal en sont les mesures.

Résultats :
- **Windows réel, 2026-12-12** (PC de l'auteur, carte son Realtek intégrée, casque et haut-parleurs ; préversion `essai-0.3.0-2`) : **E1 à E10 réussis**. Lus dans les 11 journaux :
  - son par WASAPI, 2 sorties trouvées ; une session de 70 min sans sous-alimentation, charge maximale 10 % ; sauts remis au périphérique en 6 à 18 ms ; écart entre les deux sorties de la même carte qui converge vers 12 ppm (K33) ;
  - débranchement du casque : cue en échec avec un message clair, sortie rouverte seule au retour ;
  - veille bloquée en Mode Spectacle, de nouveau permise en sortant ; double-clic transmis à la fenêtre ouverte, refusé en Mode Spectacle ;
  - dossier des journaux confirmé : `%LOCALAPPDATA%\State\cueba-libre\logs` ;
  - réveils du moteur : retard moyen 1,1 à 1,2 ms, mais un maximum de 15,8 à 76 ms selon la session (K36, toujours ouvert) ;
  - écarts trouvés : K40, K41, K42.
- **Windows réel, 2026-12-13** (même PC, casque ; préversion `essai-0.3.0-3`) : **E3 et E4 réussis**. Lus dans les 2 journaux :
  - K40 corrigé : 0 rendu en retard (38 356 et 27 634 rendus), charge maximale 14,6 % ; saut remis au périphérique en 24 ms ;
  - K41 : 0 sous-alimentation (MP3, pause, saut, boucles) ;
  - K36 : réveils en retard (5 à 27 ms) fenêtre visible comme réduite, retard moyen 1,0 ms ; la fenêtre cachée n'est pas la cause (toujours ouvert) ;
  - réduction et rétablissement de la fenêtre bien notés au journal.
- **Windows réel, 2026-12-13, après-midi** (même PC, haut-parleurs ; préversion `essai-0.3.1-2`) : E3 et E4 **réussis** (son propre, temps régulier). **K36 vérifié corrigé** : retard maximal 3,81 ms et 4,26 ms, aucun réveil de 5 ms ou plus, fenêtre réduite comprise. PANIC en fondu, second appui, enchaînement depuis la cue suivante (« ↳ après 1 ») et Fichiers récents réussis. Écarts : la case « Lancer Cueba - Libre » de l'installateur ne lançait rien (chemin `bin\bin`, corrigé) ; le dépôt de fichiers « n'importe où » ne marchait pas (zone vide de la liste et champs de l'inspecteur, corrigé : l'essai automatique visait la fenêtre directement et cachait le défaut) ; fondu de fin d'abord non entendu, le testeur ayant réglé le fondu d'entrée (le journal ne montrait que « Modifier le fondu d'entrée » ; l'indication grise du champ de sortie disait encore « STOP, Tout arrêter », corrigée) ; **refait avec le champ « Fondu de sortie » : réussi** (K46 vérifié sur Windows). Premiers échantillons remis en 21 à 32 ms après un saut.
- **Mac réel, 2026-12-13** (Mac à puce Apple M5, macOS 26.5.2 ; haut-parleurs intégrés et casque Bluetooth ; préversion `essai-0.3.0-1` d'après les journaux (aucune ligne « Réveils du moteur », ajoutée dans la préversion 2) ; essais faits par une seconde personne) : E1, E2, E4, E5 (aucun délai perceptible), E7 (blocage de la veille vu par `pmset` : « PreventUserIdleDisplaySleep named: Mode Spectacle »), E9 et E10 **réussis**. E3 réussi avec deux écarts (glisser-déposer seulement sur la liste, colonne Durée absente : K45). **E6 en écart** (routage changé pendant la lecture sans effet avant STOP puis GO : K44). **E8 en écart** (double-clic sur un projet : l'application s'ouvre, mais pas le projet : K43). Mesure faite par le testeur : deux cues du même fichier lancées ensemble, l'une à gauche, l'autre à droite, enregistrées par Audio Hijack puis mesurées dans Audacity : **décalage de 6 ms**, pas à chaque fois (K47). Fondu de sortie sans effet sur un fichier raccourci (K46). Barre de défilement d'un groupe parallèle : seule la première cue bouge (K48). Journaux reçus le 2026-12-13 (9 sessions, 12 et 13 décembre) : son par CoreAudio sur les haut-parleurs du MacBook Pro, un casque Bluetooth WH-1000XM4 et une enceinte Echo Dot (Bluetooth) ; **0 rendu en retard, 0 sous-alimentation, charge maximale 0,7 %** ; dérive mesurée de 6 à 12 ppm sur les sessions longues ; perte et retour du casque Bluetooth bien traités ; sauts remis en 10 à 13 ms. Ponctualité du moteur (K35) **non mesurée** : la préversion 1 n'écrivait pas encore ce bilan. Au démarrage, Qt signale une police « Monospace » absente sous macOS (87 ms perdues).

## Procédures de secours

### S1 — Mot de passe du Mode Spectacle oublié
Le mot de passe n'est stocké que sous forme d'empreinte salée : il ne se retrouve pas, on le supprime.
1. **Fermer Cueba - Libre.** Obligatoire : l'application réécrit ses préférences en quittant, et remettrait le mot de passe si elle tournait encore.
2. Ouvrir dans un éditeur de texte le fichier `$XDG_CONFIG_HOME/cueba-libre/preferences.json`, c'est-à-dire `~/.config/cueba-libre/preferences.json` quand `XDG_CONFIG_HOME` n'est pas défini (cas par défaut sous Linux Mint).
3. Supprimer le bloc de 4 lignes, de `"showModePassword": {` jusqu'à la ligne `},` qui le referme (incluse) :
   ```
       "showModePassword": {
           "hash": "…",
           "salt": "…"
       },
   ```
   Ne toucher à rien d'autre (la virgule finale part avec le bloc ; la ligne suivante reste `"window": {`).
   Équivalent en une commande, application fermée :
   `sed -i '/"showModePassword": {/,/^    },$/d' ~/.config/cueba-libre/preferences.json`
4. Relancer l'application : « Revenir en Mode Édition » ne demande plus de mot de passe ; les autres préférences (disposition, raccourcis, incrément) sont conservées.

En cas d'erreur de manipulation (JSON devenu invalide), l'application démarre avec les valeurs par défaut, donc **sans** mot de passe, signale le problème et n'écrase pas le fichier ; corriger le fichier, ou le supprimer entièrement pour revenir à toutes les valeurs par défaut.

Vérifié (2026-11-22, Linux Mint 22) : automatiquement par `tst_settings::manualPasswordRemovalProcedure` (bloc de 4 lignes supprimé, fichier relu sans problème, autres préférences intactes), `tst_settings::manualEditMistakeIsSafe` (virgule oubliée : démarrage sans mot de passe, fichier non écrasé) et `tst_mainwindow::forgottenPasswordRescueProcedure` (suppression application ouverte : bloc réécrit à la fermeture ; application fermée : Mode Spectacle quitté sans mot de passe). La commande `sed` a été appliquée à une **copie** du fichier réel de la machine de développement : JSON valide, seul le bloc retiré. Le fichier réel n'a pas été modifié.

## Stratégie
Voir `ARCHITECTURE.md` §9 : séparation entre tests automatisables et vérifications sur matériel réel.
