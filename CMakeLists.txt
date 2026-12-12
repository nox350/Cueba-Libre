cmake_minimum_required(VERSION 3.22)

# macOS : version minimale du système visée. Qt 6.12 exige 14.4 sur processeur Apple (13 sur
# Intel) ; FFmpeg est compilée pour 13.0 (tools/build-ffmpeg.sh), compatible avec les deux.
# Sans effet ailleurs. Avant project(), CMAKE_HOST_SYSTEM_PROCESSOR est encore vide (constaté le
# 2026-12-12 : 13.0 était visé aussi sur processeur Apple) : le processeur est lu par uname.
if(EXISTS /usr/bin/uname)
    execute_process(COMMAND /usr/bin/uname -m OUTPUT_VARIABLE cueba_host_arch OUTPUT_STRIP_TRAILING_WHITESPACE)
endif()
if(cueba_host_arch STREQUAL "arm64")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "14.4" CACHE STRING "Version minimale de macOS")
else()
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Version minimale de macOS")
endif()

project(CuebaLibre
    VERSION 0.3.0
    DESCRIPTION "Cueba - Libre : régie audiovisuelle et contrôle de spectacle"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Type de build" FORCE)
endif()

# Qt 6.12 LTS, liée dynamiquement (obligation LGPL). Indiquer son emplacement par
# -DCMAKE_PREFIX_PATH=<chemin>/Qt/6.12.x/gcc_64
# Network : copie unique de l'application (QLocalServer). DBus (logind, RealtimeKit) ne sert que
# sous Linux.
set(CUEBA_QT_COMPONENTS Core Gui Widgets Network Test)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND CUEBA_QT_COMPONENTS DBus)
endif()
find_package(Qt6 6.12 REQUIRED COMPONENTS ${CUEBA_QT_COMPONENTS})
qt_standard_project_setup()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic)
elseif(MSVC)
    # Sources en UTF-8 (chaînes françaises), conformité stricte, avertissements de niveau 4 pour
    # notre C++ (le seul fichier C est miniaudio, code tiers compilé sans avertissements).
    add_compile_options(/utf-8 /permissive- $<$<COMPILE_LANGUAGE:CXX>:/W4> $<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus>)
endif()
if(WIN32)
    # <windows.h> sans les macros min/max ni le superflu.
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
endif()

# FFmpeg compilée par nos soins en LGPL 2.1+ (tools/build-ffmpeg.sh), jamais celle du système.
set(CUEBA_FFMPEG_ROOT "" CACHE PATH "Préfixe de la FFmpeg LGPL (résultat de tools/build-ffmpeg.sh)")
if(NOT CUEBA_FFMPEG_ROOT OR NOT EXISTS "${CUEBA_FFMPEG_ROOT}/lib/pkgconfig/libavcodec.pc")
    message(FATAL_ERROR "FFmpeg LGPL introuvable. Compilez-la avec tools/build-ffmpeg.sh, puis passez "
                        "-DCUEBA_FFMPEG_ROOT=<préfixe affiché par le script> (voir docs/BUILD_INSTRUCTIONS.md).")
endif()
find_package(PkgConfig REQUIRED)
# Seul ce préfixe est consulté : une FFmpeg du système (GPL) ne peut pas être prise par erreur.
set(ENV{PKG_CONFIG_LIBDIR} "${CUEBA_FFMPEG_ROOT}/lib/pkgconfig")
set(ENV{PKG_CONFIG_PATH} "")
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil libswresample)
unset(ENV{PKG_CONFIG_LIBDIR})

# Version distribuée : l'application refuse de démarrer si FFmpeg n'est pas LGPL.
option(CUEBA_DISTRIBUTION "Construire une version destinée à être distribuée" OFF)

enable_testing()

add_subdirectory(src)
add_subdirectory(tests)
# Outils de mesure de la phase 3 (Linux, jamais distribués) : inutiles pour une version.
option(CUEBA_BUILD_TOOLS "Compiler les outils de mesure (tools/)" ON)
if(CUEBA_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

include(cmake/CuebaPackaging.cmake)
