# RtAudio (intégrée au dépôt)

- Version : **6.0.1** (publiée le 2023-08-01, dernière version publiée au 2026-11-22), fichiers
  `RtAudio.h`, `RtAudio.cpp` et `LICENSE` copiés du tag `6.0.1` de https://github.com/thestk/rtaudio.
- SHA-256 : `RtAudio.h` 3acbd6d0…162953d, `RtAudio.cpp` d880f065…1ff1e1e, `LICENSE` 73eb3261…be7b.
- Licence : type MIT, avec une demande **non contraignante** de renvoyer les modifications à l'auteur.
- Non modifiée. Compilée avec `__LINUX_ALSA__`, `__LINUX_PULSE__` et `__UNIX_JACK__`.
- Usage : prototype de mesure `tools/audio-probe` (`audio-probe-rtaudio`) seulement, décision du
  2026-11-22. Le paquet du système (5.2.0) n'est pas utilisé.
