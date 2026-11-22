add_library(cueba_ui STATIC
    CueTreeModel.h CueTreeModel.cpp
    MainWindow.h MainWindow.cpp
    TimeText.h TimeText.cpp)
target_include_directories(cueba_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(cueba_ui PUBLIC cueba_commands cueba_engine cueba_settings Qt6::Widgets PRIVATE cueba_project cueba_log)
