add_library(cueba_testsupport INTERFACE)
target_include_directories(cueba_testsupport INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(cueba_testsupport INTERFACE cueba_core cueba_model Qt6::Test)
