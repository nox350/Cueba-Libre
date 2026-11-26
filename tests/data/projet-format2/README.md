# Projet au format 2 (jeu de test)

`Le Songe.cueba` a été produit le 2026-11-26 par Cueba - Libre **avant l'étape 6c** de la phase 3
(format de projet 2, commit `061333d`), avec `saveProjectFile`, dans un arbre de travail git
temporaire. Le projet est celui de `tst_project` à cette date (`richProject`), plus une cue Audio
« 20 Ouverture » sur la sortie par défaut. Il a été enregistré dans `/tmp/cueba-fixture/projet-format2/`.
Le fichier n'a pas été retouché.

Il contient deux cues Audio qui nomment leur sortie, comme au format 2 : « Principale » (cue 20)
et « Retours » (cue 12), avec des médias relatifs au dossier du projet (`medias/…`). Les médias
n'existent pas : le test ne lit que le projet.

SHA-256 : `a0f4c35a03a00cdf20df935f5d699ec1a7ccdbec5cd98cad5ea30e032993bb98`.

Utilisé par `tst_project::format2ProjectMigratesAudioOutputs` : ouverture, création des sorties
logiques « Principale » et « Retours », copie `.v2.bak` jamais écrasée, enregistrement au format 3,
réouverture sans perte.
