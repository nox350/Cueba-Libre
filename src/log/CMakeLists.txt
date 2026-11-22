add_library(cueba_log STATIC
    Log.h Log.cpp)
target_link_libraries(cueba_log PUBLIC cueba_core)
