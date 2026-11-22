# Changelog — Cueba - Libre

## [Non publié] — Phase 2 (en cours, depuis le 2026-11-22)
### Ajouté
- Étapes 1 à 8 : Auto-Continue et Auto-Follow dans le moteur ; PANIC et Tout arrêter globaux ; opérations de liste (coller, dupliquer, regrouper, dissocier, déplacer, renuméroter, couleurs, activation) ; préférences machine ; modes Édition et Spectacle ; thème, commandes générales et états visibles ; liste des cues complète ; inspecteur.
- Étape 9 : glisser-déposer dans la liste. On peut réordonner, entrer dans un groupe et en sortir, déplacer plusieurs cues, et dupliquer avec Ctrl. Chaque dépôt est une seule étape d'annulation et les UUID sont conservés. Le glisser est désactivé en Mode Spectacle et refusé par la logique.
- Dépôt de fichiers du système : refus explicite en français jusqu'à la phase 3 ; structure prête (`ICueType::acceptsMediaFile`, `edit::createFromFiles`, `FileDropLayout`).
- Remarque en barre d'état quand une cue en Auto-Continue ou Auto-Follow entre dans un groupe parallèle ou en sort.
- Procédure de secours S1 en cas d'oubli du mot de passe du Mode Spectacle (`docs/TESTING.md`), testée.
### Décisions
- Une cue déposée dans un groupe en cours ne rejoint pas l'exécution en cours de ce groupe (copie figée, boucles comprises) ; elle joue au déclenchement suivant (2026-11-22).
### Vérifié
- `ctest` 14/14 en Debug, Release et ASan/UBSan, Linux Mint 22 uniquement. Procédures P2-1 à P2-4 réussies (utilisateur) ; P2-5 réussie (utilisateur, 2026-11-22).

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
