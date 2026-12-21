# Asima Hub: Asima OS's online companion, the same on every computer (D75): it shows what Asima OS
# does on the PC, downloads either edition's ISO, writes the USB stick and downloads update files
# for Asima Updater, and shows the news. It ships as a Flatpak and an AppImage (packaging/) and is
# never part of the Asima OS image.
cmake_minimum_required(VERSION 3.24)
# The Asima OS apps' version (Stable 1.12, asimaos-official's 1 Dec 2026 document); .1: the Hub's own
# release within it (D75: the same pages on every computer).
project(asimaos-hub VERSION 1.12.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Quick QuickControls2 Svg Network LinguistTools)
# D-Bus (UDisks, notifications, portals) is Linux's; Windows has its own ways (src/*: Q_OS_WIN).
if(NOT WIN32)
    find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)
endif()
qt_standard_project_setup(REQUIRES 6.8 I18N_SOURCE_LANGUAGE en I18N_TRANSLATED_LANGUAGES bn hi ja)
set(QT_QML_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml)

# Asima UI, the design system the Hub shares with the Asima OS apps (QML module "Asima.Ui"). This
# repository carries a copy in ui/; where the Hub sits next to the OS (../asimaos/asimaos-shared/apps/ui), that one is used.
set(ASIMAOS_UI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ui")
if(NOT EXISTS "${ASIMAOS_UI_DIR}/CMakeLists.txt")
    set(ASIMAOS_UI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../asimaos/asimaos-shared/apps/ui")
endif()
add_subdirectory("${ASIMAOS_UI_DIR}" asimaos-ui)

# Where the app looks for releases (https://…/feed.json). Empty: the app says it has no release server.
set(ASIMAOS_HUB_FEED "" CACHE STRING "Address (https://) of the Asima Hub release feed")

# The feed's signature is checked with OpenSSL (Ed25519), which the Flatpak runtime has.
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)

qt_add_executable(asimaos-hub
    src/main.cpp
    src/feedcheck.h
    src/feedcheck.cpp
    src/hubengine.h
    src/hubengine.cpp
    src/pccheck.h
    src/pccheck.cpp
    src/usbwriter.h
    src/usbwriter.cpp
)
target_compile_definitions(asimaos-hub PRIVATE
    ASIMAOS_HUB_FEED="${ASIMAOS_HUB_FEED}"
    ASIMAOS_HUB_VERSION="${PROJECT_VERSION}")

# The QML type registration (generated) includes the singletons' headers from src/.
target_include_directories(asimaos-hub PRIVATE src)

qt_add_qml_module(asimaos-hub
    URI AsimaHub
    VERSION 1.0
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/AsimaHub
    QML_FILES
        Main.qml
        EditionSwitch.qml
        UpdatesPage.qml
        NewsPage.qml
        GetPage.qml
        UsbPage.qml
        SourcesPage.qml
)

target_link_libraries(asimaos-hub PRIVATE
    Qt6::Gui Qt6::Quick Qt6::QuickControls2 Qt6::Network
    OpenSSL::Crypto
    asimaos_ui
    asimaos_uiplugin
)
if(WIN32)
    # Windows 10 and 11: the firmware type, the storage queries, the administrator prompt.
    target_compile_definitions(asimaos-hub PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00 UNICODE _UNICODE)
    target_link_libraries(asimaos-hub PRIVATE shell32)
    set_target_properties(asimaos-hub PROPERTIES WIN32_EXECUTABLE ON)
    # The program's icon (packaging/windows.sh makes it from Asima UI's Hub icon).
    set(ASIMAOS_HUB_ICON "" CACHE FILEPATH "A Windows .ico for the program")
    if(ASIMAOS_HUB_ICON)
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/asimaos-hub.rc" "IDI_ICON1 ICON \"${ASIMAOS_HUB_ICON}\"\n")
        target_sources(asimaos-hub PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/asimaos-hub.rc")
    endif()
else()
    target_link_libraries(asimaos-hub PRIVATE Qt6::DBus)
endif()

# Translations: i18n/asimaos_<lang>.ts (the name Asima UI loads), built into the app (":/i18n").
# `cmake --build build --target update_translations` collects new strings.
qt_add_translations(TARGETS asimaos-hub TS_FILE_BASE asimaos TS_FILE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/i18n
                    RESOURCE_PREFIX /i18n)

include(GNUInstallDirs)
install(TARGETS asimaos-hub RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES io.github.asimaos.Hub.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES io.github.asimaos.Hub.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES "${ASIMAOS_UI_DIR}/assets/apps/hub.svg"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps RENAME io.github.asimaos.Hub.svg)
