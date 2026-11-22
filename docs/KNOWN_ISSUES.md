# Cueba - Libre — Problèmes connus

| # | Problème | Impact | Statut |
|---|---|---|---|
| K1 | ~~Qt 6.12 absent~~ | — | **Résolu** le 2026-11-21 (Qt 6.12.0 installée, socle compilé) |
| K2 | ~~La FFmpeg système (6.1.1, Ubuntu) est compilée avec `--enable-gpl`~~ | — | **Résolu** le 2026-11-22 : FFmpeg 9.0.2 compilée en LGPL 2.1+ par `tools/build-ffmpeg.sh` ; CMake ne consulte que ce préfixe, et la licence est contrôlée au démarrage et par `tst_ffmpeg_license`. La FFmpeg système n'est jamais utilisée |
| K3 | ~~`pipewire-jack` absent : les clients JACK ne pouvaient pas joindre PipeWire~~ | — | **Résolu** le 2026-11-22 : `pipewire-jack` 1.0.5 installé par l'utilisateur (`pw-jack` disponible) ; utilisé par le prototype de la phase 3 |
| K4 | Aucune compilation ni aucun test sous Windows ou macOS | — | Prévu en phase 9 |
| K5 | Avertissement CMake « Could NOT find WrapVulkanHeaders » (en-têtes Vulkan absents) | Aucun : Vulkan n'est pas utilisé | Sans objet |
| K6 | Échap dans un champ de saisie annule la saisie et **n'arrête pas** les cues (choix délibéré, comme pour Espace) | Pour tout arrêter pendant une saisie : **Maj+Échap** (raccourci « partout », depuis la phase 2), ou le bouton du panneau | Revu en phase 2 : conservé, Maj+Échap couvre le besoin |
| K7 | ~~Supprimer une cue en cours ne l'arrêtait pas~~ | — | **Résolu** le 2026-11-22 : confirmation, puis la cue (et ses descendants) est arrêtée et supprimée ; en Spectacle, rien n'est arrêté puisque la suppression est refusée |
| K8 | La liste est reconstruite entièrement à chaque modification (8,9 ms à 5 000 cues en Release, 40 ms en Debug, mesures de fin de phase 2) | Aucun aujourd'hui (critère M2 : < 50 ms) | Mise à jour incrémentale si une mesure future le justifie |
| K9 | Les listes de cues sont affichées mais ne se créent, renomment ni suppriment pas dans l'interface | Un projet neuf n'a qu'une liste | **Non fait en phase 2.** Proposé : phase 7 (Cue Cart, listes multiples), à confirmer |
| K10 | Le minuteur du thread moteur a une résolution de 1 ms : un réveil peut arriver jusqu'à ~1 ms après l'échéance | Aucun cumul : les enchaînements suivent le temps logique | Sans objet pour les cues sans média ; à réévaluer avec l'audio (phase 3, démarrages à la trame près dans le périphérique) |
| K11 | Le journal n'appelle pas `fsync` : une coupure de courant peut perdre les dernières lignes (un plantage du processus, non) | Faible | Phase 9 |
| K12 | La durabilité de l'enregistrement (`fsync` du fichier et du dossier) n'est vérifiée que sous Linux | — | Phase 9 |
| K13 | Groupe parallèle dont un enfant est arrêté de l'extérieur : les autres enfants continuent, puis le groupe finit à l'état arrêté, sans nouveau tour de boucle | Comportement voulu | **Validé** par l'utilisateur le 2026-11-22 (conforme à `ARCHITECTURE.md` §4.5) |
| K14 | ~~Changer ou retirer le mot de passe du Mode Spectacle ne demandait pas le mot de passe actuel~~ | — | **Résolu** le 2026-11-22 (étape 10) : le mot de passe actuel est vérifié par `MainWindow::applyPreferences`, quel que soit le chemin |
| K17 | Pendant la saisie d'un raccourci (boîte Préférences, Mode Édition seulement), Maj+Échap et F12 sont enregistrés comme touches au lieu d'agir | Tout arrêter et PANIC restent aux boutons du panneau et au menu Exécution | Choix délibéré : sinon F12 ne pourrait pas être affecté à une autre action |
| K18 | ~~Dans un champ de saisie, les raccourcis de liste avec Ctrl ou Alt (Dupliquer, Monter…) agissaient sur la sélection~~ | — | **Résolu** le 2026-11-22 : dans un champ de saisie (recherche, nom dans la liste, inspecteur, notes), aucun raccourci de portée « fenêtre » n'agit, et la touche ne remonte pas vers la liste. Seuls Tout arrêter (partout) et PANIC agissent, et Ctrl+Z/X/C/V vont au texte (`tst_mainwindow::listShortcutsDoNothingInTextFields`, `standardEditKeysActOnTextOnly`, touches envoyées par la fenêtre comme un vrai clavier). Conséquence : Ctrl+S, Ctrl+F, Ctrl+Q… n'agissent pas non plus pendant une saisie ; ils restent disponibles par les menus ou après avoir quitté le champ |
| K19 | L'échec d'écriture « disque plein » n'est pas testé avec un vrai disque plein : il est simulé par une limite de taille de fichier du processus (`RLIMIT_FSIZE`), qui fait échouer l'écriture de la même façon (erreur d'écriture, fichier jamais remplacé) | Faible | Vrai disque plein : nécessite de monter un petit système de fichiers (`sudo`), à faire seulement si vous le souhaitez |
| K15 | Le dépôt de fichiers du système dans la liste est refusé (message en français) : aucun type de cue ne lit encore de fichier | Pas de création de cues par glisser-déposer de médias | Phase 3 (types Audio et Vidéo, boîte de choix de disposition) |
| K16 | Le glisser-déposer n'est testé automatiquement que par le modèle de la vue : un vrai geste de souris (`QDrag`) n'est pas simulable de façon fiable sur la plateforme offscreen | Rendu du curseur et de l'indicateur non couverts par `ctest` | Procédure manuelle P2-5, réussie le 2026-11-22 (Linux Mint 22, X11) ; à refaire sous Windows et macOS en phase 9 |
| K20 | miniaudio 0.11.26, backend PulseAudio : après la disparition d'une sortie, `ma_device_uninit` ne rend jamais la main et aucune notification d'arrêt n'est envoyée ; par défaut, 8 canaux sont remixés (carte « AIFF ») ; le backend JACK n'expose que le périphérique par défaut ; le backend ALSA liste 6 entrées HDMI qui n'existent pas | Bloquant pour le critère P5 (débranchement) | Mesuré le 2026-11-22 (P3-0). RtAudio prototypé ensuite ; choix de la bibliothèque à faire par l'utilisateur |
| K21 | Priorité temps réel du thread audio. **Vérifié le 2026-11-22**, voir le détail sous le tableau | Sans elle, un callback peut être retardé de plusieurs périodes (trou de 78 ms en P2) | **Contourné dans le moteur** (étape 4) : `PipeWireBackend` demande lui-même la priorité à rtkit, et `tst_pipewire` mesure `SCHED_RR` 20. La cause exacte de l'échec du module-rt de PipeWire reste inconnue. P2 reste « non concluant » jusqu'à une nouvelle mesure avec le moteur |
| K22 | Un Linux **sans PipeWire** (ALSA seul, PulseAudio d'origine, JACK seul) n'est pas pris en charge : le backend audio Linux est PipeWire natif | Pas de son sur ces systèmes | Décision du 2026-11-22 pour la phase 3 ; à réévaluer en phase 9 |
| K23 | Moteur audio (étape 4) :
| K24 | Cue Audio (étape 5) :
- chemin de fichier absolu seulement ;
- une seule sortie logique (« Principale ») ;
- ni balance ni forme du fondu dans l'inspecteur (enregistrées dans le projet, modifiables plus tard) ;
- durée du fichier non affichée (l'interface ne lit pas les médias ; elle viendra du sondage en arrière-plan) | Projet non déplaçable avec ses médias ; un seul périphérique de sortie | Étapes 6 (routage, sorties) et 7 (chemins relatifs, sondage) |
- un seul thread de décodage pour toutes les cues ;
- positionnement (`seek`) seulement avant le démarrage ;
- `start(at)` vise la trame rendue à cet instant, sans compenser la latence du périphérique (identique pour toutes les cues d'une sortie) ;
- `IPlaybackRegistry::find` ne renvoie rien pour l'instant | Décodage partagé entre beaucoup de cues ; pas de déplacement dans une cue en cours | À mesurer en fin de phase (nombre de voix sans sous-alimentation) ; transport en phase 4 |

### Détail de K21 (vérifications du 2026-11-22)
1. **Thread par thread** (`ps -L -o tid,cls,rtprio,comm` et `chrt -p` sur chaque TID) :
   - les threads de données des serveurs PipeWire sont en `RR` 20 ;
   - celui de `audio-probe-pipewire` est en `TS` (normal), alors que le module-rt journalise « acquired realtime priority 20 … using RTKit ».
2. **Limites** : `RLIMIT_RTPRIO` = 0, et le compte n'est pas dans le groupe `pipewire`, qui a `rtprio` 95. `RLIMIT_RTTIME` vaut « illimité » par défaut ; le module-rt le fixe à 200 000 µs, comme rtkit l'exige.
3. **rtkit** : le service est actif. Sa configuration (`MaxRealtimePriority` 20, `RTTimeUSecMax` 200 000, `MinNiceLevel` −15) ne montre aucun refus dans le journal. Un appel direct `MakeThreadRealtimeWithPID` sur un processus de test donne `SCHED_RR` 10 : rtkit fonctionne.
4. **Module rt de PipeWire 1.0.5** : `client.conf` ne le charge pas pour les clients ; `client-rt.conf` le charge. Dans les deux cas, le thread de données reste `TS`. Cause non trouvée.
5. **Défaut de mesure trouvé** : `pthread_getschedparam` renvoie une valeur en cache dans la glibc, qui ignore un changement fait par rtkit. Les outils utilisent désormais `sched_getscheduler(0)`. Les relevés « normal » antérieurs de miniaudio et RtAudio restent justes, puisqu'ils ne demandent aucune priorité.
6. **Contournement validé** : l'application demande elle-même la priorité à rtkit (`MakeThreadRealtimeWithPID`, priorité 20) pour le numéro du thread de données PipeWire. Résultat : `RR` 20, vu par `ps` et dans le rappel, pendant toute la lecture.
