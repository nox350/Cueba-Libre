qt_add_executable(cueba-libre main.cpp)
target_link_libraries(cueba-libre PRIVATE cueba_ui cueba_audio cueba_media_library cueba_log cueba_ffmpeg Qt6::Widgets)
if(WIN32 OR APPLE)
    target_link_libraries(cueba-libre PRIVATE cueba_audio_miniaudio) # WASAPI, CoreAudio
endif()
if(CUEBA_DISTRIBUTION)
    target_compile_definitions(cueba-libre PRIVATE CUEBA_DISTRIBUTION=1)
endif()
