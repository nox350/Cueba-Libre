qt_add_executable(cueba-libre main.cpp)
target_link_libraries(cueba-libre PRIVATE cueba_ui Qt6::Widgets)
