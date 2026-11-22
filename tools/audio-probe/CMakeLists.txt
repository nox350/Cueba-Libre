# Outil de mesure de la phase 3, étape 1 (critères P1 à P6). Il ne fait pas partie de
# l'application et n'est pas distribué.
enable_language(C)
find_package(Threads REQUIRED)
add_executable(audio-probe main.cpp miniaudio_impl.c)
target_include_directories(audio-probe SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/miniaudio)
# Code tiers non modifié : ses avertissements ne sont pas les nôtres.
set_source_files_properties(miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "-w")
target_link_libraries(audio-probe PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)
