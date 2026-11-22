# Outil de mesure de la phase 3, étape 1 (critères P1 à P6). Il ne fait pas partie de
# l'application et n'est pas distribué.
enable_language(C)
find_package(Threads REQUIRED)
add_executable(audio-probe main.cpp miniaudio_impl.c)
target_include_directories(audio-probe SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/miniaudio)
# Code tiers non modifié : ses avertissements ne sont pas les nôtres.
set_source_files_properties(miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "-w")
target_link_libraries(audio-probe PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)

# Variante RtAudio 6.0.1 (intégrée au dépôt, third_party/rtaudio), mêmes mesures silencieuses.
find_package(PkgConfig REQUIRED)
pkg_check_modules(RTAUDIO_DEPS REQUIRED IMPORTED_TARGET alsa libpulse-simple libpulse jack)
add_executable(audio-probe-rtaudio rtaudio_probe.cpp ${PROJECT_SOURCE_DIR}/third_party/rtaudio/RtAudio.cpp)
target_include_directories(audio-probe-rtaudio SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/rtaudio)
target_compile_definitions(audio-probe-rtaudio PRIVATE __LINUX_ALSA__ __LINUX_PULSE__ __UNIX_JACK__)
set_source_files_properties(${PROJECT_SOURCE_DIR}/third_party/rtaudio/RtAudio.cpp PROPERTIES COMPILE_OPTIONS "-w")
target_link_libraries(audio-probe-rtaudio PRIVATE PkgConfig::RTAUDIO_DEPS Threads::Threads)

# Variante PipeWire native (libpipewire 0.3 du système, MIT), mêmes mesures silencieuses.
pkg_check_modules(PIPEWIRE REQUIRED libpipewire-0.3)
add_executable(audio-probe-pipewire pw_probe.cpp)
# En-têtes C de PipeWire / SPA : leurs avertissements en C++ ne sont pas les nôtres.
target_include_directories(audio-probe-pipewire SYSTEM PRIVATE ${PIPEWIRE_INCLUDE_DIRS})
target_compile_options(audio-probe-pipewire PRIVATE ${PIPEWIRE_CFLAGS_OTHER})
target_link_libraries(audio-probe-pipewire PRIVATE ${PIPEWIRE_LIBRARIES} Threads::Threads)
