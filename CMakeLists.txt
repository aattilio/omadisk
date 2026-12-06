cmake_minimum_required(VERSION 3.21)
project(omadisk LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 DBus Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB omadisk_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM omadisk_sources ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp)
add_library(omadisk_core STATIC ${omadisk_sources})
target_include_directories(omadisk_core PUBLIC src)
target_link_libraries(omadisk_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus PkgConfig::FONTCONFIG)
target_compile_options(omadisk_core PUBLIC -Wall -Wextra)

add_executable(omadisk src/main.cpp src/resources.qrc)
target_link_libraries(omadisk PRIVATE omadisk_core)

enable_testing()
add_executable(omadisk_tests tests/omadisk_tests.cpp)
target_link_libraries(omadisk_tests PRIVATE omadisk_core Qt6::Test)
target_compile_definitions(omadisk_tests PRIVATE OMADISK_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME omadisk_tests COMMAND omadisk_tests)
set_tests_properties(omadisk_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS omadisk RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/omadisk.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/omadisk.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/omadisk)
