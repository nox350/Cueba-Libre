add_library(cueba_engine STATIC
    BuiltinExecutors.cpp
    CueEngine.h CueEngine.cpp
    CueExecutor.h
    EngineHost.h EngineHost.cpp)
target_link_libraries(cueba_engine PUBLIC cueba_model cueba_scheduler PRIVATE cueba_log)
