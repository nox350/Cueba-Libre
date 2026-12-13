add_library(cueba_model STATIC
    AudioOutput.h
    BuiltinCueTypes.h BuiltinCueTypes.cpp
    Cue.h Cue.cpp
    Continuation.h Continuation.cpp
    CueNumber.h CueNumber.cpp
    CueParams.h
    CueType.h CueType.cpp
    Fragment.h Fragment.cpp
    ModelMutator.h ModelMutator.cpp
    Project.h Project.cpp
    Validation.h Validation.cpp)
target_link_libraries(cueba_model PUBLIC cueba_core)
