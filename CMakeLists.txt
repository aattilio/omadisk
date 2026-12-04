cmake_minimum_required(VERSION 3.21)
project(omadisk LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 DBus)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)

file(GLOB omadisk_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
add_executable(omadisk ${omadisk_sources} src/resources.qrc)
target_include_directories(omadisk PRIVATE src)
target_link_libraries(omadisk PRIVATE
  Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus PkgConfig::FONTCONFIG)
target_compile_options(omadisk PRIVATE -Wall -Wextra)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS omadisk RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/omadisk.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/omadisk.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/omadisk)
