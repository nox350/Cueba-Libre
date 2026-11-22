add_library(cueba_engine STATIC
    AudioExecutor.h AudioExecutor.cpp
    BuiltinExecutors.cpp
    CueEngine.h CueEngine.cpp
    CueExecutor.h
    EngineHost.h EngineHost.cpp)
target_link_libraries(cueba_engine PUBLIC cueba_model cueba_scheduler cueba_media_api PRIVATE cueba_log)
