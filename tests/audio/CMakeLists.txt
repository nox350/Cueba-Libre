cueba_add_test(tst_mixer tst_mixer.cpp LIBS cueba_audio_rt Qt6::Test)
cueba_add_test(tst_audiodecode tst_audiodecode.cpp LIBS cueba_audio)
target_compile_definitions(tst_audiodecode PRIVATE CUEBA_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data")
