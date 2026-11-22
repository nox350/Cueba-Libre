add_library(cueba_settings STATIC
    Preferences.h Preferences.cpp)
target_link_libraries(cueba_settings PUBLIC cueba_core)
