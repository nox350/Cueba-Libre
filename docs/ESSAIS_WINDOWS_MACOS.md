# Cueba - Libre — Essais sur Windows et macOS

Ces essais servent à vérifier Cueba - Libre sur un vrai ordinateur Windows ou Mac. Jusqu'ici, il n'a tourné que sur les machines virtuelles de GitHub, qui n'ont ni écran ni carte son. Chaque essai dit ce qu'il faut faire et ce qu'on doit voir ou entendre. Il n'y a pas de bonne ou de mauvaise réponse : un écart est justement ce qu'on cherche. Notez-le tel quel.

Durée : environ 45 minutes, sans compter l'essai facultatif de veille. Les essais peuvent se faire en plusieurs fois.

> **Prudence.** Il s'agit d'une préversion d'essai : ne l'utilisez pas pour un vrai spectacle. Avant chaque essai qui joue du son : **volume du système vers 20 %** et casque **posé à côté**, pas sur les oreilles. Pour tout arrêter à tout moment : **Échap** (PANIC, avec la liste sélectionnée) ou **Maj+Échap** (PANIC, partout). À partir des préversions 4 ; avant : Échap = Tout arrêter, F12 = PANIC.

## Ce qu'il faut

- **Windows** : Windows 10 ou 11, 64 bits.
- **Mac** : **macOS 14.4 ou plus récent**, sur processeur Apple ou Intel. Pour vérifier :  › À propos de ce Mac. Sous macOS 13 ou plus ancien, l'application ne démarre pas ; c'est prévu, inutile d'essayer.
- Un ou deux fichiers audio (MP3, WAV, FLAC…), de préférence en **stéréo**, d'au moins une minute.
- Un casque ou des enceintes. Facultatif, mais utile : un casque USB ou Bluetooth, qu'on peut débrancher.
- Le paquet de la préversion d'essai indiquée par l'auteur (page *Releases* du dépôt GitHub) :
  - Windows : `Cueba-Libre-<version>-Windows-x64.exe` ;
  - Mac à processeur Apple (M1, M2…) : `Cueba-Libre-<version>-macOS-arm64.dmg` ;
  - Mac Intel : `Cueba-Libre-<version>-macOS-x86_64.dmg`.

## Où est le journal

Cueba - Libre écrit tout ce qu'il fait dans un **fichier journal**, un nouveau à chaque lancement. Ce sont ces fichiers qu'il faudra renvoyer à la fin : ils contiennent les mesures.

- **Mac** : dans le Finder, menu Aller › Aller au dossier…, puis coller `~/Library/Preferences/State/cueba-libre/logs`.
- **Windows** : dans l'Explorateur, coller `%LOCALAPPDATA%\State\cueba-libre\logs` dans la barre d'adresse (emplacement vérifié sur un vrai Windows le 2026-12-12).

Les fichiers s'appellent `cueba-libre-<date>-<heure>-….log`. Ils ne contiennent que des informations sur l'application et le matériel audio : noms de périphériques et chemins des fichiers ouverts.

---

## E1 — Installation et premier lancement

**Windows**
1. Lancer `Cueba-Libre-…-Windows-x64.exe`. Windows affiche « Windows a protégé votre ordinateur » (SmartScreen) : le paquet n'est pas signé par un éditeur reconnu, c'est attendu. Cliquer « Informations complémentaires », puis « Exécuter quand même ».
2. Installer avec les choix proposés, puis lancer « Cueba - Libre » depuis le menu Démarrer.

**Mac**
1. Ouvrir le `.dmg`, glisser « Cueba - Libre » dans le dossier Applications.
2. Premier lancement : macOS refuse d'ouvrir une application d'un développeur non identifié, c'est attendu.
   - macOS 14 : dans Applications, clic droit (ou `ctrl`-clic) sur « Cueba - Libre » › Ouvrir, puis Ouvrir.
   - macOS 15 ou plus récent : double-cliquer une fois (refus), puis aller dans Réglages Système › Confidentialité et sécurité, tout en bas « Ouvrir quand même », et confirmer.
   - Si macOS dit que l'application « est endommagée » : dans le Terminal, `xattr -dr com.apple.quarantine "/Applications/Cueba - Libre.app"`, puis relancer. **Noter que ce cas s'est produit.**

