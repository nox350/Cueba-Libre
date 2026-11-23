cueba_add_test(tst_media_api tst_media_api.cpp LIBS cueba_media_api)

# Chaque en-tête doit compiler seul (inclus en premier dans sa propre unité de compilation).
foreach(header MediaTypes IPlaybackInstance IAudioEngine IVideoEngine IDisplayManager IMediaProbe)
    set(tu ${CMAKE_CURRENT_BINARY_DIR}/standalone_${header}.cpp)
    file(CONFIGURE OUTPUT ${tu} CONTENT "#include \"media_api/${header}.h\"\n")
    target_sources(tst_media_api PRIVATE ${tu})
endforeach()
