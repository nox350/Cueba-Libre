add_library(cueba_model STATIC
    CueNumber.h CueNumber.cpp)
target_link_libraries(cueba_model PUBLIC cueba_core)
