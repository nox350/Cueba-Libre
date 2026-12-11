# Paquets de Cueba - Libre (étape de portabilité, point 4), fabriqués par « cpack » après
# « cmake --build » :
#  - Windows : installateur NSIS (Cueba-Libre-<version>-Windows-x64.exe) ;
#  - macOS   : image disque à glisser dans Applications, une par processeur
#              (Cueba-Libre-<version>-macOS-arm64.dmg pour Apple, -macOS-x86_64.dmg pour Intel).
# Linux : AppImage fabriquée par tools/make-appimage.sh à partir de « cmake --install ».
# Aucun paquet n'est signé par un développeur reconnu (K37).

set(CPACK_PACKAGE_NAME "Cueba-Libre")
set(CPACK_PACKAGE_VENDOR "Cueba - Libre")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Régie audiovisuelle et contrôle de spectacle")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "Cueba - Libre")
set(CPACK_STRIP_FILES OFF) # symboles gardés : diagnostics des plantages des versions intermédiaires

if(WIN32)
    set(CPACK_GENERATOR NSIS)
    set(CPACK_PACKAGE_FILE_NAME "Cueba-Libre-${PROJECT_VERSION}-Windows-x64")
    set(CPACK_NSIS_PACKAGE_NAME "Cueba - Libre ${PROJECT_VERSION}")
    set(CPACK_NSIS_DISPLAY_NAME "Cueba - Libre")
    set(CPACK_NSIS_MUI_ICON "${PROJECT_SOURCE_DIR}/resources/icons/cueba-libre.ico")
    set(CPACK_NSIS_MUI_UNIICON "${PROJECT_SOURCE_DIR}/resources/icons/cueba-libre.ico")
    set(CPACK_NSIS_INSTALLED_ICON_NAME "bin\\\\cueba-libre.exe")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_MANIFEST_DPI_AWARE ON)
    # Raccourci du menu Démarrer : bin\cueba-libre.exe, nommé « Cueba - Libre ».
    set(CPACK_PACKAGE_EXECUTABLES "cueba-libre" "Cueba - Libre")
    set(CPACK_NSIS_EXECUTABLES_DIRECTORY "bin")
    set(CPACK_NSIS_MUI_FINISHPAGE_RUN "bin\\\\cueba-libre.exe")
    # Page de licence de l'installateur (la GPL n'exige aucune acceptation : simple information).
    set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")
elseif(APPLE)
    set(CPACK_GENERATOR DragNDrop)
    set(CPACK_PACKAGE_FILE_NAME "Cueba-Libre-${PROJECT_VERSION}-macOS-${CMAKE_SYSTEM_PROCESSOR}")
    set(CPACK_DMG_VOLUME_NAME "Cueba - Libre ${PROJECT_VERSION}")
    set(CPACK_DMG_FORMAT UDZO)
    set(CPACK_PACKAGE_ICON "${PROJECT_SOURCE_DIR}/resources/icons/cueba-libre.icns") # icône du volume
    # Détachement de l'image temporaire réessayé (« Resource busy » pendant l'analyse par macOS).
    set(CPACK_COMMAND_HDIUTIL "${PROJECT_SOURCE_DIR}/tools/hdiutil-retry.sh")
else()
    set(CPACK_GENERATOR "") # AppImage : tools/make-appimage.sh
endif()

include(CPack)
