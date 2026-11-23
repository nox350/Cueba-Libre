add_library(cueba_ui STATIC
    ControlPanel.h ControlPanel.cpp
    CueIcons.h CueIcons.cpp
    CueTreeModel.h CueTreeModel.cpp
    Inspector.h Inspector.cpp
    Theme.h Theme.cpp
    CueFilter.h CueFilter.cpp
    MainWindow.h MainWindow.cpp MainWindowList.cpp
    PreferencesDialog.h PreferencesDialog.cpp
    ShortcutCatalog.h ShortcutCatalog.cpp
    TimeText.h TimeText.cpp)
target_include_directories(cueba_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(cueba_ui PUBLIC cueba_commands cueba_engine cueba_settings cueba_platform Qt6::Widgets PRIVATE cueba_project cueba_log)
