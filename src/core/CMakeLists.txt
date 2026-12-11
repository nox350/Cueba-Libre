add_library(cueba_core STATIC
    AtomicFile.h AtomicFile.cpp
    Clock.h Clock.cpp
    ClockText.h ClockText.cpp
    FileSync.h FileSync.cpp
    Id.h
    JsonUtil.h
    NaturalCompare.h NaturalCompare.cpp
    Result.h
    ThreadPriority.h ThreadPriority.cpp)
target_include_directories(cueba_core PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(cueba_core PUBLIC Qt6::Core)
