# Cueba - Libre — Licences tierces

Ce fichier recense les composants tiers **effectivement intégrés ou liés** au logiciel distribué. Au stade de la phase 0, aucun binaire n'est distribué.

## Qt 6.12 (bibliothèques liées dynamiquement)
- Licence retenue : **LGPL-3.0-only**. Modules liés : Core, Gui, Widgets, DBus (et Test pour les tests seulement). Déclaration du SBOM `qtbase-6.12.0.spdx` : `LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only`.
- ICU 73 (libicuuc, libicui18n, libicudata), fournie avec l'installation Qt : licence Unicode, texte à joindre lors de la distribution.
- Obligations à respecter lors de toute distribution :
  1. Liens dynamiques avec Qt.
  2. Fournir le code source complet de la version de Qt utilisée, ou une offre écrite.
  3. Permettre à l'utilisateur de remplacer les bibliothèques Qt, de refaire l'édition de liens et d'exécuter le résultat (« installation information », LGPLv3).
  4. Inclure le texte de la LGPLv3 et la mention de copyright de Qt.
- Source : https://www.qt.io/licensing/open-source-lgpl-obligations

## Non encore intégrés
FFmpeg, miniaudio/RtAudio, RtMidi : voir `DEPENDENCIES.md`. Ils seront ajoutés ici au moment de leur intégration, avec le texte de licence complet.
