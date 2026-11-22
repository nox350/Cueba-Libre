# miniaudio (intégrée au dépôt)

- Version : **0.11.26** (publiée le 2026-10-31), fichier `miniaudio.h` copié du tag `0.11.26` de
  https://github.com/mackron/miniaudio le 2026-11-22.
- SHA-256 de `miniaudio.h` : `6b376c7fbb1352ba1e0e432ab66069b335ea9405e45cb6c30b97ef0f3c9c3e0e`.
- Licence : au choix domaine public (Unlicense) ou MIT No Attribution (`LICENSE`, copié du même tag).
- Non modifiée. Compilée avec `MA_NO_NULL` et `MA_ENABLE_ONLY_SPECIFIC_BACKENDS` (ALSA, PulseAudio,
  JACK seulement) : le backend « null », qui serait un faux périphérique, n'existe jamais.
- Usage actuel : prototype de mesure `tools/audio-probe` (phase 3, étape 1).
