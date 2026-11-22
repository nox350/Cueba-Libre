# Cueba - Libre

Logiciel professionnel de régie audiovisuelle et de contrôle de spectacle, inspiré des méthodes de travail de QLab 5 (documentation publique uniquement), en développement indépendant. Audio, vidéo et éclairage sont d'égale importance et pilotés par un seul moteur de cues.

Le cahier des charges complet est dans `docs/CAHIER_DES_CHARGES.md`. Ne le relis pas en entier à chaque session : lis uniquement les sections concernées par la tâche en cours. En cas de conflit, **ce fichier prévaut** sur le cahier (voir « Corrections au cahier des charges »).

## Langue et échanges

- Réponds en français. Interface, messages d'erreur et documentation en français ; code et identifiants en anglais.
- Nom à utiliser partout : **Cueba - Libre**.
- Demande-moi avant toute décision structurante (choix de bibliothèque, format de fichier, changement d'architecture).
- Demande-moi avant d'installer un paquet système (`sudo`). Propose la commande, ne l'exécute pas sans mon accord.

## Stack (à confirmer en phase 0, sans rien inventer)

- C++20, Qt 6, CMake. Édition de liens dynamique pour les composants LGPL.
- FFmpeg en configuration compatible LGPL uniquement (jamais de composants GPL ou non libres sans me le signaler).
- Audio : miniaudio ou RtAudio, à évaluer en phase 0. Linux : PipeWire / JACK / ALSA.
- MIDI : RtMidi. OSC et Art-Net : UDP. Projet : JSON (SQLite seulement si justifié).
- Plateforme de développement et de test : Linux Mint. Windows et macOS : compilation et tests seulement quand ils auront réellement été faits.

## Règles strictes

1. Examine le code existant avant de le modifier. Ne remplace pas un module qui fonctionne sans raison justifiée.
2. Jamais de faux : pas de lecture simulée, pas de faux périphériques, pas de listes de périphériques codées en dur, pas de durées de médias inventées, pas de bouton sans action.
3. Une fonctionnalité incomplète est signalée comme telle (dans `FEATURES.md` et dans ta réponse). Ne dis jamais « terminé » parce que ça compile : il faut que les tests correspondants passent.
4. Le projet doit rester compilable en permanence. Compile et teste après chaque changement important, corrige les régressions avant d'avancer.
5. Ne supprime jamais silencieusement une fonctionnalité existante.
6. Pas de dépendance inutile, pas de duplication de code, pas de complexité architecturale superflue.
7. Ne jamais copier de code de QLab ni de ressources graphiques propriétaires. Identité visuelle originale.
8. Chaque dépendance : nom, version, licence, dépôt officiel, obligations de redistribution, restrictions de brevets/codecs. Tiens `DEPENDENCIES.md` et `THIRD_PARTY_LICENSES.md` à jour.
9. Dis explicitement ce qui a été testé sur matériel réel, sur matériel simulé, et sur quelle plateforme. Une plateforme « compilée » n'est pas « testée ».
10. Ne prétends jamais à une synchronisation à l'échantillon près entre périphériques audio indépendants sans l'avoir vérifiée.

## Architecture (principes non négociables)

- Modules indépendants : application, interface, gestion de projet, modèle de cues, moteur d'exécution des cues, planificateur, décodage audio, sortie audio, décodage vidéo, rendu vidéo, gestionnaire de sorties vidéo, bibliothèque multimédia, timeline, communication externe (MIDI/OSC/Art-Net), gestionnaire de matériel, journalisation/récupération, préférences.
- L'interface ne décode ni ne lit jamais de média. Les moteurs média ne dépendent pas de l'interface. Le moteur de cues ne dépend ni de l'affichage ni de la sortie audio.
- Les modules communiquent par des interfaces documentées et des événements maîtrisés ; ils doivent être remplaçables.
- **Toute modification du projet passe par une couche de commandes** (modèle commande / undo-redo). C'est ce qui garantit l'annulation/rétablissement et le verrouillage du Mode Spectacle dans la logique interne, pas seulement dans l'interface.
- Callbacks audio temps réel : aucune allocation mémoire, aucun accès disque, aucun verrou bloquant.
- Le rythme de lecture vidéo n'est jamais dicté par l'interface : décodage, horloge et rendu sont séparés.
- Le panneau de transport contrôle l'instance de lecture réelle, jamais une copie.
- Ne pas coder en dur un nombre de sorties vidéo, de périphériques audio ou d'univers DMX.

## Modèle de cues

- Identifiant interne unique et immuable (UUID), distinct du numéro de cue.
- Numéro modifiable, hiérarchique (1, 1.1, 1.2.1…), jamais utilisé comme identifiant.
- Types extensibles sans réécrire le moteur. Groupes séquentiel, parallèle, timeline, manuel, imbriquables, avec boucles (1 fois, n fois, infini).
- Aucune cue exécutée deux fois par accident ; détection des références invalides et des séquences circulaires.

## Modes de fonctionnement

Trois modes (voir corrections) : **Édition**, **Spectacle**, **Répétition**.
- Spectacle : verrouille structure, propriétés, routage et matériel dans la logique interne ; GO, STOP, PAUSE, RESUME, PANIC, transport, niveaux, Cue Cart, MIDI/OSC restent actifs. Raccourcis et menus ne contournent pas le verrou. Changer de mode n'arrête jamais un média sans confirmation.
- Répétition : ne touche jamais aux sorties de projection réelles ni aux automatismes externes.

## Corrections au cahier des charges (prévalent sur le cahier)

- **Phases** : seule la liste de la section 33 (phases 0 à 9) fait foi. La liste de la section 19 est abandonnée. Phase 0 : architecture et validation technique, puis 1 à 9 comme en section 33.
- **Modes** : le « Mode Live » (section 13) est fusionné dans le « Mode Spectacle » (section 29). Le « mode d'édition restreint » facultatif est supprimé : en Spectacle, la structure est verrouillée.
- **Section 22** : ne pas enchaîner automatiquement phase 0 puis phase 1. Chaque phase s'arrête pour validation de ma part.
- **Cue Cart, timeline, éclairage** : suivent l'ordre de la section 33, pas celui de la section 19.

## Méthode de travail

Pour chaque phase :
1. Lis les sections concernées du cahier et `ROADMAP.md`, `FEATURES.md`.
2. Propose un plan court et attends mon accord pour les décisions structurantes.
3. Implémente par petites étapes vérifiables (une tranche verticale qui fonctionne vaut mieux que dix modules vides).
4. Compile, lance les tests, corrige.
5. Mets à jour la documentation et fais un commit Git clair.
6. **Arrête-toi** à la fin de la phase : résumé de ce qui est fait, testé, cassé, incomplet, risques, prochaine tâche. N'enchaîne pas sur la phase suivante sans mon feu vert.

Tu n'as pas accès à mon matériel (écrans, interfaces audio, projecteurs, contrôleurs MIDI) ni à Windows/macOS : quand un test en dépend, écris la procédure de test et demande-moi de l'exécuter.

## Documentation à maintenir

`ARCHITECTURE.md`, `ROADMAP.md`, `FEATURES.md`, `DEPENDENCIES.md`, `THIRD_PARTY_LICENSES.md`, `BUILD_INSTRUCTIONS.md`, `TESTING.md`, `CHANGELOG.md`, `KNOWN_ISSUES.md` (dans `docs/`, sauf `CHANGELOG.md` à la racine). Après chaque session : implémenté, testé, résultats, bugs, incomplet, prochaine tâche.

## Commandes de build et de test

Prérequis et détails : `docs/BUILD_INSTRUCTIONS.md`. Qt 6.12 LTS (installateur officiel), passée par `CMAKE_PREFIX_PATH`.

```
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH="$HOME/Qt/6.12.<x>/gcc_64"
cmake --build build
ctest --test-dir build --output-on-failure
```

Statut : validées le 2026-11-22 (Qt 6.12.0 dans `~/Qt/6.12.0/gcc_64`, `ctest` à 100 %, 11 exécutables).
