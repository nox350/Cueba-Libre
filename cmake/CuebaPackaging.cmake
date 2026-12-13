# Paquets de Cueba - Libre (étape de portabilité, point 4), fabriqués par « cpack » après
# « cmake --build » :
#  - Windows : installateur NSIS (Cueba-Libre-<version>-Windows-x64.exe) ;
#  - macOS   : image disque à glisser dans Applications, une par processeur
#              (Cueba-Libre-<version>-macOS-arm64.dmg pour Apple, -macOS-x86_64.dmg pour Intel).
#  - Linux   : paquet .deb (cueba-libre_<version>_amd64.deb) ; l'AppImage est fabriquée par
#              tools/make-appimage.sh à partir de « cmake --install ».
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
    # « Lancer Cueba - Libre » en fin d'installation : CPack préfixe déjà par
    # $INSTDIR\<CPACK_NSIS_EXECUTABLES_DIRECTORY>\ ; « bin\\cueba-libre.exe » visait donc
    # bin\bin\cueba-libre.exe, et rien ne se lançait (essai Windows réel, 2026-12-13).
    set(CPACK_NSIS_MUI_FINISHPAGE_RUN "cueba-libre.exe")
    # Projets .cueba ouverts par Cueba - Libre (double-clic dans l'Explorateur, icône des
    # fichiers) ; retiré à la désinstallation, l'extension seulement si elle est encore à nous.
    # Écriture CMake : chaque guillemet et chaque barre oblique inverse est échappé une fois (la
    # valeur est relue dans CPackConfig.cmake).
    set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS [=[
  WriteRegStr HKCR \".cueba\" \"\" \"CuebaLibre.Projet\"
  WriteRegStr HKCR \"CuebaLibre.Projet\" \"\" \"Projet Cueba - Libre\"
  WriteRegStr HKCR \"CuebaLibre.Projet\\DefaultIcon\" \"\" \"$INSTDIR\\bin\\cueba-libre.exe,0\"
  WriteRegStr HKCR \"CuebaLibre.Projet\\shell\\open\\command\" \"\" '\"$INSTDIR\\bin\\cueba-libre.exe\" \"%1\"'
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
]=])
    set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS [=[
  ReadRegStr $0 HKCR \".cueba\" \"\"
  StrCmp $0 \"CuebaLibre.Projet\" 0 +2
  DeleteRegKey HKCR \".cueba\"
  DeleteRegKey HKCR \"CuebaLibre.Projet\"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
]=])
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
    # Paquet .deb (Debian, Ubuntu, Linux Mint) installé dans /opt/cueba-libre avec ses propres Qt
    # et FFmpeg ; dépendances du système (glibc, PipeWire, X11/Wayland…) calculées par
    # dpkg-shlibdeps. L'AppImage est fabriquée à part (tools/make-appimage.sh).
    set(CPACK_GENERATOR DEB)
    set(CPACK_PACKAGING_INSTALL_PREFIX "/opt/cueba-libre")
    set(CPACK_DEBIAN_PACKAGE_NAME "cueba-libre")
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT) # cueba-libre_<version>_amd64.deb
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "nox350 <nox350@users.noreply.github.com>")
    set(CPACK_DEBIAN_PACKAGE_SECTION "sound")
    set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/nox350/Cueba-Libre")
    set(CPACK_DEBIAN_PACKAGE_DESCRIPTION "Audio, vidéo et éclairage pilotés par un seul moteur de cues.")
    set(CPACK_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
        OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS_PRIVATE_DIRS "opt/cueba-libre/lib") # relatif à la racine du paquet
    set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA "${PROJECT_SOURCE_DIR}/packaging/deb/postinst;${PROJECT_SOURCE_DIR}/packaging/deb/prerm")
    set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION ON)
endif()

include(CPack)
