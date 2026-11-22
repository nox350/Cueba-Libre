# Cœur temps réel de l'audio : aucune dépendance à Qt, à cueba_core ni à quoi que ce soit qui
# puisse verrouiller ou allouer en cachette. Si un en-tête Qt y était inclus, la compilation
# échouerait (aucun chemin d'inclusion Qt pour cette cible).
add_library(cueba_audio_rt STATIC
    rt/SpscQueue.h
    rt/Mixer.h rt/Mixer.cpp)
target_include_directories(cueba_audio_rt PUBLIC ${PROJECT_SOURCE_DIR}/src)
set_target_properties(cueba_audio_rt PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
