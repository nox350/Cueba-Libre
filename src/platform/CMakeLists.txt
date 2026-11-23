# Services du système d'exploitation (blocage de la mise en veille).
add_library(cueba_platform STATIC
    SleepInhibitor.h SleepInhibitor.cpp)
target_link_libraries(cueba_platform PUBLIC cueba_core PRIVATE Qt6::DBus)
