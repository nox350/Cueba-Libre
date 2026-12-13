# Cueba - Libre — Feuille de route

Référence : section 33 du cahier des charges (seule liste de phases qui fait foi), corrigée par `CLAUDE.md`. Chaque phase s'arrête pour validation. Aucune phase n'est enchaînée automatiquement.

| Phase | Contenu | État |
|---|---|---|
| 0 | Architecture et validation technique | **Terminée** (2026-11-21) : documents, socle compilé, 1 test ctest qui passe |
| 1 | Architecture centrale, gestion des projets et moteur de cues | **Terminée** (validée le 2026-11-22) : 11 exécutables de test réussis, procédures P1-1 à P1-3 réussies |
| 2 | Mode Édition, Mode Spectacle, liste des cues et glisser-déposer | **Terminée et validée** le 2026-11-22 : 16 exécutables de test réussis en Debug, Release et ASan/UBSan, procédures P2-1 à P2-6 réussies ; critères cochés sauf GD3 (partiel), voir « Reste incomplet » |
| 3 | Moteur audio et routage multi-périphériques | **Terminée et validée** le 2026-12-11 : backend PipeWire natif, FFmpeg 9.0.2 LGPL, cue Audio complète, sorties logiques et patch, deux cartes, saut dans une cue ; 30 exécutables de test réussis en Debug, Release et ASan/UBSan, 0 avertissement, TSan propre sur l'audio ; procédures P3-0 à P3-3, P3-5 à P3-7, P3-9, P3-10 (étapes 1 et 2) réussies ; critères cochés sauf N8b, voir « Reste incomplet à la fin de la phase 3 » |
| 4 | Moteur vidéo, sorties multiples et transport déporté | Non commencée |
| 5 | Moteur d'éclairage, DMX, Art-Net et sACN | Non commencée |
| 6 | MIDI, OSC et Timecode | Non commencée |
| 7 | Éditeur de timeline, Cue Cart et automatisation avancée | Non commencée |
| 8 | Mode Répétition et régie intégrée du spectacle | Non commencée |
| 9 | Performances, récupération, tests et versions multiplateformes | Non commencée |

---

## Phase 1 — Architecture centrale, gestion des projets et moteur de cues

Périmètre : cibles `cueba_core`, `cueba_model`, `cueba_commands`, `cueba_project`, `cueba_scheduler`, `cueba_engine` (sans média), `cueba_log`, `cueba_media_api` (interfaces seulement), plus une fenêtre principale minimale qui permet d'exercer ces modules : liste des cues en lecture, création, suppression, GO, STOP, ouvrir, enregistrer. Types de cues de la phase : **Memo, Wait, Groupe (séquentiel, parallèle), Start, Stop**. Ce sont les seuls types exécutables sans média réel. Aucun type audio ou vidéo factice.

### Critères d'acceptation (chacun associé à un test ou une procédure)

**Modèle**
- [x] A1. Chaque cue reçoit un UUID v4 à sa création ; 10 000 créations donnent 10 000 UUID distincts (test).
- [x] A2. Déplacer ou renuméroter une cue ne change pas son UUID (test).
- [x] A3. `CueNumber` (texte alphanumérique) accepte `1`, `1.1`, `1.2.1`, `1a`, `A.3`, `12b.4`, une valeur vide (et retire les espaces de début et de fin), et refuse `1.`, `.1`, `1..2`, `1 a`, `1-2`, `1/2` (test paramétré).
- [x] A4. Tri naturel : `1 < 1.1 < 1.2 < 1.10 < 1a < 2 < 10 < A < a.2 < B`, ordre total et déterministe (test paramétré).
- [x] A5. Un numéro en double dans le projet, sans tenir compte de la casse (`1A` contre `1a`), est refusé par la commande avec un message en français (test).
- [x] A6. Les groupes s'imbriquent sur au moins 8 niveaux ; déplacer un groupe dans son propre descendant est refusé (test).
- [x] A7. Une cible vers un UUID inexistant produit un `ValidationIssue` et la cue n'est pas exécutée (test).
- [x] A8. Une boucle Start A → Start B → Start A est détectée statiquement (avertissement) et à l'exécution, sans blocage ni récursion infinie (test).
- [x] A9. Un nouveau type de cue de test s'enregistre et s'exécute sans aucune modification des fichiers de `cueba_engine` (test + vérification du diff).

