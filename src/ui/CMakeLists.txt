add_library(cueba_ui STATIC
    MainWindow.h
    MainWindow.cpp)
target_include_directories(cueba_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(cueba_ui PUBLIC Qt6::Widgets)
