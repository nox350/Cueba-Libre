# Changelog — Cueba - Libre

## [Non publié] — Phase 0 (2026-11-21)
### Ajouté
- Documents d'architecture : `docs/ARCHITECTURE.md`, `ROADMAP.md`, `FEATURES.md`, `DEPENDENCIES.md`, `THIRD_PARTY_LICENSES.md`, `BUILD_INSTRUCTIONS.md`, `TESTING.md`, `KNOWN_ISSUES.md`.
- Socle CMake (C++20, Qt 6.12) : fenêtre principale vide « Cueba - Libre » et un test Qt Test (`tst_mainwindow`).
### Vérifié
- Compilation sans avertissement avec Qt 6.12.0 / GCC 13.3 / Ninja ; `ctest` : 1/1 réussi.
### Décisions
- FFmpeg compilée en LGPL par nos soins ; miniaudio provisoire ; vidéo maison derrière `IVideoEngine`, avec prototype chiffré et libmpv en repli ; Qt Core autorisé hors interface ; `.cueba` / `.cuebapkg` ; numéros de cues alphanumériques avec tri naturel.
