# Cueba - Libre — État des fonctionnalités

Légende : **non commencé** · en cours · incomplet (détail obligatoire) · implémenté et testé (référence des tests).
Une fonctionnalité qui compile mais n'a pas de test qui passe n'est **pas** « implémentée et testée ».

Dernière mise à jour : 2026-11-22 (fin de phase 2, validée).

| Domaine | Fonctionnalité | Phase | État |
|---|---|---|---|
| Socle | Fenêtre principale vide « Cueba - Libre » | 0 | Compilée et testée (`tst_mainwindow`, Linux Mint 22, offscreen) ; affichage X11 : procédure P0-1 **réussie** (utilisateur, 2026-11-21) |
| Projet | Nouveau, ouvrir, enregistrer, enregistrer sous | 1 | implémenté et testé (`tst_project`, `tst_mainwindow` sans boîtes de dialogue) ; confirmation si modifications non enregistrées ou cues en cours ; boîtes de dialogue : procédure manuelle P1-1 (`TESTING.md`) |
| Projet | Dupliquer un projet | 9 | non commencé |
| Projet | Format JSON v1 versionné (refus des versions futures) | 1 | implémenté et testé (`tst_project`) ; migrations : aucune à écrire tant que seul le format 1 existe |
| Projet | Écriture atomique | 1 | implémenté et testé sous Linux (`tst_project` C5, vérification strace) |
| Projet | Sauvegarde auto, récupération, rotation des sauvegardes | 9 | non commencé |
| Projet | Chemins de médias relatifs | 1 | implémenté et testé (`tst_project` C6) |
| Projet | Reliaison des médias manquants | 3 | non commencé |
| Projet | Paquet de projet (médias, miniatures, sauvegardes) | 9 | non commencé |
| Projet | Import / export | 9 | non commencé |
| Préférences | Fichier de préférences machine (raccourcis, panneaux, confirmations, incrément de numérotation, mot de passe Spectacle) | 2 | implémenté et testé (`tst_settings`, `tst_mainwindow`) : stockage, mot de passe, confirmation de suppression, incrément, panneaux, raccourcis ; tout se règle dans la boîte Préférences (étape 10) |
| Projet | Séparation configuration projet / machine (périphériques) | 3 | non commencé |
| Cues | Modèle (UUID, numéro alphanumérique à tri naturel, nom, couleur, notes, pré/post-attente) | 1 | implémenté et testé (`tst_core`, `tst_cuenumber`, `tst_model`) |
| Cues | Registre de types extensible | 1 | implémenté et testé (type de test ajouté sans modifier le moteur) |
| Cues | Détection des références invalides et des cycles | 1 | implémenté et testé (statique et à l'exécution) |
| Cues | Cues Mémo, Attente, Démarrer, Arrêter | 1 | implémenté et testé (`tst_engine`) |
| Exécution | PANIC et Tout arrêter globaux (F12, Maj+Échap, actifs partout) | 2 | implémenté et testé (`tst_engine`, `tst_mainwindow` : champ de saisie et boîte modale) ; coupure des moteurs média : phase 3 |
| Cues | Cues Pause, Resume, Load, Reset, Fade, GoTo, Stop All, Panic | 7 | non commencé |
| Média | Interfaces abstraites des moteurs (`cueba_media_api` : instance de lecture, audio, vidéo, écrans) | 1 | **en-têtes seulement**, aucune implémentation ; compilation autonome de chaque en-tête vérifiée (`tst_media_api`) |
| Cues | Cues Audio | 3 | non commencé |
| Cues | Cues Vidéo, Image fixe, Texte/Sous-titre | 4 | non commencé |
| Cues | Cues MIDI, OSC, Timecode | 6 | non commencé |
| Cues | Cues Art-Net / éclairage | 5 | non commencé |
| Groupes | Séquentiel, parallèle, imbriqués | 1 | implémenté et testé (`tst_engine`) |
| Groupes | Boucles (1, n, infini) | 1 | implémenté et testé (`tst_engine`) |
| Groupes | Manuel | 7 | non commencé |
| Groupes | Timeline | 7 | non commencé |
| Commandes | Couche de commandes, annuler / rétablir | 1 | implémenté et testé (`tst_commands`, menus Annuler/Rétablir dans `tst_mainwindow`) |
| Exécution | GO, STOP, Tout arrêter, tête de lecture | 1 | implémenté et testé (`tst_engine`, `tst_enginehost` : thread dédié, horloge réelle ; `tst_mainwindow` : GO avance la sélection, Espace sans effet dans un champ de saisie) |
| Exécution | Auto-Continue, Auto-Follow (règles R1 à R9, ARCHITECTURE §4.5) | 2 | moteur implémenté et testé (`tst_engine`, 12 tests ; tests de phase 1 inchangés) ; choix dans l'inspecteur (étape 8) ; colonne État : « Post-attente » |
| Modes | Verrou logique du Mode Spectacle | 1 | implémenté et testé (`tst_commands`) |
| Modes | Interface des modes Édition / Spectacle (bascule, bandeau, cadre, titre, mot de passe facultatif, éditeur fermé, actions grisées) | 2 | implémenté et testé (`tst_mainwindow` : verrou par chaque voie existante, bascule sans arrêt des cues, mot de passe) ; aspect visuel : procédure P2-1 **réussie** (utilisateur, 2026-11-22, Linux Mint 22, X11) |
| Modes | Mode Répétition | 8 | non commencé |
| Interface | Fenêtre minimale de phase 1 : liste en arbre, création des 5 types, modification directe (numéro, nom, pré/post-attente, durée, mode et boucles de groupe, cibles par numéro), activer/désactiver, mettre dans un groupe / sortir, supprimer avec choix pour les cibles (une cue en cours est arrêtée après confirmation) | 1 | implémenté et testé (`tst_mainwindow`) ; **incomplet** : une seule fenêtre, pas de gestion des listes (affichées, non modifiables), pas de notes ni de couleur dans l'interface |
| Interface | Thème sombre original, icônes de types dessinées par le programme, panneau « Commandes générales » (GO, STOP, Tout arrêter, PANIC, Précédente, Suivante, prochaine cue, cues en cours, dernière erreur), menu Affichage, disposition restaurée | 2 | implémenté et testé (`tst_mainwindow`) ; rendu vérifié par capture hors écran ; procédure P2-2 **réussie** (utilisateur, 2026-11-22, Linux Mint 22, X11) |
| Interface | États visibles : prochaine (marque), en cours, pré-attente, post-attente, terminée, arrêtée, échec (avec message) | 2 | implémenté et testé (`tst_mainwindow`) |
| Interface | Liste complète : menu contextuel, regrouper/dissocier, renuméroter (départ, pas), couleurs (pastille et teinte), activer/désactiver la sélection, développer/réduire tout, recherche (numéro, nom, notes ; sans normalisation des accents) et filtre par type | 2 | implémenté et testé (`tst_mainwindow`) ; avec un filtre, GO suit l'ordre réel du projet (prochaine cue masquée affichée dans « Prochaine ») ; procédure P2-3 **réussie** (utilisateur, 2026-11-22, Linux Mint 22, X11) |
| Interface | Inspecteur (panneau) : Général (numéro, nom, couleur, activée), Minutage et enchaînement (avec la règle affichée selon le conteneur), Notes, section propre au type (Attente : durée ; Groupe : mode, passages ; Démarrer/Arrêter : cibles), registre de sections extensible ; lecture seule en Spectacle et pour un type inconnu | 2 | implémenté et testé (`tst_inspector`, `tst_mainwindow`) ; rendu vérifié par capture hors écran ; procédure P2-4 **réussie** (utilisateur, 2026-11-22, Linux Mint 22, X11) |
| Commandes | Opérations de liste : coller (nouveaux UUID, cibles remappées), dupliquer, regrouper, dissocier, déplacer plusieurs cues, renuméroter, couleur et activation sur plusieurs cues ; fragment JSON `application/x-cueba-libre-cues+json` ; création depuis des fichiers (`createFromFiles`, trois dispositions) | 2 | implémenté et testé (`tst_listcommands`) ; interface : étapes 7 et 9 ; `createFromFiles` ne crée rien tant qu'aucun type ne lit de fichier (phase 3) |
| Interface | Copier, couper, coller, dupliquer (presse-papiers, entre projets) | 2 | implémenté et testé (`tst_mainwindow`, `tst_listcommands`) |
| Interface | Glisser-déposer interne : réordonner, entrer dans un groupe (déplié ou réduit) et en sortir, plusieurs cues, Ctrl pour dupliquer ; une annulation par dépôt ; UUID conservés ; groupe vers ses descendants refusé ; position et tête de lecture cohérentes avec un filtre ; désactivé en Spectacle | 2 | implémenté et testé (`tst_mainwindow`, `tst_inspector`) par le modèle de la vue ; **pas de test automatique d'un vrai geste de souris** (plateforme offscreen) : procédure P2-5 **réussie** (utilisateur, 2026-11-22, Linux Mint 22, X11) |
| Interface | Listes de cues : création, renommage, suppression dans l'interface | 2 → 7 (à confirmer) | **non commencé** : un projet a une liste, affichée ; les listes d'un projet ouvert sont affichées (K9) |
| Interface | Dépôt de fichiers du système (critère GD3 de la phase 2 : **partiel**, reporté en phase 3) | 2 → 3 | **refus explicite en français** (aucun type ne lit encore de fichier) ; structure prête (`acceptsMediaFile`, `FileDropLayout`) ; boîte de choix « cues indépendantes / groupe séquentiel / groupe parallèle » : phase 3 |
| Interface | Numérotation automatique des nouvelles cues (écart réglable dans Préférences › Général, 1 à 1000) et renumérotation d'une sélection | 2 | implémenté et testé (`tst_listcommands`, `tst_mainwindow`) |
| Interface | Raccourcis clavier configurables (Préférences › Raccourcis) : catalogue de 33 actions à identifiant stable, détection des conflits, portée « partout » (Tout arrêter, PANIC) limitée à une touche non imprimable et jamais vide, valeurs par défaut par ligne ou pour tout, réglage invalide au démarrage remplacé par les valeurs par défaut avec un message | 2 | implémenté et testé (`tst_shortcuts`, `tst_preferencesdialog`, `tst_mainwindow`) ; capture réelle d'une touche et conflits avec le bureau : procédure P2-6 **réussie** (utilisateur, 2026-11-22, Linux Mint 22, X11, AZERTY). Une saisie remplace la touche principale d'une action ; les touches secondaires (ex. Maj+Suppr pour Couper) restent, et « Aucun » les retire toutes |
| Interface | Monter / Descendre (Alt+Haut / Alt+Bas), Mettre dans le groupe précédent (Alt+Droite), Sortir du groupe (Alt+Gauche) — touches choisies pour être utilisables sur un clavier AZERTY, où Ctrl+[ et Ctrl+] demandent AltGr : sur la sélection, dans son conteneur ; voisine visible quand un filtre est actif ; une annulation chacune ; remarque d'enchaînement en groupe parallèle ; menus Cue et contextuel ; refusé en Spectacle | 2 | implémenté et testé (`tst_listcommands`, `tst_mainwindow`) ; raccourcis configurables |
| Préférences | Boîte Préférences (Édition › Préférences…, Ctrl+virgule) : Général, Raccourcis, Mode Spectacle. Tout ou rien à la validation : le fichier est écrit avant tout changement en mémoire, et une écriture impossible ne change rien (message en français) ; refusée en Spectacle. Changer ou retirer le mot de passe demande le mot de passe actuel, vérifié dans la logique (K14 résolu) ; indicateur « Mot de passe Spectacle actif » (texte, sans emoji) dans la barre d'état, mention dans le bandeau et dans le menu Mode | 2 | implémenté et testé (`tst_preferencesdialog`, `tst_mainwindow`) ; rendu réel : procédure P2-6 **réussie** (utilisateur, 2026-11-22, Linux Mint 22, X11, AZERTY). Menu Mode › « Mot de passe du Mode Spectacle… » conservé : il ouvre l'onglet Mode Spectacle. Secours en cas d'oubli : procédure S1, testée |
| Audio | FFmpeg 9.0.2 en LGPL 2.1+ (compilée par `tools/build-ffmpeg.sh`), licence contrôlée au démarrage | 3 | implémenté et testé (`tst_ffmpeg_license`) ; aucun décodage encore |
| Audio | Prototype de mesure `tools/audio-probe` (miniaudio 0.11.26 : énumération, plusieurs sorties, 8 canaux, charge, débranchement, dérive) | 3 | écrit, compilé sans avertissement ; énumération vérifiée sans son (PulseAudio : les 3 sorties de `pactl` ; JACK de miniaudio : périphérique par défaut seulement) ; mesures P1 à P6 faites le 2026-11-22 (voir `TESTING.md`, P3-0) : **échec de miniaudio sur P5** (fermeture bloquée après un débranchement), réussite sur P1, P3 (avec un réglage), P4 ; P2 non concluant. RtAudio et PipeWire natif mesurés sans son sur P1, P3, P5 (`audio-probe-rtaudio`, `audio-probe-pipewire`) : comparaison dans `TESTING.md`. Ce n'est pas une fonction de l'application |
| Audio | Cœur temps réel (`cueba_audio_rt`, sans Qt) : anneaux et files sans verrou, mixeur (niveau et balance avec rampes, matrice de routage, fondus linéaire / puissance constante / en S partant du gain atteint, démarrage à une trame précise, pause / reprise à micro-fondu de 5 ms sans perte d'échantillon, niveau général, crêtes et écrêtage, fin de source, sous-alimentation comptée, arrêt de toutes les voix) | 3 | implémenté et testé (`tst_mixer`, 0 allocation dans `render`, propre sous TSan) ; pas encore relié à un périphérique |
| Audio | Décodage (`cueba_audio`, FFmpeg 9.0.2 LGPL) : WAV 16 / 24 / 32 bits flottant, AIFF, FLAC, MP3, AAC (M4A), Opus, Vorbis ; conversion en float à la fréquence du périphérique (swresample) ; zone [début, fin[ et boucles (1, n, infini) exactes à l'échantillon, jonction continue ; positionnement exact ; 1 à 8 canaux ; sondage (format, codec, fréquence, canaux, noms des canaux s'ils existent, durée annoncée) et décompte exact des trames | 3 | implémenté et testé (`tst_audiodecode`, durées à ± 1 trame) ; pas encore relié au moteur (étape 4). Le décodage dans un pool de threads arrive avec le moteur |
| Audio | Backend PipeWire natif (`PipeWireBackend`) : sorties réelles du registre (nom de nœud, description, canaux, positions, fréquence), notifications d'apparition et de disparition, flux à positions explicites et `node.dont-reconnect` (jamais déplacé vers une autre sortie), priorité temps réel demandée à rtkit (K21) | 3 | implémenté et testé sur le vrai PipeWire, sans son (`tst_pipewire`, à lancer avec `CUEBA_TEST_PIPEWIRE=1`) : `SCHED_RR` 20, perte signalée en 55 ms, réouverture en 130 ms. Testé avec une vraie carte débranchée (Razer USB, P3-1, 2026-11-22) : perte signalée, aucun son ailleurs, aucun plantage, réouverture au retour |
| Audio | Moteur audio (`AudioEngine`, `IAudioEngine`) : patch sorties logiques → périphérique et canaux, une cue sur un seul périphérique (refus explicite sinon), chargement avec préchargement d'une demi-seconde, démarrage à l'instant demandé, arrêt immédiat ou avec fondu, pause / reprise, niveau, balance, routage par canal, niveau général, PANIC, fin exacte, perte de sortie (cues en erreur, réouverture avec un mixeur neuf, aucune reprise automatique), registre des instances actives | 3 | implémenté et testé (`tst_audioengine` avec un backend de test, `tst_pipewire`) ; **incomplet** : un seul thread de décodage, positionnement seulement avant la lecture, latence du périphérique non compensée dans `start(at)`, `find()` du registre sans effet (transport en phase 4) |
| Audio | **Cue Audio** : fichier, zone, niveau, balance, lectures (1, n, infini), fondus d'entrée et de sortie avec leur forme, sortie logique ; JSON ; validation sans accès au disque (fichier absent : erreur à l'exécution, avec son message) | 3 | implémenté et testé (`tst_model`, `tst_project`, `tst_audioexecutor`) ; **incomplet** : chemins absolus seulement (relatifs au projet : étape 7), balance et forme du fondu sans champ dans l'inspecteur |
| Audio | Exécuteur Audio : démarrage à l'instant logique, fin réelle → Auto-Follow et post-attente, STOP / Tout arrêter avec le fondu de sortie de la cue, pause / reprise, PANIC sans fondu, préchargement de la cue sous la tête de lecture et de la suivante après un GO (une instance préparée qui a échoué entre-temps n'est jamais réutilisée) | 3 | implémenté et testé (`tst_audioexecutor`, `tst_pipewire`) ; fin relevée toutes les 10 ms (Auto-Follow au plus 10 ms plus tard) |
| Audio | Chemin minimal pour entendre un son : menu Cue › Nouvelle cue Audio (Ctrl+6), section Audio de l'inspecteur (fichier avec « Choisir… », niveau, lectures, fondus), Préférences › Audio (sortie « Principale » parmi les sorties réelles), moteur audio créé au démarrage (PipeWire) | 3 | implémenté et testé (`tst_mainwindow`, `tst_preferencesdialog`, chaîne complète sans son dans `tst_pipewire`) ; écouté sur la Razer réelle (P3-1, 2026-11-22). GO, Redémarrer et Enregistrer valident d'abord la saisie en cours de l'inspecteur. La boîte « Choisir… » montre tous les fichiers (filtre d'après FFmpeg : étape 7) |
| Exploitation | PAUSE / RESUME (sélection), PAUSE ALL / RESUME ALL, RESTART (menu Exécution, raccourcis configurables sans touche par défaut), état « En pause » ; actifs en Mode Spectacle | 3 | implémenté et testé (`tst_engine`, `tst_mainwindow`) |
| Audio | Décodage (FFmpeg LGPL) | 3 | non commencé |
| Audio | Matrice de routage, affectation des canaux | 3 | non commencé |
| Audio | Niveaux par cue et général, fondus, boucles, pause/reprise, préchargement | 3 | non commencé |
| Audio | Réglage de la taille du buffer, diagnostics (xruns, latence) | 3 | non commencé |
| Audio | Stratégie de dérive entre cartes indépendantes | 3 | non commencé |
| Vidéo | Décodage, lecture, images fixes, multi-flux | 4 | non commencé |
| Vidéo | Synchronisation A/V, VFR, images perdues | 4 | non commencé |
| Vidéo | Gestionnaire d'écrans, surfaces, sorties plein écran multiples | 4 | non commencé |
| Vidéo | Duplication, transformations, mise à l'échelle par sortie | 4 | non commencé |
| Vidéo | Prévisualisation séparée de la sortie réelle | 4 | non commencé |
| Vidéo | Fusion des bords, correction géométrique (extensions) | ultérieur | non commencé |
| Transport | Panneau de transport déporté (instance réelle) | 4 | non commencé |
| Matériel | Gestionnaire de matériel (détection, déconnexion, reconnexion, diagnostics) | 3 / 4 / 6 | non commencé |
| Éclairage | DMX, Art-Net, sACN, univers non bornés | 5 | non commencé |
| Contrôle | MIDI entrant/sortant (RtMidi) | 6 | non commencé |
| Contrôle | OSC entrant/sortant | 6 | non commencé |
| Contrôle | Timecode | 6 | non commencé |
| Timeline | Éditeur de timeline multipiste | 7 | non commencé |
| Cue Cart | Lanceur | 7 | non commencé |
| Bibliothèque | Bibliothèque multimédia, sondage de durée réelle, miniatures | 3 / 4 | non commencé |
| Régie | Régie intégrée du spectacle | 8 | non commencé |
| Fiabilité | Journal (catégories, fichier par session, rotation, écriture asynchrone) | 1 | implémenté et testé (`tst_log`, dont 8 threads concurrents et passage ASan/UBSan) ; refus en Mode Spectacle journalisés. événements du moteur journalisés (`cueba.engine`) |
| Fiabilité | Récupération après erreur, journal de récupération | 9 | non commencé |
| Distribution | Paquets Linux, installateur Windows, bundle macOS | 9 | non commencé |
