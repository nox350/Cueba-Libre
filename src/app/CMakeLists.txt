qt_add_executable(cueba-libre main.cpp)
target_link_libraries(cueba-libre PRIVATE cueba_ui cueba_audio cueba_media_library cueba_log cueba_ffmpeg Qt6::Widgets)
if(WIN32 OR APPLE)
    target_link_libraries(cueba-libre PRIVATE cueba_audio_miniaudio) # WASAPI, CoreAudio
endif()
target_compile_definitions(cueba-libre PRIVATE CUEBA_VERSION="${PROJECT_VERSION}")
if(CUEBA_DISTRIBUTION)
    target_compile_definitions(cueba-libre PRIVATE CUEBA_DISTRIBUTION=1)
endif()

# Icône de l'auteur (fichiers produits par tools/make-icons.sh) : fenêtres et barre des tâches.
set(CUEBA_ICONS_DIR "${PROJECT_SOURCE_DIR}/resources/icons")
set(CUEBA_WINDOW_ICON_SIZES 16 24 32 48 64 128 256)
set(icon_files "")
foreach(size IN LISTS CUEBA_WINDOW_ICON_SIZES)
    list(APPEND icon_files "${CUEBA_ICONS_DIR}/cueba-libre-${size}.png")
endforeach()
qt_add_resources(cueba-libre "icons" PREFIX "/icons" BASE "${CUEBA_ICONS_DIR}" FILES ${icon_files})

