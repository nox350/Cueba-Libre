# Gestionnaire de matériel (phase 3, étape 6c) : patch audio de la machine, par projet.
add_library(cueba_hardware STATIC
    AudioPatch.h AudioPatch.cpp)
target_link_libraries(cueba_hardware PUBLIC cueba_model cueba_settings cueba_media_api)
