# Cueba - Libre — État des fonctionnalités

Légende : **non commencé** · en cours · incomplet (détail obligatoire) · implémenté et testé (référence des tests).
Une fonctionnalité qui compile mais n'a pas de test qui passe n'est **pas** « implémentée et testée ».

Dernière mise à jour : 2026-11-21 (phase 1, étapes 1 à 8). Les modules logiques existent et sont testés, mais **aucune interface ne les utilise encore** (étape 9).

| Domaine | Fonctionnalité | Phase | État |
|---|---|---|---|
| Socle | Fenêtre principale vide « Cueba - Libre » | 0 | Compilée et testée (`tst_mainwindow`, Linux Mint 22, offscreen) ; affichage X11 : procédure P0-1 à faire par l'utilisateur |
| Projet | Nouveau, ouvrir, enregistrer, enregistrer sous (logique) | 1 | logique implémentée et testée ; **menus non faits** (étape 9) |
| Projet | Dupliquer un projet | 9 | non commencé |
| Projet | Format JSON v1 versionné (refus des versions futures) | 1 | implémenté et testé (`tst_project`) ; migrations : aucune à écrire tant que seul le format 1 existe |
| Projet | Écriture atomique | 1 | implémenté et testé sous Linux (`tst_project` C5, vérification strace) |
| Projet | Sauvegarde auto, récupération, rotation des sauvegardes | 9 | non commencé |
| Projet | Chemins de médias relatifs | 1 | implémenté et testé (`tst_project` C6) |
| Projet | Reliaison des médias manquants | 3 | non commencé |
| Projet | Paquet de projet (médias, miniatures, sauvegardes) | 9 | non commencé |
| Projet | Import / export | 9 | non commencé |
| Projet | Séparation configuration projet / machine | 1 / 3 | non commencé |
| Cues | Modèle (UUID, numéro alphanumérique à tri naturel, nom, couleur, notes, pré/post-attente) | 1 | implémenté et testé (`tst_core`, `tst_cuenumber`, `tst_model`) |
| Cues | Registre de types extensible | 1 | implémenté et testé (type de test ajouté sans modifier le moteur) |
| Cues | Détection des références invalides et des cycles | 1 | implémenté et testé (statique et à l'exécution) |
| Cues | Cues Mémo, Attente, Démarrer, Arrêter | 1 | implémenté et testé (`tst_engine`) |
| Cues | Cues Pause, Resume, Load, Reset, Fade, GoTo, Stop All, Panic | 7 (Panic : 3) | non commencé |
| Média | Interfaces abstraites des moteurs (`cueba_media_api` : instance de lecture, audio, vidéo, écrans) | 1 | **en-têtes seulement**, aucune implémentation ; compilation autonome de chaque en-tête vérifiée (`tst_media_api`) |
| Cues | Cues Audio | 3 | non commencé |
| Cues | Cues Vidéo, Image fixe, Texte/Sous-titre | 4 | non commencé |
| Cues | Cues MIDI, OSC, Timecode | 6 | non commencé |
| Cues | Cues Art-Net / éclairage | 5 | non commencé |
| Groupes | Séquentiel, parallèle, imbriqués | 1 | implémenté et testé (`tst_engine`) |
| Groupes | Boucles (1, n, infini) | 1 | implémenté et testé (`tst_engine`) |
| Groupes | Manuel | 7 | non commencé |
| Groupes | Timeline | 7 | non commencé |
| Commandes | Couche de commandes, annuler / rétablir | 1 | implémenté et testé (`tst_commands`) ; menus Annuler/Rétablir non faits (étape 9) |
| Exécution | GO, STOP, tête de lecture | 1 | moteur implémenté et testé (`tst_engine`) ; **pas encore hébergé dans un thread ni relié à l'interface** (étape 9) |
| Exécution | Auto-continue, auto-follow | 7 | non commencé |
| Modes | Verrou logique du Mode Spectacle | 1 | implémenté et testé (`tst_commands`) |
| Modes | Interface des modes Édition / Spectacle | 2 | non commencé |
| Modes | Mode Répétition | 8 | non commencé |
| Interface | Liste des cues, inspecteur | 2 | non commencé |
| Interface | Copier-coller, glisser-déposer (interne et fichiers) | 2 | non commencé |
| Interface | Renumérotation automatique | 2 | non commencé |
| Interface | Raccourcis clavier | 2 | non commencé |
| Audio | Détection des périphériques, sorties multiples | 3 | non commencé |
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
| Fiabilité | Journal (catégories, fichier par session, rotation, écriture asynchrone) | 1 | implémenté et testé (`tst_log`, dont 8 threads concurrents et passage ASan/UBSan) ; refus en Mode Spectacle journalisés. Les événements du moteur seront journalisés à l'étape 9 |
| Fiabilité | Récupération après erreur, journal de récupération | 9 | non commencé |
| Distribution | Paquets Linux, installateur Windows, bundle macOS | 9 | non commencé |
