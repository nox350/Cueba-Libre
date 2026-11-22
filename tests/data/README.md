# Données de test

## `sine1k_44k1_stereo_0s5.mp3` (9 239 octets)
- Contenu : sinusoïde de 1 000 Hz, 44 100 Hz, stéréo, 0,5 s (22 050 trames), 128 kbit/s, crête −21,5 dBFS (amplitude 0,084, mesurée par `ffmpeg -af astats`).
- Pourquoi un fichier dans le dépôt : la FFmpeg LGPL du projet n'a pas d'encodeur MP3 (il faudrait
  libmp3lame) ; tous les autres fichiers de test sont fabriqués pendant les tests.
- Provenance : fabriqué une seule fois le 2026-11-22, avec l'accord de l'utilisateur, par la FFmpeg
  du système (6.1.1-3ubuntu5, GPL, libmp3lame), qui n'est jamais liée au projet :
  `ffmpeg -f lavfi -i "sine=frequency=1000:sample_rate=44100:duration=0.5" -ac 2 -c:a libmp3lame -b:a 128k sine1k_44k1_stereo_0s5.mp3`
- Une sinusoïde générée n'est pas une œuvre protégée ; l'outil qui l'a encodée n'impose pas sa
  licence aux données produites.
- SHA-256 : `4dd14e9a42ee785cb2bfcd501e0c72cbc82575222b5af91cf0638fd3d30641ec`.
