# Intégration réelle avec logind (Linux). Windows et macOS : procédures d'essai réelles.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    cueba_add_test(tst_platform tst_platform.cpp LIBS cueba_platform)
endif()
# Copie unique de l'application : tous les systèmes.
cueba_add_test(tst_singleinstance tst_singleinstance.cpp LIBS cueba_platform Qt6::Network)
