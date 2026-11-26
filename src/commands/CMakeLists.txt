add_library(cueba_commands STATIC
    Command.h
    CommandDispatcher.h CommandDispatcher.cpp
    CueCommands.h CueCommands.cpp
    ListCommands.h ListCommands.cpp
    OutputCommands.h OutputCommands.cpp)
target_link_libraries(cueba_commands PUBLIC cueba_model PRIVATE cueba_log)
