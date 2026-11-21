cmake_minimum_required(VERSION 3.22)

project(CuebaLibre
    VERSION 0.1.0
    DESCRIPTION "Cueba - Libre : régie audiovisuelle et contrôle de spectacle"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Type de build" FORCE)
endif()

# Qt 6.12 LTS, liée dynamiquement (obligation LGPL). Indiquer son emplacement par
# -DCMAKE_PREFIX_PATH=<chemin>/Qt/6.12.x/gcc_64
find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Widgets Test)
qt_standard_project_setup()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

enable_testing()

add_subdirectory(src)
add_subdirectory(tests)
