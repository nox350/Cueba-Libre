add_library(cueba_ui STATIC
    DevicesWindow.h DevicesWindow.cpp
    ControlPanel.h ControlPanel.cpp
    LevelMeter.h LevelMeter.cpp
    CueIcons.h CueIcons.cpp
    CueTreeModel.h CueTreeModel.cpp
    Inspector.h Inspector.cpp
    Theme.h Theme.cpp
    CueFilter.h CueFilter.cpp
    FileOpenFilter.h MainWindow.h MainWindow.cpp MainWindowList.cpp MainWindowBundle.cpp
    PreferencesDialog.h PreferencesDialog.cpp
    ShortcutCatalog.h ShortcutCatalog.cpp
    PlaybackText.h PlaybackText.cpp
    FileDropDialog.h FileDropDialog.cpp
    TimeText.h TimeText.cpp
    SeekBar.h SeekBar.cpp
    DecimalSpinBox.h)
target_include_directories(cueba_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(cueba_ui PUBLIC cueba_commands cueba_engine cueba_settings cueba_hardware cueba_platform cueba_media_api Qt6::Widgets PRIVATE cueba_project cueba_log)
