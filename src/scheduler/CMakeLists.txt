add_library(cueba_scheduler STATIC
    Scheduler.h Scheduler.cpp)
target_link_libraries(cueba_scheduler PUBLIC cueba_core)
