cueba_add_test(tst_medialibrary tst_medialibrary.cpp LIBS cueba_media_library cueba_audio)
target_include_directories(tst_medialibrary PRIVATE ${PROJECT_SOURCE_DIR}/tests/audio)
target_compile_definitions(tst_medialibrary PRIVATE CUEBA_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data")
