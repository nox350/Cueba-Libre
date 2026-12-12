# Services du système d'exploitation (blocage de la mise en veille : un fichier par système ;
# copie unique de l'application).
add_library(cueba_platform STATIC SleepInhibitor.h TimerResolution.h TimerResolution.cpp
    SingleInstance.h SingleInstance.cpp)
target_link_libraries(cueba_platform PUBLIC cueba_core Qt6::Core PRIVATE cueba_log Qt6::Network)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(cueba_platform PRIVATE SleepInhibitorLogind.cpp)
    target_link_libraries(cueba_platform PRIVATE Qt6::DBus)
elseif(WIN32)
    target_sources(cueba_platform PRIVATE SleepInhibitorWindows.cpp)
    target_link_libraries(cueba_platform PRIVATE winmm)
elseif(APPLE)
    target_sources(cueba_platform PRIVATE SleepInhibitorMac.cpp)
    target_link_libraries(cueba_platform PRIVATE "-framework IOKit" "-framework CoreFoundation")
else()
    message(FATAL_ERROR "Système non pris en charge : ${CMAKE_SYSTEM_NAME}")
endif()
