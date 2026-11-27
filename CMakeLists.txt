cmake_minimum_required(VERSION 3.21)

project(naviplayer VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Network Multimedia)
qt_standard_project_setup()

# TagLib 2.0+ reads the tags of local music files.
# Linux: through pkg-config. Windows (vcpkg): through TagLib's CMake package.
find_package(PkgConfig QUIET)
if(PKG_CONFIG_FOUND)
    pkg_check_modules(TAGLIB IMPORTED_TARGET taglib>=2.0)
endif()
if(TAGLIB_FOUND)
    set(NAVIPLAYER_TAGLIB PkgConfig::TAGLIB)
else()
    find_package(TagLib 2.0 REQUIRED CONFIG)
    set(NAVIPLAYER_TAGLIB TagLib::tag)
endif()

qt_add_executable(naviplayer WIN32
    src/main.cpp
    src/Types.h
    src/AppSettings.h
    src/SubsonicApi.h src/SubsonicApi.cpp
    src/AlbumDeck.h src/AlbumDeck.cpp
    src/LocalLibrary.h src/LocalLibrary.cpp
    src/StateStore.h src/StateStore.cpp
    src/Controller.h src/Controller.cpp
    src/MainWindow.h src/MainWindow.cpp
    src/TrayIcon.h src/TrayIcon.cpp
    src/SettingsDialog.h src/SettingsDialog.cpp
    src/SearchDialog.h src/SearchDialog.cpp
    src/TextUtil.h
    src/Theme.h src/Theme.cpp
    src/Icons.h src/Icons.cpp
)

target_compile_definitions(naviplayer PRIVATE APP_VERSION="${PROJECT_VERSION}")
target_link_libraries(naviplayer PRIVATE Qt6::Widgets Qt6::Network Qt6::Multimedia ${NAVIPLAYER_TAGLIB})

# MPRIS media controls (GNOME top bar, KDE media widget, playerctl, media keys)
if(UNIX AND NOT APPLE)
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    target_sources(naviplayer PRIVATE src/Mpris.h src/Mpris.cpp)
    target_link_libraries(naviplayer PRIVATE Qt6::DBus)
    target_compile_definitions(naviplayer PRIVATE HAVE_MPRIS)
endif()

include(GNUInstallDirs)
install(TARGETS naviplayer RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(UNIX AND NOT APPLE)
    # Exec= gets the full path, so the menu entry also works for a ~/.local install
    configure_file(data/naviplayer.desktop.in ${CMAKE_CURRENT_BINARY_DIR}/naviplayer.desktop @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/naviplayer.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES data/naviplayer.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()
