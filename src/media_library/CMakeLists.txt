# Bibliothèque multimédia : sondage des fichiers en arrière-plan (IMediaProbe).
add_library(cueba_media_library STATIC
    MediaProbeService.h MediaProbeService.cpp)
target_link_libraries(cueba_media_library PUBLIC cueba_media_api PRIVATE cueba_audio)
