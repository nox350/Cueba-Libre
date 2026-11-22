qt_add_executable(cueba-libre main.cpp)
target_link_libraries(cueba-libre PRIVATE cueba_ui cueba_log Qt6::Widgets)
