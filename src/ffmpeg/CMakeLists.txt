# Accès commun à FFmpeg (LGPL 2.1+, compilée par tools/build-ffmpeg.sh) : informations et
# contrôle de licence. Utilisé par l'application au démarrage, puis par l'audio et la vidéo.
add_library(cueba_ffmpeg STATIC
    FfmpegInfo.h FfmpegInfo.cpp)
target_link_libraries(cueba_ffmpeg PUBLIC cueba_core PkgConfig::FFMPEG)
