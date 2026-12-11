cueba_add_test(tst_mixer tst_mixer.cpp LIBS cueba_audio_rt Qt6::Test)
cueba_add_test(tst_audiodecode tst_audiodecode.cpp LIBS cueba_audio)
target_compile_definitions(tst_audiodecode PRIVATE CUEBA_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data")
cueba_add_test(tst_audioengine tst_audioengine.cpp LIBS cueba_audio)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    cueba_add_test(tst_pipewire tst_pipewire.cpp LIBS cueba_audio cueba_engine)
    cueba_add_test(tst_channelpositions tst_channelpositions.cpp LIBS cueba_audio)
    # En-têtes SPA (valeurs des positions de canaux), sans lier PipeWire au test.
    target_include_directories(tst_channelpositions SYSTEM PRIVATE ${PIPEWIRE_INCLUDE_DIRS})
endif()
# Backend miniaudio (Windows, macOS) : variante de test avec le périphérique « null », sur tous
# les systèmes (jamais liée à l'application).
cueba_add_test(tst_miniaudio tst_miniaudio.cpp LIBS cueba_audio_miniaudio_test)