**Attendu** : la fenêtre « Sans titre — Cueba - Libre » s'ouvre, en sombre, en français. Un témoin signale que la sortie « Principale » n'est pas reliée : c'est normal sur un nouvel ordinateur.

À noter : version exacte du système, ce que le système a affiché à l'installation, temps d'ouverture approximatif.

## E2 — Sorties audio

1. Fenêtre › Périphériques…
2. **Attendu** : la table du haut liste les **vraies** sorties audio de l'ordinateur, avec leur nombre de canaux. Comparer avec la liste du système : Windows › Paramètres › Son ; Mac › Réglages Système › Son › Sortie.
3. Dans la table du bas, ligne « Principale », colonne Périphérique : choisir le casque ou les enceintes. **Attendu** : État « Reliée », et le témoin de la fenêtre principale disparaît.
4. Fermer la fenêtre Périphériques.

À noter : la liste affichée (une capture d'écran suffit), ce qui manque ou est en trop par rapport au système.

## E3 — Jouer un son (et première mesure du minutage)

1. Glisser un fichier audio depuis l'Explorateur ou le Finder dans la liste. Autre façon : Cue › Nouvelle cue Audio, puis dans l'inspecteur (à droite) Fichier › Choisir…
2. **Attendu** : la cue prend le nom du fichier ; la colonne Durée passe de « sondage… » à la vraie durée.
3. Sélectionner la cue, appuyer sur **Espace** (GO). **Attendu** : le son sort du casque ou des enceintes choisis ; la ligne passe « En cours » ; les vumètres bougent.
4. Exécution › Mettre en pause la sélection, attendre 5 s, puis reprendre (même menu). **Attendu** : le son reprend au même endroit, sans clic.
5. Cliquer au milieu de la barre de progression du panneau du haut. **Attendu** : la lecture saute à cet endroit, sans clic ni trou.
6. Laisser jouer **au moins 2 minutes** (mettre « Lectures » à ∞ dans l'inspecteur si le fichier est court, avant le GO), puis Échap.
7. **Quitter l'application** (Fichier › Quitter ; sur Mac, menu Cueba - Libre › Quitter), en répondant « Ne pas enregistrer ».

À noter : le son était-il propre (craquements, coupures, ralentissements) ? Le temps affiché avançait-il régulièrement ?

Ce que mesure cet essai : à la fermeture, le journal reçoit une ligne « Réveils du moteur de cues : … retard maximal … ms » (ponctualité du moteur, problèmes connus K35 et K36) et des lignes « Mesures » pour la carte son (appels en retard, sous-alimentations).

## E4 — Minutage avec la fenêtre cachée

Les systèmes ralentissent parfois une application qu'on ne regarde pas (notamment l'« App Nap » de macOS). Cet essai le vérifie.

1. Relancer l'application. Créer la cue Audio comme en E3, avec Lectures ∞. GO.
2. **Windows** : réduire la fenêtre dans la barre des tâches. **Mac** : `cmd`-H (masquer).
3. Ne plus toucher à l'ordinateur pendant **3 minutes**, en écoutant.
4. Revenir à la fenêtre, Échap, puis **quitter l'application**.

À noter : le son a-t-il continué normalement, sans coupure ni accélération ?

## E5 — Débrancher la sortie (si vous avez un casque USB ou Bluetooth)

1. Relancer l'application. Relier « Principale » au casque USB ou Bluetooth (Fenêtre › Périphériques…), puis lancer un son avec Lectures ∞.
2. Débrancher le casque (ou couper le Bluetooth). **Attendu** : la cue passe en « Échec » avec un message « Sortie … perdue » ; **aucun son ne bascule** vers les haut-parleurs de l'ordinateur ; l'application ne plante pas.
3. Dans Fenêtre › Périphériques…, la ligne du casque passe « Absent ».
4. Rebrancher. **Attendu** : la ligne repasse « Présent » ; rien ne repart tout seul. Sélectionner la cue, GO : le son revient dans le casque.

À noter : le délai approximatif entre le débranchement et le message, et tout son entendu ailleurs.

## E6 — Gauche et droite

1. Avec un fichier **stéréo** sur la sortie « Principale » (casque, 2 canaux), sélectionner la cue. Dans l'inspecteur, section « Routage », le tableau montre « 0 » en gris sur la diagonale (Fichier 1 → Sortie 1, Fichier 2 → Sortie 2).
2. GO : écouter, le casque à une main près de chaque oreille. Puis vider la case « Fichier 2 / Sortie 2 » (sélectionner la case, effacer, Entrée).
3. **Attendu** : on n'entend plus que l'**oreille gauche**. Le bouton « Direct » remet le routage d'origine.

À noter : gauche et droite étaient-ils dans le bon sens ?

## E7 — Mode Spectacle

1. Une cue en cours de lecture, choisir Mode › Passer en Mode Spectacle. **Attendu** : bandeau orange « MODE SPECTACLE », la lecture **continue**, et « Veille bloquée » dans la barre d'état en bas.
2. Vérifier que le système a bien reçu le blocage :
   - **Mac** : dans le Terminal, `pmset -g assertions | grep -i cueba`, qui doit afficher une ligne ;
   - **Windows** : ouvrir un terminal **en administrateur** (clic droit sur Démarrer › Terminal (administrateur)), puis `powercfg /requests`, qui doit citer `cueba-libre.exe` sous SYSTEM ou DISPLAY.
3. Essayer de modifier : double-clic sur un nom, Suppr, Cue › Nouvelle cue… **Attendu** : rien ne change ; les menus d'édition sont grisés. Espace (GO), Échap (PANIC) et F12 (Tout arrêter ; sur un Mac portable, `fn` + F12) restent actifs.
4. Mode › Revenir en Mode Édition. **Attendu** : « Veille bloquée » disparaît ; la commande de l'étape 2 n'affiche plus Cueba.

## E8 — Fichiers .cueba et une seule copie de l'application

1. Créer deux ou trois cues, Fichier › Enregistrer sous `essai-A`, dans Documents. Puis Fichier › Enregistrer sous `essai-B`. Quitter l'application.
2. **Double-clic sur `essai-A.cueba`** dans l'Explorateur ou le Finder. **Attendu** : le fichier porte l'icône de Cueba - Libre ; l'application s'ouvre avec ce projet (titre « essai-A — Cueba - Libre »).
3. L'application restant ouverte, **double-clic sur `essai-B.cueba`**. **Attendu** : **pas** de seconde fenêtre ; la fenêtre existante passe au premier plan et ouvre `essai-B`. Si le projet ouvert avait des modifications non enregistrées, elle le demande d'abord.
4. Lancer une cue, passer en Mode Spectacle, puis double-cliquer sur `essai-A.cueba`. **Attendu** : rien ne s'ouvre ; un message dans la barre d'état dit que l'ouverture est refusée en Mode Spectacle ; **la lecture continue** ; aucune boîte de dialogue.
5. Revenir en Mode Édition. Relancer l'application depuis le menu Démarrer ou le Launchpad pendant qu'elle est ouverte. **Attendu** : la fenêtre existante revient au premier plan, sans seconde copie. Sous Windows, si elle clignote seulement dans la barre des tâches au lieu de passer devant, le noter.

## E9 — Veille (facultatif, ordinateur portable de préférence, environ 25 minutes, sans son)

1. Noter le délai de mise en veille automatique du système et le régler temporairement sur la plus petite valeur proposée.
2. Application fermée, ne plus toucher l'ordinateur : il doit se mettre en veille après ce délai (témoin).
3. Le réveiller, lancer l'application, passer en Mode Spectacle, puis ne plus toucher l'ordinateur pendant le délai plus 5 minutes. **Attendu** : il **ne se met pas** en veille, et l'écran reste allumé (Cueba - Libre bloque les deux).
4. Revenir en Mode Édition, remettre le réglage d'origine.

## E10 — Désinstallation (Windows)

1. Paramètres › Applications › « Cueba - Libre » › Désinstaller.
2. **Attendu** : l'application disparaît du menu Démarrer ; les fichiers `.cueba` ne portent plus son icône. Les projets eux-mêmes ne sont pas supprimés.

Sur Mac : glisser l'application à la Corbeille suffit.

## E11 — Départ simultané sur une carte (préversion 3, versions A et B)

1. Créer deux cues Audio du même fichier (un son net, une claque ou un clic de préférence), sur la même sortie : l'une réglée à gauche (balance −1), l'autre à droite (balance +1).
2. Les lancer ensemble, au choix : dans un groupe parallèle ; ou la première réglée sur « Lancer la suivante pendant celle-ci ».
3. Enregistrer la sortie (Audio Hijack, ou un enregistreur relié à la sortie), une dizaine de départs. Refaire une fois « Tout en pause » puis « Tout reprendre ».
4. **Attendu** : dans Audacity, aucun écart entre gauche et droite, à aucun départ, ni après la reprise.

## E12 — Départ simultané et dérive entre plusieurs cartes (préversion 3, version B seulement)

Il faut deux cartes son, ou plus, et un moyen d'enregistrer leurs sorties **ensemble** : un enregistreur ou une troisième carte qui reçoit les deux, une console. Le Bluetooth ne convient pas : son retard est grand et varie.

1. Fenêtre Périphériques : relier deux sorties logiques à deux cartes différentes. Laisser l'application ouverte **au moins 10 secondes** avant le premier GO : le temps que l'horloge de chaque carte soit établie.
2. Deux cues du même fichier (un clic régulier, par exemple un métronome), l'une par carte, lancées ensemble (groupe parallèle, ou « Lancer la suivante pendant celle-ci »).
3. Enregistrer les deux cartes ensemble :
   - au départ ;
   - puis après 5 minutes, puis après 20 minutes de lecture.
4. Mesurer l'écart dans Audacity à chacun de ces moments.
5. S'il reste un écart **constant** dès le départ : c'est le retard réel d'une des cartes que le système annonce mal. Le corriger dans Périphériques › colonne « Correction du retard », sur la carte en retard, avec la valeur mesurée (par exemple « 1,25 ms » si la carte B sort 1,25 ms après la A). Puis refaire la mesure : l'écart doit disparaître.
6. **Attendu** :
   - après correction éventuelle, aucun écart mesurable au départ ;
   - aucun écart qui grandit avec le temps, même au bout de 20 minutes.
7. À noter : le modèle des cartes, et si elles sont reliées par une horloge commune (word clock, ADAT, AES, Dante, AVB) ou non.

Le journal contient, à chaque départ commun, les retards utilisés par carte (« Départ commun entre cartes… »), et chaque minute, la vitesse mesurée de chaque carte et l'écart restant de chaque cue (« Synchronisation entre cartes… », « Dérive de… »).

---

## À renvoyer

1. **Les fichiers journaux** de la séance (dossier indiqué plus haut), en zip.
2. Ce tableau, rempli, avec des captures d'écran de tout message d'erreur :

```
Système et version          :
Ordinateur (modèle, Apple/Intel) :
Sorties audio utilisées     :
Paquet essayé (nom exact)   :

E1 Installation        : réussi / écart :
E2 Sorties audio       : réussi / écart :
E3 Jouer un son        : réussi / écart :
E4 Fenêtre cachée      : réussi / écart :
E5 Débranchement       : réussi / écart / pas fait :
E6 Gauche et droite    : réussi / écart :
E7 Mode Spectacle      : réussi / écart :
E8 Fichiers .cueba     : réussi / écart :
E11 Départ simultané   : réussi / écart (en ms) :
E12 Plusieurs cartes   : réussi / écart au départ / après 5 min / après 20 min / pas fait :
E9 Veille              : réussi / écart / pas fait :
E10 Désinstallation    : réussi / écart / pas fait (Mac) :
Autres remarques       :
```
