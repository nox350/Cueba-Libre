# Projet au format 1 (jeu de test)

`Le Songe.cueba` a été produit le 2026-11-23 par Cueba - Libre **avant l'étape 7** de la phase 3
(format de projet 1), avec `saveProjectFile` et le projet d'essai de `tst_project` (`richProject`),
enregistré dans `/tmp/cueba-fixture/projet-format1/`. Le fichier n'a pas été retouché.

Il contient une cue Audio dont le fichier est dans ses paramètres (`params.file`, chemin absolu),
comme au format 1, et une cue Mémo avec une référence de média relative (`medias/Forêt d'été 01.wav`).
Les médias n'existent pas : le test ne lit que le projet.

Utilisé par `tst_project::format1ProjectOpensSavesAndReopensWithoutLoss` : ouverture, reprise du
fichier dans la référence de média, enregistrement au format 2, réouverture sans perte.
