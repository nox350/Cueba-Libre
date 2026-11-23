qt_add_executable(atomic_save_helper atomic_save_helper.cpp)
target_link_libraries(atomic_save_helper PRIVATE cueba_project)

cueba_add_test(tst_project tst_project.cpp LIBS cueba_project)
add_dependencies(tst_project atomic_save_helper)
target_compile_definitions(tst_project PRIVATE ATOMIC_SAVE_HELPER="$<TARGET_FILE:atomic_save_helper>")
target_compile_definitions(tst_project PRIVATE CUEBA_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data")
cueba_add_test(tst_projectbundle tst_projectbundle.cpp LIBS cueba_project)
