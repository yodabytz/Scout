cmake_minimum_required(VERSION 3.21)
project(Scout VERSION 0.1.4 LANGUAGES CXX)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/app/version.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/scout_version.h"
    @ONLY
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    # Keep the shared source tree portable. The architecture is selected by the
    # configure preset so native Silicon builds do not require a universal Qt.
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum supported macOS version")
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Widgets Network Sql Test)

# A macOS .app must carry its Qt frameworks.  Linking against the Homebrew Qt
# installation is fine while developing, but leaving those absolute framework
# paths in the finished bundle makes it launch only on the build machine.
if(APPLE)
    find_program(SCOUT_MACDEPLOYQT
        macdeployqt
        HINTS
            "${Qt6_DIR}/../../../bin"
            "${Qt6Core_DIR}/../../../bin"
    )
    if(NOT SCOUT_MACDEPLOYQT)
        message(FATAL_ERROR "macdeployqt was not found; a distributable macOS Scout app cannot be produced")
    endif()
    get_filename_component(SCOUT_QT_PREFIX "${Qt6_DIR}/../../.." ABSOLUTE)
    find_file(SCOUT_DBUS_LIBRARY
        NAMES libdbus-1.3.dylib
        PATHS /usr/local/opt/dbus/lib /opt/homebrew/opt/dbus/lib
        NO_DEFAULT_PATH
    )
    if(NOT SCOUT_DBUS_LIBRARY)
        message(FATAL_ERROR "The Qt build requires libdbus-1.3.dylib, but it was not found")
    endif()
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ScoutMacDeploy.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/ScoutMacDeploy.cmake"
        @ONLY
    )
endif()

add_library(scout_core
    src/core/article.h
    src/core/article.cpp
    src/core/threading.h
    src/core/threading.cpp
    src/core/scoring.h
    src/core/scoring.cpp
    src/storage/database.h
    src/storage/database.cpp
    src/nntp/nntpclient.h
    src/nntp/nntpclient.cpp
    src/tasks/taskmanager.h
    src/tasks/taskmanager.cpp
    src/binaries/decoder.h
    src/binaries/decoder.cpp
)
target_include_directories(scout_core PUBLIC src)
target_link_libraries(scout_core PUBLIC Qt6::Core Qt6::Network Qt6::Sql)

add_executable(scout WIN32 MACOSX_BUNDLE
    src/app/main.cpp
    src/gui/mainwindow.h
    src/gui/mainwindow.cpp
    src/gui/settingsdialog.h
    src/gui/settingsdialog.cpp
    scout.qrc
    scout.icns
)
if(WIN32)
    target_sources(scout PRIVATE scout.rc scout.ico)
endif()
target_link_libraries(scout PRIVATE scout_core Qt6::Widgets)
target_include_directories(scout PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
set_target_properties(scout PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.scout.newsreader"
    MACOSX_BUNDLE_BUNDLE_NAME "Scout"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_ICON_FILE "scout.icns"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/src/app/Info.plist.in"
)
set_source_files_properties(scout.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

enable_testing()
add_executable(scout_article_tests tests/test_article.cpp)
target_link_libraries(scout_article_tests PRIVATE scout_core Qt6::Test)
add_test(NAME scout_article_tests COMMAND scout_article_tests)

add_executable(scout_database_tests tests/test_database.cpp)
target_link_libraries(scout_database_tests PRIVATE scout_core Qt6::Test)
add_test(NAME scout_database_tests COMMAND scout_database_tests)

add_executable(scout_threading_tests tests/test_threading.cpp)
target_link_libraries(scout_threading_tests PRIVATE scout_core Qt6::Test)
add_test(NAME scout_threading_tests COMMAND scout_threading_tests)

add_executable(scout_scoring_tests tests/test_scoring.cpp)
target_link_libraries(scout_scoring_tests PRIVATE scout_core Qt6::Test)
add_test(NAME scout_scoring_tests COMMAND scout_scoring_tests)

add_executable(scout_binary_tests tests/test_binary.cpp)
target_link_libraries(scout_binary_tests PRIVATE scout_core Qt6::Test)
add_test(NAME scout_binary_tests COMMAND scout_binary_tests)

install(TARGETS scout RUNTIME DESTINATION bin BUNDLE DESTINATION .)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/scout.desktop"
    DESTINATION share/applications)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/scout-icon.png"
    DESTINATION share/icons/hicolor/256x256/apps
    RENAME scout.png)

if(APPLE)
    # Run after the bundle has been copied to the requested install prefix.
    # macdeployqt copies Qt frameworks/plugins and rewrites the Mach-O install
    # names to @rpath-relative paths. This also works with staging prefixes.
    install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/ScoutMacDeploy.cmake")
endif()

set(CPACK_PACKAGE_NAME "scout")
set(CPACK_PACKAGE_VENDOR "Scout Project")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Cross-platform graphical Usenet newsreader")
set(CPACK_PACKAGE_DESCRIPTION "Scout is a Qt desktop Usenet newsreader with threaded reading, NNTP profiles, scoring, MIME and binary support.")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_CONTACT "Scout Project")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/README.md")
set(CPACK_GENERATOR "DEB")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION "net")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
# Do not let dpkg-shlibdeps encode only the package naming convention of the
# build host. Ubuntu's t64 transition renamed the Qt runtime packages while
# keeping the Qt shared-library ABI; a package built on a t64 host must also
# install on a compatible pre-t64 Ubuntu flavor.
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS OFF)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libc6 (>= 2.34), libgcc-s1 (>= 3.0), libstdc++6 (>= 5), libqt6core6t64 (>= 6.4.0) | libqt6core6 (>= 6.4.0), libqt6gui6t64 (>= 6.4.0) | libqt6gui6 (>= 6.4.0), libqt6widgets6t64 (>= 6.4.0) | libqt6widgets6 (>= 6.4.0), libqt6network6t64 (>= 6.4.0) | libqt6network6 (>= 6.4.0), libqt6sql6t64 (>= 6.1.2) | libqt6sql6 (>= 6.1.2), libqt6sql6-sqlite (>= 6.4.0)")
include(CPack)
