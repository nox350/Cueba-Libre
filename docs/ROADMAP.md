# Cueba - Libre — Feuille de route

Référence : section 33 du cahier des charges (seule liste de phases qui fait foi), corrigée par `CLAUDE.md`. Chaque phase s'arrête pour validation. Aucune phase n'est enchaînée automatiquement.

| Phase | Contenu | État |
|---|---|---|
| 0 | Architecture et validation technique | **Terminée** (2026-11-21) : documents, socle compilé, 1 test ctest qui passe |
| 1 | Architecture centrale, gestion des projets et moteur de cues | **Terminée** (validée le 2026-11-22) : 11 exécutables de test réussis, procédures P1-1 à P1-3 réussies |
| 2 | Mode Édition, Mode Spectacle, liste des cues et glisser-déposer | **En cours** : étapes 0 à 9 faites (glisser-déposer validé par P2-5 le 2026-11-22) ; restent l'étape 10 (raccourcis, Préférences) et l'étape 11 (fin de phase) |
| 3 | Moteur audio et routage multi-périphériques | Non commencée |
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

Seuls les critères du glisser-déposer sont cochés pour l'instant. Les autres seront vérifiés et cochés à l'étape 11 (fin de phase).

**Moteur**
- [ ] F1. Les règles R1 à R9 sont respectées sur horloge injectée, avec les instants exacts.
- [ ] F2. Les tests du moteur de la phase 1 passent sans modification.
- [ ] F3. STOP pendant une post-attente annule la continuation.
- [ ] F4. PANIC arrête tout, et plus aucune échéance ne reste programmée.

**Commandes**
- [ ] G1. Chaque nouvelle commande fait apply puis revert avec un JSON identique.
- [ ] G2. Coller génère de nouveaux UUID et remappe les cibles internes ; les cibles externes cassées sont signalées.
- [ ] G3. La renumérotation avec permutation passe, et l'unicité est vérifiée avant toute modification.

**Modes**
- [ ] H1. En Spectacle, chaque voie d'édition est refusée et le projet reste identique octet pour octet. Voies testées : menus, raccourcis, menu contextuel, édition directe, inspecteur, coller, dépôt.
- [ ] H2. GO, STOP, Tout arrêter, PANIC et Précédente/Suivante restent actifs en Spectacle.
- [ ] H3. Le changement de mode n'arrête aucune cue.
- [ ] H4. Le mot de passe facultatif est vérifié et n'est jamais stocké en clair.
- [ ] H5. Le Mode Spectacle est visuellement distinct : bandeau, cadre, titre (procédure manuelle).

**Interface**
- [ ] I1. Maj+Échap et F12 agissent même dans un champ de saisie ; Espace et Échap n'y agissent pas.
- [ ] I2. Chaque bouton et chaque élément de menu, y compris le menu contextuel, a une action réelle.
- [ ] I3. Les états prochaine, en cours, pré-attente, post-attente, terminée et échec sont distingués.
- [ ] I4. Recherche, filtre par type, couleurs, regrouper/dissocier, renuméroter, copier/coller/dupliquer fonctionnent et s'annulent.
- [ ] I5. L'inspecteur modifie chaque propriété pertinente par des commandes annulables.

**Glisser-déposer**
- [x] K1. *(`tst_mainwindow`, `tst_inspector`, `tst_listcommands` ; P2-5 réussie)* Réordonner, entrer dans un groupe, sortir, dupliquer : une étape d'annulation par dépôt, y compris avec un filtre actif.
- [x] K2. *(`tst_mainwindow`, `tst_listcommands` ; P2-5 étape 6)* Un dépôt de fichier média sans type compatible donne un message clair et ne crée aucune cue.
- [ ] K3. Le dépôt de plusieurs fichiers propose 4 choix (testés avec un type de test). **Partiel** : les dispositions sont implémentées et testées dans la logique avec un type de test (`tst_listcommands`) ; la boîte de choix n'existe pas encore, elle n'aurait aucun usage avant le premier type média (phase 3).
- [x] K4. *(`tst_mainwindow` ; P2-5 étape 9)* En Spectacle, le dépôt est refusé.

**Préférences**
- [ ] L1. Aller-retour du fichier ; version future et fichier corrompu sans écrasement.
- [ ] L2. Raccourcis modifiables avec détection des conflits.
- [ ] L3. Disposition des panneaux restaurée.

**Global**
- [ ] M1. 0 avertissement, `ctest` à 100 % en Debug, en Release et sous ASan/UBSan.
- [ ] M2. Modification ou filtre à 5 000 cues : médiane < 50 ms en Release.
- [ ] M3. Documentation à jour et procédures P2 écrites.

## Phase 3 — Moteur audio et routage multi-périphériques
Prototype de comparaison miniaudio/RtAudio (critères dans `ARCHITECTURE.md` §2.1), FFmpeg LGPL (si décision (a)), décodage, détection des périphériques, sorties multiples, matrice de routage, niveaux, fondus, boucles, pause/reprise, préchargement, Panic, mesure de dérive entre cartes.

## Phase 4 — Moteur vidéo, sorties multiples, transport déporté
Décodage vidéo FFmpeg, images fixes, horloge A/V, rendu OpenGL, gestionnaire d'écrans et de surfaces, plein écran par écran, duplication, transformations, prévisualisation séparée, panneau de transport déporté branché sur `IPlaybackRegistry`.

## Phase 5 — Éclairage
Moteur d'éclairage, univers DMX en nombre non borné, Art-Net, sACN.

## Phase 6 — MIDI, OSC, Timecode
RtMidi (MIDI entrant/sortant, apprentissage), OSC entrant/sortant, timecode.

## Phase 7 — Timeline, Cue Cart, automatisation avancée
Éditeur de timeline multipiste, groupes Timeline, Cue Cart, auto-continue/auto-follow avancés, cues Fade, Load, Reset, GoTo.

## Phase 8 — Mode Répétition et régie intégrée
Mode Répétition (sorties réelles et automatismes externes inactifs, dans la logique), régie intégrée (section 31).

## Phase 9 — Production
Récupération après erreur, performances, tests de non-régression, paquets Linux, installateur Windows, bundle macOS, inventaire des licences, réévaluation Wayland.
