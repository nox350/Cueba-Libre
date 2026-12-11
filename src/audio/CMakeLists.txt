# Cœur temps réel de l'audio : aucune dépendance à Qt, à cueba_core ni à quoi que ce soit qui
# puisse verrouiller ou allouer en cachette. Si un en-tête Qt y était inclus, la compilation
# échouerait (aucun chemin d'inclusion Qt pour cette cible).
add_library(cueba_audio_rt STATIC
    rt/SpscQueue.h
    rt/Mixer.h rt/Mixer.cpp)
target_include_directories(cueba_audio_rt PUBLIC ${PROJECT_SOURCE_DIR}/src)
set_target_properties(cueba_audio_rt PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

# Décodage (FFmpeg LGPL), moteur et backend : threads ordinaires, Qt Core autorisé.
add_library(cueba_audio STATIC
    SourceReader.h SourceReader.cpp
    IAudioBackend.h
    AudioEngine.h AudioEngine.cpp)
target_link_libraries(cueba_audio PUBLIC cueba_core cueba_media_api cueba_audio_rt cueba_ffmpeg
                                  PRIVATE cueba_log)
# Backend par système : PipeWire natif sous Linux. Windows et macOS : miniaudio (étape de
# portabilité, point 2, à venir).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(PIPEWIRE REQUIRED libpipewire-0.3)
    target_sources(cueba_audio PRIVATE PipeWireBackend.h PipeWireBackend.cpp)
    # En-têtes C de PipeWire / SPA : leurs avertissements en C++ ne sont pas les nôtres.
    target_include_directories(cueba_audio SYSTEM PRIVATE ${PIPEWIRE_INCLUDE_DIRS})
    target_compile_options(cueba_audio PRIVATE ${PIPEWIRE_CFLAGS_OTHER})
    target_link_libraries(cueba_audio PRIVATE ${PIPEWIRE_LIBRARIES} Qt6::DBus)
endif()
