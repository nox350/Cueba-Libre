# Interfaces abstraites des moteurs média : en-têtes seulement, aucune implémentation.
add_library(cueba_media_api INTERFACE)
target_sources(cueba_media_api INTERFACE
    FILE_SET HEADERS BASE_DIRS ${PROJECT_SOURCE_DIR}/src FILES
    MediaTypes.h IPlaybackInstance.h IAudioEngine.h IVideoEngine.h IDisplayManager.h IMediaProbe.h)
target_link_libraries(cueba_media_api INTERFACE cueba_core)
