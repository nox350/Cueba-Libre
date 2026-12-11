# Outils de mesure de la phase 3 (Linux seulement, jamais distribués).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_subdirectory(audio-probe)
endif()