# --- Installation (base des paquets : AppImage, installateur Windows, .dmg) ---------------------
if(WIN32)
    # Application graphique (pas de console) ; icône du fichier .exe (Explorateur, raccourcis).
    configure_file(cueba-libre.rc.in "${CMAKE_CURRENT_BINARY_DIR}/cueba-libre.rc" @ONLY)
    target_sources(cueba-libre PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/cueba-libre.rc")
    set_target_properties(cueba-libre PROPERTIES WIN32_EXECUTABLE TRUE)
elseif(APPLE)
    set_target_properties(cueba-libre PROPERTIES
        MACOSX_BUNDLE TRUE
        OUTPUT_NAME "Cueba - Libre"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.cueba-libre.CuebaLibre"
        MACOSX_BUNDLE_BUNDLE_NAME "Cueba - Libre"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_ICON_FILE "cueba-libre.icns"
        # Bibliothèques embarquées dans Contents/Frameworks (FFmpeg, Qt).
        INSTALL_RPATH "@executable_path/../Frameworks")
    target_sources(cueba-libre PRIVATE "${CUEBA_ICONS_DIR}/cueba-libre.icns")
    set_source_files_properties("${CUEBA_ICONS_DIR}/cueba-libre.icns" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()

# Droits des dossiers et fichiers installés indépendants du umask de la machine de compilation.
set(CMAKE_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)

install(TARGETS cueba-libre
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Licences jointes à chaque paquet (point 5) : celle de Cueba - Libre (GPL-3.0 ou ultérieure),
# LISEZMOI.txt (composants, sources, remplacement des bibliothèques), puis celles des composants
# embarqués sur ce système. L'AppImage y ajoute celles de son runtime (tools/make-appimage.sh).
if(WIN32)
    set(CUEBA_LICENSES_DIR licences)
elseif(APPLE)
    set(CUEBA_LICENSES_DIR "Cueba - Libre.app/Contents/Resources/licences")
else()
    set(CUEBA_LICENSES_DIR ${CMAKE_INSTALL_DATADIR}/doc/cueba-libre)
endif()
set(lic "${PROJECT_SOURCE_DIR}/third_party/licenses")
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" DESTINATION "${CUEBA_LICENSES_DIR}" RENAME LICENSE.txt)
install(FILES "${PROJECT_SOURCE_DIR}/packaging/licences/LISEZMOI.txt"
              "${lic}/qt/LGPL-3.0.txt" "${lic}/qt/Qt-composants-tiers.txt"
        DESTINATION "${CUEBA_LICENSES_DIR}")
install(FILES "${lic}/ffmpeg/COPYING.LGPLv2.1" DESTINATION "${CUEBA_LICENSES_DIR}" RENAME FFmpeg-LGPL-2.1.txt)
install(FILES "${lic}/ffmpeg/LICENSE.md" DESTINATION "${CUEBA_LICENSES_DIR}" RENAME FFmpeg-LICENSE.md)
if(WIN32 OR APPLE)
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/miniaudio/LICENSE" DESTINATION "${CUEBA_LICENSES_DIR}"
            RENAME miniaudio-LICENSE.txt)
else()
    # ICU, copiée avec Qt par le déploiement (Linux seulement).
    install(FILES "${lic}/icu/LICENSE" DESTINATION "${CUEBA_LICENSES_DIR}" RENAME ICU-LICENSE.txt)
endif()

# FFmpeg LGPL compilée par tools/build-ffmpeg.sh : bibliothèques partagées embarquées telles
# quelles (obligation LGPL : remplaçables par l'utilisateur), seulement celles que l'application charge.
set(ffmpeg_libs avformat avcodec avutil swresample)
if(WIN32)
    foreach(lib IN LISTS ffmpeg_libs)
        file(GLOB dll "${CUEBA_FFMPEG_ROOT}/bin/${lib}-*.dll")
        if(NOT dll)
            message(FATAL_ERROR "DLL de FFmpeg introuvable : ${CUEBA_FFMPEG_ROOT}/bin/${lib}-*.dll")
        endif()
        install(FILES ${dll} DESTINATION ${CMAKE_INSTALL_BINDIR})
    endforeach()
    # Bibliothèques d'exécution de Visual C++, à côté du .exe (redistribuables autorisés par Microsoft).
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
    set(CMAKE_INSTALL_UCRT_LIBRARIES FALSE)
    include(InstallRequiredSystemLibraries)
else()
    set(ffmpeg_dest ${CMAKE_INSTALL_LIBDIR})
    if(APPLE)
        set(ffmpeg_dest "Cueba - Libre.app/Contents/Frameworks")
    endif()
    foreach(lib IN LISTS ffmpeg_libs)
        # Le fichier réel et ses noms courts (libavcodec.so.63 → libavcodec.so.63.1.102).
        file(GLOB files "${CUEBA_FFMPEG_ROOT}/lib/lib${lib}.*")
        list(FILTER files EXCLUDE REGEX "\\.(a|la)$")
        if(NOT files)
            message(FATAL_ERROR "Bibliothèque FFmpeg introuvable : ${CUEBA_FFMPEG_ROOT}/lib/lib${lib}.*")
        endif()
        install(FILES ${files} DESTINATION "${ffmpeg_dest}")
    endforeach()
endif()

# Qt : bibliothèques et modules nécessaires copiés à côté de l'application (windeployqt sous
# Windows, macdeployqt sous macOS, déploiement générique de Qt sous Linux).
# Linux : Qt n'embarque d'office que l'affichage X11 ; Wayland (bureaux récents) et « offscreen »
# (lancement sans écran, diagnostics) sont ajoutés. Windows : bibliothèques de Visual C++ installées
# plus haut, pas l'installateur vc_redist de windeployqt.
set(deploy_options "")
if(WIN32)
    list(APPEND deploy_options NO_COMPILER_RUNTIME)
elseif(NOT APPLE)
    list(APPEND deploy_options INCLUDE_PLUGINS qwayland qoffscreen)
endif()
qt_generate_deploy_app_script(TARGET cueba-libre OUTPUT_SCRIPT qt_deploy_script NO_TRANSLATIONS ${deploy_options})
install(SCRIPT "${qt_deploy_script}")
if(NOT WIN32 AND NOT APPLE)
    # qt.conf est écrit par le déploiement de Qt avec le umask courant : 644 imposé.
    install(CODE [[
        file(CHMOD "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/bin/qt.conf"
             PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    ]])
endif()

if(APPLE)
    # Les outils de déploiement modifient les binaires : signature ad hoc refaite pour tout le
    # paquet (obligatoire sur processeur Apple). Pas de signature de développeur (K37).
    install(CODE [[
        execute_process(COMMAND codesign --force --deep --sign - "${CMAKE_INSTALL_PREFIX}/Cueba - Libre.app"
                        RESULT_VARIABLE rc)
        if(NOT rc EQUAL 0)
            message(FATAL_ERROR "Échec de la signature ad hoc du paquet macOS.")
        endif()
    ]])
elseif(NOT WIN32)
    # Linux : lanceur du bureau, type de fichier et icônes (utilisés aussi par l'AppImage).
    install(FILES cueba-libre.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    # Type de fichier .cueba (« application/x-cueba-libre »), ouvert par le lanceur ci-dessus.
    install(FILES cueba-libre.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages)
    foreach(size 16 24 32 48 64 128 256 512)
        install(FILES "${CUEBA_ICONS_DIR}/cueba-libre-${size}.png"
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
                RENAME cueba-libre.png)
    endforeach()
endif()
