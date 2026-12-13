# Cœur temps réel de l'audio : aucune dépendance à Qt, à cueba_core ni à quoi que ce soit qui
# puisse verrouiller ou allouer en cachette. Si un en-tête Qt y était inclus, la compilation
# échouerait (aucun chemin d'inclusion Qt pour cette cible).
add_library(cueba_audio_rt STATIC
    rt/SpscQueue.h
    rt/ClockFilter.h rt/Mixer.h rt/Mixer.cpp)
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

# miniaudio (Windows : WASAPI ; macOS : CoreAudio), deux variantes de la même source :
#  - cueba_audio_miniaudio : pour l'application, vrais backends du système seulement ;
#  - cueba_audio_miniaudio_test : backend « null » en plus, pour tester le code du backend sur
#    une machine sans carte son (GitHub Actions). Jamais liée à l'application.
find_package(Threads REQUIRED)
function(cueba_add_miniaudio_backend target)
    add_library(${target} STATIC MiniaudioBackend.h MiniaudioBackend.cpp miniaudio/MaConfig.h miniaudio/MaImpl.c)
    target_include_directories(${target} SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/miniaudio)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${target} PUBLIC cueba_audio PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
    if(UNIX AND NOT APPLE)
        target_link_libraries(${target} PRIVATE m)
    endif()
    if(APPLE)
        # Retard annoncé par CoreAudio (synchronisation entre cartes) : appels directs.
        target_link_libraries(${target} PRIVATE "-framework CoreAudio")
    endif()
    # Code tiers non modifié : ses avertissements ne sont pas les nôtres.
    if(MSVC)
        set_source_files_properties(miniaudio/MaImpl.c TARGET_DIRECTORY ${target} PROPERTIES COMPILE_OPTIONS "/w")
    else()
        set_source_files_properties(miniaudio/MaImpl.c TARGET_DIRECTORY ${target} PROPERTIES COMPILE_OPTIONS "-w")
    endif()
endfunction()
if(WIN32 OR APPLE)
    cueba_add_miniaudio_backend(cueba_audio_miniaudio)
endif()
cueba_add_miniaudio_backend(cueba_audio_miniaudio_test)
target_compile_definitions(cueba_audio_miniaudio_test PRIVATE CUEBA_MINIAUDIO_FOR_TESTS)