**Commandes**
- [x] B1. Toutes les modifications du modèle passent par `CommandDispatcher::execute()`. `Project` n'a aucune méthode publique non `const` (contrôle à la compilation : un test de non-compilation ou un `static_assert` documenté).
- [x] B2. Pour chaque commande d'édition, `apply` puis `revert` redonne un JSON identique au JSON initial (test sur chaque commande).
- [x] B3. Annuler et rétablir sur 100 opérations successives aboutissent à l'état attendu (test).
- [x] B4. Mécanisme de garde : avec le mode forcé à `Show`, toute commande `Edit` est refusée et le modèle reste identique, octet pour octet en JSON (test). (L'interface des modes est en phase 2 ; le verrou logique existe dès la phase 1.)

**Projet**
- [x] C1. Enregistrer puis ouvrir donne un projet identique (UUID, numéros, noms, notes, groupes, ordre, pré/post-attente) (test).
- [x] C2. Un fichier `formatVersion: 2` est refusé avec un message clair et sans plantage (test).
- [x] C3. Un type de cue inconnu est conservé et réécrit à l'identique (test).
- [x] C4. Un JSON corrompu ou tronqué est refusé avec un message clair, et le fichier existant n'est pas modifié (test).
- [x] C5. Écriture atomique : un processus tué pendant l'enregistrement laisse soit l'ancien fichier intact, soit le nouveau complet, jamais un fichier partiel (test avec processus enfant).
- [x] C6. Les chemins de médias sous le dossier du projet sont enregistrés en relatif (test). La relecture après déplacement du dossier complet retrouve les chemins (test).
- [x] C7. *(`tst_mainwindow` et procédure P1-1 réussie)* Nouveau, Ouvrir, Enregistrer, Enregistrer sous : fonctionnels dans la fenêtre (procédure manuelle dans `TESTING.md`).

**Moteur**
- [x] D1. GO exécute la cue sélectionnée puis avance la sélection à la cue suivante (test).
- [x] D2. Groupe séquentiel : les enfants s'exécutent dans l'ordre, chacun démarrant à la fin du précédent (Wait), avec un écart mesuré sur l'horloge injectée égal à la valeur attendue (test).
- [x] D3. Groupe parallèle : tous les enfants démarrent au même instant d'horloge (test).
- [x] D4. Groupes imbriqués séquentiel dans parallèle dans séquentiel : ordre de démarrage conforme à une trace attendue (test).
- [x] D5. Pré-attente et post-attente respectées sur l'horloge injectée (test) ; sur l'horloge réelle, écart inférieur à 5 ms sur 100 essais (test de mesure, toléré et signalé si la machine est chargée).
- [x] D6. STOP arrête toutes les cues actives ; STOP sur une cue n'arrête que ses descendants (test).
- [x] D7. Relancer une cue déjà en cours suit la politique `Ignore` par défaut, sans double exécution (test).
- [x] D8. Une cue désactivée n'est pas exécutée et la séquence continue (test).

**Global**
- [x] E1. `cmake --build` sans avertissement en `-Wall -Wextra -Wpedantic` ; `ctest` passe à 100 %.
- [x] E2. *(`tst_mainwindow` et revue P1-3 réussie)* Interface en français ; aucun bouton ou menu visible sans action réelle (revue manuelle, procédure dans `TESTING.md`).
- [x] E3. `FEATURES.md`, `CHANGELOG.md`, `TESTING.md`, `KNOWN_ISSUES.md` à jour.

---

## Phase 2 — Modes, liste des cues, glisser-déposer
Mode Édition, Mode Spectacle (fusionné avec l'ancien « Mode Live »), interface du changement de mode sans arrêt des médias, liste des cues complète, inspecteur, copier-coller, glisser-déposer interne et depuis le système de fichiers, renumérotation automatique.

### Critères d'acceptation (chacun associé à un test ou une procédure)

Vérifiés le 2026-11-22 (Linux Mint 22, X11). Un critère n'est coché que s'il est prouvé par un test automatique ou par une procédure manuelle réussie par l'utilisateur.

**Moteur**
- [x] F1. *(`tst_engine` : `autoContinueStartsNextFromActionStart`, `autoFollowStartsNextAfterEndPlusPostWait`, `mixedChainExactTimes`, `stopCancelsContinuation`, `failedCueDoesNotContinue`, `chainSkipsDisabledCue`, `goSkipsTheChain`, `startCueTriggerFollowsContinuation`, `continuationCyclesAreBounded`, `sequentialGroupWithAutoContinueChild`, `parallelGroupIgnoresChildContinuation`)* Les règles R1 à R9 sont respectées sur horloge injectée, avec les instants exacts. Le cas « cue en erreur » de R4 a été ajouté à l'étape 11.
- [x] F2. *(`git diff 70c8644..HEAD -- tests/engine/` : uniquement des ajouts, aucune ligne de test de phase 1 modifiée ni retirée)* Les tests du moteur de la phase 1 passent sans modification.
- [x] F3. *(`tst_engine::stopCancelsContinuation`)* STOP pendant une post-attente annule la continuation.
- [x] F4. *(`tst_engine::panicStopsEverythingAndClearsSchedule`)* PANIC arrête tout, et plus aucune échéance ne reste programmée.

**Commandes**
- [x] G1. *(`tst_listcommands::everyListEditRoundTrips`, `tst_commands`)* Chaque nouvelle commande fait apply puis revert avec un JSON identique.
- [x] G2. *(`tst_listcommands`, P2-3 étape 2)* Coller génère de nouveaux UUID et remappe les cibles internes ; les cibles externes cassées sont signalées.
- [x] G3. *(`tst_listcommands`)* La renumérotation avec permutation passe, et l'unicité est vérifiée avant toute modification.

**Modes**
- [x] H1. *(`tst_mainwindow::showModeLocksEveryEditingPath`, `tst_inspector::showModeIsReadOnlyAndLocked`, `preferencesAreAppliedAndSaved` ; P2-1)* En Spectacle, chaque voie d'édition est refusée et le projet reste identique octet pour octet. Voies testées : menus, raccourcis, menu contextuel, édition directe, inspecteur, coller, dépôt ; et depuis l'étape 10, Monter / Descendre et Préférences.
- [x] H2. *(`tst_mainwindow::operationsStayActiveInShowMode`, `showModeKeepsStopAllAndNavigation` ; P2-1 étape 4)* GO, STOP, Tout arrêter, PANIC et Précédente/Suivante restent actifs en Spectacle.
- [x] H3. *(`tst_mainwindow::operationsStayActiveInShowMode` ; P2-1 étape 2)* Le changement de mode n'arrête aucune cue.
- [x] H4. *(`tst_settings`, `tst_mainwindow::showPasswordProtectsLeaving`, `passwordChangeRequiresCurrentAndIsIndicated`, `passwordNeverReachesTheLog` ; P2-1 étape 6, P2-6)* Le mot de passe facultatif est vérifié et n'est jamais stocké en clair (ni écrit dans le journal).
- [x] H5. *(P2-1 réussie)* Le Mode Spectacle est visuellement distinct : bandeau, cadre, titre.

**Interface**
- [x] I1. *(`tst_mainwindow::globalStopAndPanicWorkEverywhere`, `spaceGoesOnlyOutsideTextFields`, `listShortcutsDoNothingInTextFields` ; P1-2, P2-6)* Maj+Échap et F12 (depuis le 2026-12-13 : Maj+Échap = PANIC, Maj+F12 = Tout arrêter) agissent même dans un champ de saisie ; Espace et Échap n'y agissent pas.
- [x] I2. *(`tst_mainwindow::everyMenuActionHasARealAction`, `controlPanelButtonsCarryRealActions` ; P2-2, P2-3)* Chaque bouton et chaque élément de menu, y compris le menu contextuel, a une action réelle.
- [x] I3. *(`tst_mainwindow::outcomesAndPlayheadAreShown`, `preAndPostWaitStatesAreShown` ; P2-2)* Les états prochaine, en cours, pré-attente, post-attente, terminée et échec sont distingués. La pré-attente et la post-attente ont été ajoutées au test à l'étape 11.
- [x] I4. *(`tst_mainwindow`, `tst_listcommands` ; P2-3)* Recherche, filtre par type, couleurs, regrouper/dissocier, renuméroter, copier/coller/dupliquer fonctionnent, et les modifications s'annulent. La recherche et le filtre ne modifient pas le projet : ils n'ont rien à annuler.
- [x] I5. *(`tst_inspector` ; P2-4)* L'inspecteur modifie chaque propriété pertinente par des commandes annulables.

**Glisser-déposer** (critères GD1 à GD4 ; à ne pas confondre avec les problèmes connus K1, K2… de `KNOWN_ISSUES.md`)
- [x] GD1. *(`tst_mainwindow`, `tst_inspector`, `tst_listcommands` ; P2-5 réussie)* Réordonner, entrer dans un groupe, sortir, dupliquer : une étape d'annulation par dépôt, y compris avec un filtre actif.
- [x] GD2. *(`tst_mainwindow`, `tst_listcommands` ; P2-5 étape 6)* Un dépôt de fichier média sans type compatible donne un message clair et ne crée aucune cue.
- [ ] GD3. Le dépôt de plusieurs fichiers propose 4 choix (testés avec un type de test). **Partiel, non coché** :
  - les trois dispositions (cues indépendantes, groupe séquentiel, groupe parallèle) sont implémentées et testées dans la logique avec un type de test (`tst_listcommands::createFromFilesLayouts`) ;
  - la boîte de choix n'existe pas, ni le quatrième choix (« ajouter au groupe existant ») ;
  - sans type de cue qui lit un fichier, la boîte n'aurait aucun usage réel. **Reporté en phase 3**, avec le type Audio.
- [x] GD4. *(`tst_mainwindow::showModeLocksEveryEditingPath` ; P2-5 étape 9)* En Spectacle, le dépôt est refusé.

**Préférences**
- [x] L1. *(`tst_settings`, `tst_mainwindow::preferencesWriteFailureChangesNothing`)* Aller-retour du fichier ; version future et fichier corrompu sans écrasement.
- [x] L2. *(`tst_shortcuts`, `tst_preferencesdialog`, `tst_mainwindow` ; P2-6 réussie)* Raccourcis modifiables avec détection des conflits.
- [x] L3. *(`tst_mainwindow::panelLayoutIsRestored` ; P2-2 étape 4)* Disposition des panneaux restaurée.

**Global**
- [x] M1. *(2026-11-22 : compilation complète de chaque configuration, `ctest` 16/16 en Debug, en Release et sous ASan/UBSan, aucune erreur de sanitizer)* 0 avertissement, `ctest` à 100 % en Debug, en Release et sous ASan/UBSan.
- [x] M2. *(mesures du 2026-11-22, Release, `TESTING.md`)* Modification ou filtre à 5 000 cues : médiane < 50 ms en Release. Mesuré : modification **8,9 ms**, filtre **4,2 ms**. Le seuil automatique des tests est plus large (500 ms) : il détecte les régressions grossières, la valeur fine est relevée à chaque fin de phase.
- [x] M3. *(`FEATURES.md`, `TESTING.md`, `CHANGELOG.md`, `KNOWN_ISSUES.md`, `ARCHITECTURE.md`, `README.md`)* Documentation à jour et procédures P2-1 à P2-6 écrites et réussies.

### Reste incomplet à la fin de la phase 2 (signalé, rien n'est retiré)
- **GD3** : boîte de choix pour un dépôt de plusieurs fichiers, et création de cues par dépôt de fichiers → phase 3, avec le type Audio.
- **PAUSE ALL, RESUME ALL, RESTART** → phase 3, avec les médias.
- **Listes de cues** : affichées, mais ni créées, ni renommées, ni supprimées dans l'interface (problème connu K9). Je propose la phase 7, avec le Cue Cart et les listes multiples : **à confirmer par vous**.
- **Groupe séquentiel à avance manuelle** → phase 7, avec le Groupe manuel.
- **Plusieurs dispositions nommées de l'espace de travail**, et interface de régie sur plusieurs écrans : seule la dernière disposition est restaurée.
- **Mode Répétition** → phase 8.
- **Windows et macOS** : ni compilés ni testés (problème connu K4) → étape de portabilité, avant la phase 4 (décision du 2026-12-11).

## Phase 3 — Moteur audio et routage multi-périphériques
Plan validé le 2026-11-22 (avec vos ajustements). Étapes :
0. FFmpeg LGPL.
1. Prototype de mesure de la bibliothèque audio (**point d'arrêt**).
2. Cœur temps réel hors périphérique (files sans verrou, mixeur).
3. Décodage et sondage.
4. Périphériques et moteur.
5. Type de cue Audio et moteur de cues, avec un chemin minimal pour entendre un son : menu « Nouvelle cue Audio », champ fichier dans l'inspecteur, stéréo sur un seul périphérique (**point d'arrêt**).
6. Routage, matériel et interface, découpée en 6a, 6b et 6c. **Ordre validé le 2026-11-23 : 6a, puis 7, puis 6c, puis 6b, puis 8.**
   - **6a** (faite) : saisie en cours, nom automatique, journal, veille, durée réelle et progression, Début / Fin, vumètres.
   - **6c** (après l'étape 7) : sorties logiques du projet, patch machine, fenêtre Périphériques, matrice de routage par cue, verrou en Spectacle (N10), deux cartes (N8a) et multicanal (N8b). **Plan validé le 2026-11-26** (sorties par identifiant, patch par projet dans les préférences, une sortie par cue, aucun repli vers une autre sortie). Sous-étapes : 6c.1 modèle et format 3 (**faite**), 6c.2 patch et moteur (**faite**, contrôle Razer réussi), puis arrêt ; 6c.3 fenêtre Périphériques (**faite**), 6c.4 inspecteur et matrice (**faite**), puis arrêt ; 6c.5 documentation et procédures P3-7 (P3-8 exFAT facultative).
   - **6b** (après la 6c ; **gardée, voulue par l'utilisateur**) : **plan accepté le 2026-11-27 ; 6b.1 moteur audio (fait), 6b.2 moteur de cues (fait), 6b.3 interface (fait) ; procédure P3-9 réussie le 2026-11-27 (3 défauts trouvés et corrigés)** :
     - repositionnement dans une cue en cours ou en pause : clic sur la barre du panneau, saisie d'un temps mm:ss.t ; précis, sans clic, silence de 30 ms au plus ;
     - « Lancer à… » une position, sans jamais modifier le Début enregistré ;
     - relance d'une cue en échec à la position de l'échec ;
     - commandes sur la cible du transport ;
     - position journalisée toutes les 5 s ;
     - actif en Spectacle ;
     - tests en pause, dans une boucle infinie, au-delà de la fin, pendant un fondu, après le rebranchement, sur MP3, WAV et FLAC.
7. Dépôt de fichiers audio, qui ferme GD3 et K15 ; chemins relatifs au projet (format 2) ; fichiers manquants et reliaison ; type détecté par le contenu ; « Choisir… » limité aux formats lisibles. **Faite (2026-11-23, points 7.1 à 7.5) ; procédure P3-5 réussie le 2026-11-23.**
   - **7b. Regrouper pour l'export** (cahier §10, « paquet de projet »). **Faite (2026-11-23, points 7b.1 à 7b.3) ; procédure P3-6 réussie (2026-11-26).**
     - décisions de l'utilisateur : rangement par genre (medias/Sons, Vidéos, Images) ; introuvables listés, regroupement possible quand même ; empreinte SHA-256 pendant la lecture de la source, puis relecture de la copie ; un dossier, sans zip ;
     - ajouts demandés : FAT32/exFAT vérifiés avant la copie (4 Go, caractères interdits, casse) ; dossier de travail dans le même dossier parent ; ni mot de passe ni patch audio dans le paquet (test dédié) ; rapport sans chemin de la machine ; priorité basse et avertissement si des cues jouent.
8. Fin de phase.

Décisions :
- une cue sur **un seul périphérique physique** ;
- tampon de 256 trames par défaut ;
- pas de reprise automatique après la perte d'un périphérique ;
- vitesse de lecture et zones de boucle en phase 7 ;
- FFmpeg **9.0.2**.

### Prototype (étape 1) : critères qui décident de la bibliothèque
- **P1** : énumération réelle, 100 % des sorties, aucune inventée.
- **P2** : 2 périphériques en même temps pendant 30 min, **0 xrun à 256 trames / 48 kHz**. 128 trames est mesuré pour information.
- **P3** : 8 canaux, chaque fréquence sur son canal, séparation ≥ 40 dB.
- **P4** : 32 voix, callback < 50 % de la période.
- **P5** : débranchement détecté en ≤ 2 s sans plantage, l'autre sortie sans xrun ; réapparition en ≤ 5 s.
- **P6** : dérive entre cartes, mesurée seulement.
- Si miniaudio échoue, RtAudio est prototypé. Si miniaudio **et** RtAudio échouent sur P3 ou P5, un backend PipeWire natif (libpipewire) est prototypé aussi.

### Critères d'acceptation (chacun associé à un test ou une procédure)
- [x] N1. FFmpeg liée en LGPL 2.1+, vérifiée par `tst_ffmpeg_license` et au démarrage ; aucune bibliothèque GPL ni non libre. *(`tst_ffmpeg_license`, vérification au démarrage : « FFmpeg 9.0.2-cueba-libre (LGPL 2.1+) » ; validé le 2026-12-11)*
- [x] N2. Bibliothèque audio choisie d'après P1 à P6, résultats documentés. *(P3-0 : miniaudio échoue sur P5 (blocage au débranchement), RtAudio et PipeWire natif comparés, PipeWire natif retenu ; résultats dans TESTING.md ; validé le 2026-12-11)*
- [x] N3. 0 allocation et aucun verrou dans le callback (test par compteurs) ; files sans verrou propres sous TSan. *(`tst_mixer`, compteur d'allocations pendant `render()` ; TSan sans rapport sur les suites audio, 2026-12-11)*
- [x] N4. WAV, AIFF, FLAC, MP3, AAC, Vorbis et Opus décodés, avec une durée réelle exacte à ± 1 trame. *(`tst_audiodecode`, fichiers générés pendant les tests ; validé le 2026-12-11)*
- [x] N5. Mixeur numériquement exact : gains, balance, routage, courbes de fondu, jonction de boucle ; pause / reprise sans clic ; démarrage à la trame demandée. *(`tst_mixer`, `tst_audioengine` ; P3-9 et P3-10 étape 1 : sauts mesurés sans clic ni trou ; validé le 2026-12-11)*
- [x] N6. Cycle complet de la cue Audio : préchargement, GO, fin, Auto-Follow, STOP avec fondu, Tout arrêter, PANIC, PAUSE / RESUME / PAUSE ALL / RESUME ALL / RESTART. *(`tst_audioexecutor`, `tst_engine`, `tst_enginehost`, `tst_mainwindow` ; P3-2 ; validé le 2026-12-11)*
- [x] N7. Énumération réelle, sans liste codée en dur ; déconnexion signalée sans plantage, les autres continuent ; réouverture au retour. *(`tst_pipewire` avec le vrai PipeWire ; P3-1 et P3-7, débranchement réel du Razer ; validé le 2026-12-11)*
- [x] N8a. Deux cartes réelles : deux cues sur deux périphériques en même temps, chacune sur le sien seulement ; arrêter l'une ou débrancher sa carte n'affecte pas l'autre. *2026-11-27 (P3-7) : Razer USB et sortie numérique AMD, mesurés par leur monitor ; écouté sur le Razer seulement. **Cochée avec réserve le 2026-12-11** (décision de l'utilisateur) : mesurée sur deux cartes, écoutée sur le Razer seulement.*
- [ ] N8b. Multicanal réel : routage de canaux individuels sur une interface de plus de 2 canaux. *2026-11-26 (P3-7) : mesuré sur un périphérique virtuel de 8 canaux seulement. À cocher quand une vraie interface de plus de 2 canaux aura été testée.*
- [x] N9. Dépôt de fichiers audio avec les 4 choix (ferme GD3), une étape d'annulation, refus en Spectacle. *(P3-5 réussie le 2026-11-23, avec une limite connue acceptée ; GD3 fermé ; validé le 2026-12-11)*
- [x] N10. Routage, patch et matériel verrouillés dans la logique en Spectacle ; niveaux en direct actifs. *(`tst_mainwindow`, `tst_outputcommands`, `tst_inspector` ; P3-7 ; validé le 2026-12-11)*
- [x] N11. Dérive entre cartes mesurée et documentée ; aucune promesse « à l'échantillon près ». *(P3-10 étape 2, 2026-12-10 : Razer −24,2 ppm, AMD −25,2 ppm par rapport à l'horloge du système ; écart ≈ 1 ppm, ~3,6 ms par heure ; une séance, sur le PC de développement ; à remesurer sur la machine de spectacle. P2 : 0 xrun, 1 appel en retard sur 374 861 accepté par l'utilisateur)*
- [x] N12. 0 avertissement ; `ctest` à 100 % en Debug, en Release, sous ASan/UBSan et sous TSan (audio) ; documentation et procédures P3 à jour. *(2026-12-11 : recompilation complète, 0 avertissement ; 30/30 en Debug, Release, ASan/UBSan ; TSan : 24 suites sans rapport dont toutes celles de l'audio, rapports K29 seulement dans les suites d'interface ; TESTING.md à jour)*

N1 sera coché à la fin de la phase, avec les autres. À ce jour, il est déjà prouvé par `tst_ffmpeg_license`.

### Reste incomplet à la fin de la phase 3 (signalé, rien n'est retiré)
- **N8b** : routage multicanal mesuré seulement sur un périphérique virtuel de 8 canaux ; à vérifier sur une vraie interface de plus de 2 canaux quand elle sera disponible.
- **P3-4** (veille de Cinnamon) : à faire **sur la machine de spectacle**, avant le premier spectacle (le PC de développement ne sert jamais en spectacle).
- **N8a** : sortie numérique AMD mesurée, jamais écoutée.
- **N11** : dérive mesurée une fois, sur le PC de développement ; à remesurer sur la machine de spectacle et ses cartes.
- **K33** : l'estimation « fréquence réelle » est faussée les premières minutes (premier repère) ; **K34** : pertes de périodes dans la capture par monitor de PipeWire 1.0.5, sortie physique non vérifiée.
- P3-8 (exFAT) : facultative, non faite.

## Étape de portabilité — version 0.3 sur Linux, Windows et macOS (avant la phase 4)
Décidée le 2026-12-11 avec l'utilisateur : une version installable **0.N à la fin de chaque phase N**, pour Linux, Windows et macOS (1.0 après la phase 9). Plan accepté le 2026-12-11 :
1. **Fait sous Linux le 2026-12-11** (Windows et macOS : code écrit, **pas encore compilé**, ce sera au point 3). Isoler le code propre à Linux : blocage de la veille (logind/DBus ; `SetThreadExecutionState` sous Windows ; `IOPMAssertion` sous macOS), écriture atomique (`fsync` ; `FlushFileBuffers` ; `F_FULLFSYNC`), PipeWire et DBus facultatifs dans CMake selon le système.
2. **Écrit le 2026-12-11**, 0 avertissement et tests à 100 % sur les trois systèmes (passage `48785209335`) ; minuteurs de Windows : écart D5 passé de 13,5 ms à 1,0 ms sur GitHub (testé par `tst_miniaudio` avec le périphérique « null » sur les trois systèmes, ASan et TSan propres ; **jamais essayé sur une vraie carte** : procédures du point 6). Backend audio **miniaudio** (WASAPI sous Windows, CoreAudio sous macOS) derrière `IAudioBackend` : énumération réelle, débranchement signalé, aucune allocation dans le temps réel, mêmes compteurs. PipeWire natif reste le backend Linux.
3. **Fait le 2026-12-11** (huit passages ; `ctest` à 100 % et 0 avertissement sur les trois systèmes, passage `48766793035`). **GitHub Actions** (déclenché aux versions et à la demande seulement ; dépôt rendu public le 2026-12-12, le quota de minutes du dépôt privé étant épuisé) : compilation et `ctest` sur Linux, Windows (MSVC) et macOS ; FFmpeg LGPL compilé et mis en cache ; Qt 6.12 depuis les serveurs officiels.
4. **Fait le 2026-12-11** (préversion d'essai `essai-0.3.0-1` publiée sur GitHub Releases ; **aucun paquet essayé sur une vraie machine Windows ou Mac**). Paquets : **.deb** (Debian, Ubuntu, Linux Mint, ajouté à la demande de l'auteur : installé dans `/opt/cueba-libre`, entrée de menu), **AppImage** (Linux sans installation, `tools/make-appimage.sh`), **installateur NSIS** (Windows, CPack), **.dmg** pour Mac Apple (arm64) et Mac Intel (x86_64), macOS 14.4 minimum pour les deux (exigé par les binaires de Qt 6.12). Non signés : avertissement SmartScreen ; sous macOS, première ouverture par clic droit › Ouvrir. Sur GitHub, chaque paquet est fabriqué puis démarré tel quel (Windows : installation et désinstallation silencieuses). Icônes tirées de l'icône de l'auteur (`tools/make-icons.sh`). **Licence du projet : GPL-3.0-or-later**, décidée par l'auteur le 2026-12-11 (`LICENSE`, jointe aux paquets).
4b. **Écrit le 2026-12-12** (demande de l'auteur) : **ouverture des projets `.cueba` par double-clic**. Le type de fichier est déclaré par chaque paquet (`.deb` : type `application/x-cueba-libre` et lanceur ; Windows : registre, retiré à la désinstallation ; macOS : `CFBundleDocumentTypes`) ; l'AppImage ouvre un fichier passé en argument, sans association. **Une seule copie de l'application par utilisateur** (décision de l'auteur) : un fichier ouvert alors que Cueba - Libre tourne est remis à la copie ouverte (`SingleInstance`, Qt Network), qui le refuse en Mode Spectacle sans boîte de dialogue ni arrêt, et demande sinon les mêmes confirmations que le menu Ouvrir ; une copie qui ne répond pas n'est jamais doublée. Vérifié sous Linux (essais et vraie application), puis par la CI sur les trois systèmes ; vrai double-clic : procédures du point 6.
5. **Fait le 2026-12-12**. Licences : chaque paquet contient `LISEZMOI.txt` (composants, sources, remplacement des bibliothèques) et les textes de licence de tout ce qu'il embarque (Qt LGPL-3.0 et ses 60 composants tiers tirés du SBOM, FFmpeg LGPL-2.1, ICU sous Linux, miniaudio sous Windows et macOS, runtime de l'AppImage avec libfuse). Chaque bibliothèque Qt embarquée sous Linux vérifiée dans le SBOM : aucune GPL seule. **Sources jointes à chaque version** (décision de l'auteur) : Cueba - Libre, FFmpeg, qtbase/qtsvg/qtwayland, libfuse et runtime de l'AppImage, par `tools/make-source-archives.sh` (job « Sources » de la CI). Contrôle automatique des licences de chaque paquet sur les trois systèmes (`tools/check-package-licenses.py`).
6. **Écrit le 2026-12-12** : procédures d'essai `docs/ESSAIS_WINDOWS_MACOS.md` (E1 à E10 : installation, sorties, lecture, fenêtre cachée, débranchement, gauche/droite, Mode Spectacle et veille, fichiers `.cueba` et copie unique, désinstallation), pour Windows (utilisateur) et macOS (une seconde personne, essais plus espacés). Mesure de K35/K36 sur vraie machine : **le moteur mesure lui-même la ponctualité de ses réveils** et en écrit le bilan au journal à la fermeture (décision de l'auteur : dans l'application plutôt que des programmes d'essai à part). **Aucune procédure encore exécutée.**
7. Version **0.3** sur GitHub Releases ; sa note dit ce qui a été essayé, sur quoi, et ce qui ne l'a pas été. **Essais réels faits sous Windows** le 2026-12-12 (E1 à E10, préversion 2) et le 2026-12-13 (E3 et E4, préversion 3) : réussis ; K40 et K42 corrigés, K36 reste ouvert (problème connu de la 0.3). **Version 0.3.0 étiquetée le 2026-12-13** (accord de l'auteur), Mac annoncé « jamais essayé ».

Critères :
- [x] V1. Le projet se compile sans avertissement sur Linux, Windows et macOS (GitHub Actions) ; `ctest` à 100 % sur les trois. *2026-12-11 : atteint (passage `48766793035`) ; à garder vrai jusqu'à la 0.3, avec le backend miniaudio. 2026-12-13 : vrai pour la 0.3.0 (passage `49080887982` : 0 avertissement, Linux 32/32, Windows 29/29, Mac Apple et Mac Intel 29/29).*
- [ ] V2. Sous Windows et macOS : énumération réelle des sorties, son joué, débranchement signalé sans plantage (procédures réelles). *Assoupli par décision de l'auteur (2026-12-12) : la 0.3 sort dès l'essai réel sous **Windows** ; macOS y est annoncé « jamais essayé sur un vrai Mac », et les essais du Mac sont traités dès leur arrivée (0.3.1 si besoin). 2026-12-13 : **Windows atteint** (essais réels E1 à E10, puis E3/E4) ; macOS en attente des essais.*
- [x] V3. Aucun composant GPL ni non libre dans les paquets ; licences jointes. *2026-12-12 : textes joints et contrôlés sur les trois systèmes ; liste des modules Qt revue sous Linux (SBOM) ; à cocher avec la 0.3, quand les archives source seront jointes à la version. 2026-12-13 : archives source jointes à la 0.3.0, empreintes vérifiées.*
- [x] V4. Trois paquets installables publiés pour la 0.3, avec ce qui a été testé où. *2026-12-13 : version [0.3.0](https://github.com/nox350/Cueba-Libre/releases/tag/v0.3.0) publiée (cinq paquets, sept archives source et leurs empreintes).*

## Version 0.3.1 (corrections, en préparation)
Décidé avec l'auteur le 2026-12-13 : la 0.3.1 regroupe la correction de K36 (Windows) et les corrections tirées des premiers essais sur un vrai Mac ; elle sort quand ces essais sont faits. Elle se prépare sur la branche `version-0.3`, partie de `v0.3.0`, qui ne reçoit que des corrections (reportées aussi sur `main`) ; la phase 4 avance sur `main` en parallèle. Fait : K36 corrigé dans le code (2026-12-13), à vérifier par un essai E3/E4 sur le PC Windows de l'auteur.

Contenu décidé avec l'auteur le 2026-12-13, après le premier essai sur un vrai Mac :
- défauts : K43 (double-clic sur un projet sous macOS), K44 (routage en direct sous macOS), K45 (colonne Durée), K46 (fondu de sortie à la fin naturelle de la cue), K47 (décalage entre deux cues lancées ensemble) ;
- petites demandes : déposer un fichier n'importe où dans la fenêtre (ajouté en fin de liste) ; dernier dossier mémorisé ; menu « Fichiers récents » ; **PANIC en fondu** (premier appui : fondu de tout, durée réglable, 1 s par défaut ; second appui pendant le fondu : coupure immédiate ; « Tout arrêter » garde le fondu propre à chaque cue) ; **deux boutons Pause** dans la fenêtre, « Pause cible » et « Tout en pause », qui basculent en « Reprendre » (décisions de l'auteur, 2026-12-13).
- K47 : préchargement des fichiers des cues qui partent ensemble (piste de l'auteur), départ au même instant.
- K44 (décision de l'auteur, 2026-12-13) : une modification faite pendant la lecture s'applique **au prochain départ** ; l'interface le dit clairement. L'application en direct (niveau, balance, routage) est reportée en phase 7.
- **Enchaînements** (décision de l'auteur, 2026-12-13) : colonne « Enchaînement » dans la liste, montrant pour chaque cue si elle démarre avec la précédente, après elle, ou rien ; noms plus parlants qu'Auto-Continue / Auto-Follow, réglables **depuis l'une ou l'autre cue** (« lance la suivante à son départ / à sa fin », ou « démarre avec / après la précédente »), avec des libellés qui disent la même chose dans les deux sens.

## Personnalisation de l'interface (demande de l'auteur, 2026-12-13 : rapidement, avec la phase 4)
Plutôt que des options figées : une interface réglable **en direct, telle qu'elle apparaît** (WYSIWYG). Boutons de commande choisis et placés par l'utilisateur (Pause par exemple), panneaux et vumètres affichés ou non, colonnes au choix, taille de l'affichage (régie loin de l'écran), interface sobre (rien qui attire l'œil inutilement, couleurs moins voyantes). Disposition enregistrée dans les préférences de la machine, modifiable seulement en Mode Édition. **Décidé par l'auteur le 2026-12-13 : rapidement, avant la phase 9, si possible avec la phase 4.** Pour ne pas refaire l'éditeur à chaque phase, il s'appuie sur un catalogue de commandes et d'éléments d'affichage : chaque phase suivante (vidéo, éclairage, timeline) y inscrit les siens, qui deviennent aussitôt plaçables. Le bouton Pause demandé arrive dès la 0.3.1, en bouton fixe.
Demande de l'auteur (2026-12-13) : **inspecteur placé sous la liste, en onglets de paramètres**, l'onglet choisi restant affiché quand on change de cue ; prévu avec cette personnalisation (phase 4).

## Phase 4 — Moteur vidéo, sorties multiples, transport déporté
Décodage vidéo FFmpeg, images fixes, horloge A/V, rendu par Qt RHI (décision de l'auteur, 2026-12-13 : Direct3D, Metal, OpenGL ou Vulkan selon le système, et une préférence « Moteur graphique »), gestionnaire d'écrans et de surfaces, plein écran par écran, duplication, transformations, prévisualisation séparée, panneau de transport déporté branché sur `IPlaybackRegistry`.

Exigence de l'auteur (2026-12-13) : **les vidéos à 24 images par seconde ou moins doivent être lues correctement** (23,976, 24, 25, 30, 15, 12…, et cadence variable). Chaque image est montrée selon son horodatage (PTS) face à l'horloge de lecture, jamais selon une cadence supposée ni selon le rafraîchissement de l'écran. Une image reste à l'écran le temps qu'il faut, sur plusieurs rafraîchissements s'il le faut. La durée et la cadence viennent du fichier, rien n'est inventé. Essais prévus : fichiers à 24, 23,976, 25, 15 et à cadence variable sur un écran à 60 Hz, contrôle de la durée totale, de la dérive face au son et des images sautées ou doublées (au journal).

## Phase 5 — Éclairage
Moteur d'éclairage, univers DMX en nombre non borné, Art-Net, sACN.

## Phase 6 — MIDI, OSC, Timecode
RtMidi (MIDI entrant/sortant, apprentissage), OSC entrant/sortant, timecode. Déclenchement à une heure d'horloge, à côté du timecode (demandé le 2026-11-23). Cas à définir à ce moment-là : heure déjà passée, changement de l'horloge du PC, heure d'été ou d'hiver.

## Phase 7 — Timeline, Cue Cart, automatisation avancée
Éditeur de timeline multipiste, groupes Timeline, Cue Cart, auto-continue/auto-follow avancés, cues Fade, Load, Reset, GoTo. Modification en direct d'une cue en cours (niveau, balance, routage : K44, décision de l'auteur du 2026-12-13). Retours du premier essai Mac (2026-12-13), placés ici avec l'accord de l'auteur : barre de défilement d'un groupe qui déplace toutes ses cues (K48) ; modification commune de plusieurs cues sélectionnées ; forme d'onde des fichiers, Début et Fin réglés au curseur sur cette forme d'onde, fondus visibles.

## Phase 8 — Mode Répétition et régie intégrée
Mode Répétition (sorties réelles et automatismes externes inactifs, dans la logique), régie intégrée (section 31).

## Phase 9 — Production
Récupération après erreur, performances, tests de non-régression, paquets Linux, installateur Windows, bundle macOS, inventaire des licences, réévaluation Wayland.

Reporté ici par décision de l'auteur (2026-12-12) : **icône propre aux fichiers `.cueba`** (aujourd'hui, celle de l'application sur les trois systèmes). Le dessin reste à décider avec l'auteur (le sien, ou une icône de document dérivée de la sienne, à valider) ; le branchement est prêt à suivre : `tools/make-icons.sh`, type MIME Linux, `DefaultIcon` du registre Windows, `CFBundleTypeIconFile` sous macOS.
