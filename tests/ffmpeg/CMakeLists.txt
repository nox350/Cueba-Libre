cueba_add_test(tst_ffmpeg_license tst_ffmpeg_license.cpp LIBS cueba_ffmpeg)
target_compile_definitions(tst_ffmpeg_license PRIVATE CUEBA_FFMPEG_ROOT="${CUEBA_FFMPEG_ROOT}")
