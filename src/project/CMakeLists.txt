add_library(cueba_project STATIC
    ProjectFormat.h ProjectFormat.cpp
    ProjectBundle.h ProjectBundle.cpp)
target_link_libraries(cueba_project PUBLIC cueba_model)
