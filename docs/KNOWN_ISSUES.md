# Cueba - Libre — Problèmes connus

| # | Problème | Impact | Statut |
|---|---|---|---|
| K1 | ~~Qt 6.12 absent~~ | — | **Résolu** le 2026-11-21 (Qt 6.12.0 installée, socle compilé) |
| K2 | La FFmpeg système (6.1.1, Ubuntu) est compilée avec `--enable-gpl` | Inutilisable pour une redistribution LGPL | Décidé : FFmpeg LGPL compilée par nos soins (phase 3) |
| K3 | `pipewire-jack` absent : les clients JACK ne peuvent pas joindre PipeWire | Bloquant pour la phase 3 si le backend JACK est retenu | Proposer l'installation en phase 3 |
| K4 | Aucune compilation ni aucun test sous Windows ou macOS | — | Prévu en phase 9 |
| K5 | Avertissement CMake « Could NOT find WrapVulkanHeaders » (en-têtes Vulkan absents) | Aucun : Vulkan n'est pas utilisé | Sans objet |
| K6 | Échap dans un champ de saisie annule la saisie et **n'arrête pas** les cues (choix délibéré, comme pour Espace) | Pour tout arrêter pendant une saisie : menu Exécution › Tout arrêter, ou cliquer d'abord dans la liste | À revoir avec le Mode Spectacle (phase 2) |
| K7 | ~~Supprimer une cue en cours ne l'arrêtait pas~~ | — | **Résolu** le 2026-11-22 : confirmation, puis la cue (et ses descendants) est arrêtée et supprimée ; en Spectacle, rien n'est arrêté puisque la suppression est refusée |
| K8 | La liste est reconstruite entièrement à chaque modification (7,7 ms à 5 000 cues en Release, 35 ms en Debug) | Aucun aujourd'hui | Mise à jour incrémentale si nécessaire (phase 2) |
| K9 | Les listes de cues sont affichées mais ne se créent, renomment ni suppriment pas dans l'interface | Un projet neuf n'a qu'une liste | Phase 2 |
| K10 | Le minuteur du thread moteur a une résolution de 1 ms : un réveil peut arriver jusqu'à ~1 ms après l'échéance | Aucun cumul : les enchaînements suivent le temps logique | Sans objet pour les cues sans média ; à réévaluer avec l'audio (phase 3, démarrages à la trame près dans le périphérique) |
| K11 | Le journal n'appelle pas `fsync` : une coupure de courant peut perdre les dernières lignes (un plantage du processus, non) | Faible | Phase 9 |
| K12 | La durabilité de l'enregistrement (`fsync` du fichier et du dossier) n'est vérifiée que sous Linux | — | Phase 9 |
| K13 | Groupe parallèle dont un enfant est arrêté de l'extérieur : les autres enfants continuent, puis le groupe finit à l'état arrêté (choix d'implémentation) | À valider par l'utilisateur | Ouvert |
| K14 | ~~Changer ou retirer le mot de passe du Mode Spectacle ne demandait pas le mot de passe actuel~~ | — | **Résolu** le 2026-11-22 (étape 10) : le mot de passe actuel est vérifié par `MainWindow::applyPreferences`, quel que soit le chemin |
| K17 | Pendant la saisie d'un raccourci (boîte Préférences, Mode Édition seulement), Maj+Échap et F12 sont enregistrés comme touches au lieu d'agir | Tout arrêter et PANIC restent aux boutons du panneau et au menu Exécution | Choix délibéré : sinon F12 ne pourrait pas être affecté à une autre action |
| K18 | Les raccourcis avec Ctrl (Dupliquer, Regrouper, Entrer dans le groupe…) agissent aussi quand le focus est dans un champ de saisie, comme avant l'étape 10 | Faible : la saisie en cours est validée ou laissée, l'action porte sur la sélection de la liste | À revoir si gênant à l'usage |
| K15 | Le dépôt de fichiers du système dans la liste est refusé (message en français) : aucun type de cue ne lit encore de fichier | Pas de création de cues par glisser-déposer de médias | Phase 3 (types Audio et Vidéo, boîte de choix de disposition) |
| K16 | Le glisser-déposer n'est testé automatiquement que par le modèle de la vue : un vrai geste de souris (`QDrag`) n'est pas simulable de façon fiable sur la plateforme offscreen | Rendu du curseur et de l'indicateur non couverts par `ctest` | Procédure manuelle P2-5, réussie le 2026-11-22 (Linux Mint 22, X11) ; à refaire sous Windows et macOS en phase 9 |
