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

## `chirp_<44k1|48k>_<cbr96|vbrq6>_4s.mp3` (4 fichiers, 21 à 49 ko)
- Contenu : balayage de fréquence, stéréo, 4 s (gauche 0,3·sin 2π(200 t + 600 t²), droite 0,3·sin 2π(300 t + 500 t²)) : chaque instant est unique, ce qui permet de mesurer un décalage à la trame près.
- Pourquoi : mesurer la précision d'un positionnement dans un MP3 à débit constant (96 kbit/s) et variable (`-q:a 6`), à 44,1 et 48 kHz (étape 6b, `tst_audiodecode::seekPrecisionPerFormat`, `mp3RegionAndLoopStartExactly`). Même raison et même provenance que le fichier ci-dessus (aucun encodeur MP3 dans notre FFmpeg LGPL) ; fabriqués le 2026-11-27 par la FFmpeg du système (6.1.1-3ubuntu5, GPL, libmp3lame), jamais liée au projet, dans le cadre du plan de la 6b accepté par l'utilisateur :
  `ffmpeg -f lavfi -i "aevalsrc=0.3*sin(2*PI*(200*t+600*t*t))|0.3*sin(2*PI*(300*t+500*t*t)):s=<44100|48000>:d=4" -c:a libmp3lame <-b:a 96k | -q:a 6> chirp_….mp3`
- SHA-256 :
  - `chirp_44k1_cbr96_4s.mp3` : `1eafdb03c87aed9f64210ab3d6b261205d39fdf1081f54b14a611024f80db5b6`
  - `chirp_44k1_vbrq6_4s.mp3` : `cb01291fe775dbf37a06eae38fd669cb13dda0329255bac40cd831dcaa8f143b`
  - `chirp_48k_cbr96_4s.mp3` : `478d7296b51e50b068e89984ed4bba2c2ad165c75526bb0e8ac02398b4153f98`
  - `chirp_48k_vbrq6_4s.mp3` : `67be84942385cb8b36de25d22a5192c3d3eea27aa061dfcb217031c0fd612b74`
