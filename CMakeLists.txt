cmake_minimum_required(VERSION 3.21)
project(Scout VERSION 0.1.8 LANGUAGES CXX)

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
find_package(LibArchive 3.3 REQUIRED)

# A macOS .app must carry its Qt frameworks.  Linking against the Homebrew Qt
# installation is fine while developing, but leaving those absolute framework
# paths in the finished bundle makes it launch only on the build machine.
if(APPLE)
    # Prefer the deployment tool shipped with the exact Qt installation used
    # by the link step.  A PATH lookup can silently select another Homebrew Qt
    # (for example 6.7 beside 6.9), producing a bundle that aborts while Qt
    # rejects its mismatched Cocoa platform plugin.
    if(EXISTS "/usr/local/Cellar/qtbase/6.9.3_1/bin/macdeployqt")
        set(SCOUT_MACDEPLOYQT "/usr/local/Cellar/qtbase/6.9.3_1/bin/macdeployqt")
    else()
        find_program(SCOUT_MACDEPLOYQT
            NAMES macdeployqt
            HINTS "${Qt6_DIR}/../../../bin" "${Qt6Core_DIR}/../../../bin"
            NO_DEFAULT_PATH
        )
    endif()
    if(NOT SCOUT_MACDEPLOYQT)
        find_program(SCOUT_MACDEPLOYQT NAMES macdeployqt)
    endif()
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
    find_file(SCOUT_BROTLI_COMMON_LIBRARY NAMES libbrotlicommon.1.dylib PATHS /usr/local/lib /opt/homebrew/lib NO_DEFAULT_PATH)
    find_file(SCOUT_BROTLI_DEC_LIBRARY NAMES libbrotlidec.1.dylib PATHS /usr/local/lib /opt/homebrew/lib NO_DEFAULT_PATH)
    if(NOT SCOUT_BROTLI_COMMON_LIBRARY OR NOT SCOUT_BROTLI_DEC_LIBRARY)
        message(FATAL_ERROR "The Qt build requires Brotli runtime libraries for a distributable macOS bundle")
    endif()
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ScoutMacDeploy.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/ScoutMacDeploy.cmake"
        @ONLY
    )
endif()

add_library(scout_i18n src/i18n/language.cpp src/i18n/language.h translations/translations.qrc)
target_include_directories(scout_i18n PUBLIC src)
target_link_libraries(scout_i18n PUBLIC Qt6::Core)

add_library(scout_core
    src/core/article.h
    src/core/article.cpp
    src/core/threading.h
    src/core/threading.cpp
    src/core/scoring.h
    src/core/scoring.cpp
    src/storage/transfer.h
    src/storage/transfer.cpp
    src/storage/database.h
    src/storage/database.cpp
    src/nntp/subscriptionworker.cpp
    src/nntp/subscriptionworker.h
    src/nntp/nntpclient.h
    src/nntp/nntpclient.cpp
    src/tasks/taskmanager.h
    src/tasks/taskmanager.cpp
    src/binaries/decoder.h
    src/binaries/decoder.cpp
)
target_include_directories(scout_core PUBLIC src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(scout_core PUBLIC Qt6::Core Qt6::Network Qt6::Sql)
target_include_directories(scout_core PRIVATE ${LibArchive_INCLUDE_DIRS})
if(APPLE)
    # macOS supplies the runtime library. Use the development package for its headers.
    target_link_libraries(scout_core PRIVATE "-larchive")
else()
    target_link_libraries(scout_core PRIVATE LibArchive::LibArchive)
endif()

add_library(scout_xface STATIC src/gui/xface/xface.cpp)
target_link_libraries(scout_xface PRIVATE Qt6::Gui)

add_library(scout_openpgp STATIC src/gui/openpgp.cpp)
target_link_libraries(scout_openpgp PRIVATE Qt6::Widgets)

add_library(scout_emoji OBJECT src/gui/emojipicker.cpp assets/emoji/emoji.qrc)
target_link_libraries(scout_emoji PRIVATE Qt6::Widgets)

find_path(SCOUT_HUNSPELL_INCLUDE hunspell/hunspell.h REQUIRED)
find_library(SCOUT_HUNSPELL_LIBRARY NAMES hunspell-1.7 hunspell REQUIRED)
add_library(scout_spelling STATIC src/gui/composerspelling.cpp)
target_include_directories(scout_spelling PRIVATE ${SCOUT_HUNSPELL_INCLUDE})
target_link_libraries(scout_spelling PRIVATE Qt6::Widgets ${SCOUT_HUNSPELL_LIBRARY})
if(APPLE)
    enable_language(OBJCXX)
    set_source_files_properties(src/gui/composerspelling.cpp PROPERTIES LANGUAGE OBJCXX)
    set_target_properties(scout_spelling PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED ON)
    target_link_libraries(scout_spelling PRIVATE "-framework AppKit")
else()
    file(COPY assets/dictionaries DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
    install(DIRECTORY assets/dictionaries DESTINATION share/scout)
endif()
target_link_libraries(scout_core PUBLIC scout_spelling)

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
    configure_file(src/app/version.rc.in "${CMAKE_CURRENT_BINARY_DIR}/generated/scout_version.rc" @ONLY)
    target_sources(scout PRIVATE scout.rc scout.ico "${CMAKE_CURRENT_BINARY_DIR}/generated/scout_version.rc")
endif()
target_link_libraries(scout PRIVATE scout_xface scout_openpgp scout_emoji scout_core scout_i18n Qt6::Widgets)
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
target_sources(scout PRIVATE translations/qt/COPYRIGHT translations/qt/LICENSE.GPL3)
set_source_files_properties(translations/qt/COPYRIGHT translations/qt/LICENSE.GPL3 PROPERTIES MACOSX_PACKAGE_LOCATION Resources/licenses)
install(FILES translations/qt/COPYRIGHT translations/qt/LICENSE.GPL3 DESTINATION share/doc/scout/qt-translations)

enable_testing()
# Native desktop backends exercise real font metrics and completion-popup
# focus behavior on Windows and macOS. Linux CI can use the offscreen backend.
set(SCOUT_TEST_PLATFORM offscreen)
if(WIN32)
    set(SCOUT_TEST_PLATFORM windows)
elseif(APPLE)
    set(SCOUT_TEST_PLATFORM cocoa)
endif()
add_executable(scout_refresh_tests tests/test_refresh.cpp src/gui/settingsdialog.cpp src/gui/settingsdialog.h src/gui/mainwindow.cpp src/gui/mainwindow.h scout.qrc)
target_link_libraries(scout_refresh_tests PRIVATE scout_xface scout_openpgp scout_emoji scout_core scout_i18n Qt6::Widgets Qt6::Test)
add_test(NAME scout_refresh_tests COMMAND scout_refresh_tests)
set_tests_properties(scout_refresh_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=${SCOUT_TEST_PLATFORM}" TIMEOUT 300)

add_executable(scout_language_tests tests/test_language.cpp src/gui/settingsdialog.cpp src/gui/settingsdialog.h src/gui/mainwindow.cpp src/gui/mainwindow.h scout.qrc)
target_link_libraries(scout_language_tests PRIVATE scout_xface scout_openpgp scout_emoji scout_core scout_i18n Qt6::Widgets Qt6::Test)
target_compile_definitions(scout_language_tests PRIVATE SCOUT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME scout_language_tests COMMAND scout_language_tests)
set_tests_properties(scout_language_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=${SCOUT_TEST_PLATFORM}" TIMEOUT 90)

if(APPLE)
    add_executable(scout-plugin-runner src/plugins/macrunner.cpp)
    target_link_libraries(scout-plugin-runner PRIVATE "-framework JavaScriptCore" "-lsandbox")
    add_custom_command(TARGET scout POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:scout>/Contents/Helpers"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:scout-plugin-runner>" "$<TARGET_BUNDLE_DIR:scout>/Contents/Helpers/scout-plugin-runner")
endif()

add_library(scout_plugins STATIC src/plugins/pluginhost.cpp src/plugins/postingroute.cpp)
target_link_libraries(scout_plugins PRIVATE scout_core Qt6::Widgets Qt6::Network)
if(NOT APPLE)
    include(cmake/PortablePluginRunner.cmake)
endif()
foreach(target scout scout_refresh_tests scout_language_tests)
    target_link_libraries(${target} PRIVATE scout_plugins)
    if(APPLE)
        add_dependencies(${target} scout-plugin-runner)
    else()
        add_dependencies(${target} portable_plugin_runner)
    endif()
endforeach()

add_executable(scout_settings_tests tests/test_settings.cpp src/gui/settingsdialog.cpp src/gui/settingsdialog.h)
target_include_directories(scout_settings_tests PRIVATE src)
target_link_libraries(scout_settings_tests PRIVATE scout_core scout_i18n Qt6::Widgets Qt6::Network Qt6::Test)
add_test(NAME scout_settings_tests COMMAND scout_settings_tests)
set_tests_properties(scout_settings_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=${SCOUT_TEST_PLATFORM}")

add_executable(scout_transfer_tests tests/test_transfer.cpp)
target_link_libraries(scout_transfer_tests PRIVATE scout_core Qt6::Gui Qt6::Test)
add_test(NAME scout_transfer_tests COMMAND scout_transfer_tests)
set_tests_properties(scout_transfer_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=${SCOUT_TEST_PLATFORM}")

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
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/scout-256.png"
    DESTINATION share/icons/hicolor/256x256/apps
    RENAME scout.png)

if(APPLE)
    # Run after the bundle has been copied to the requested install prefix.
    # macdeployqt copies Qt frameworks/plugins and rewrites the Mach-O install
    # names to @rpath-relative paths. This also works with staging prefixes.
    install(PROGRAMS "$<TARGET_FILE:scout-plugin-runner>" DESTINATION scout.app/Contents/Helpers)
    install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/ScoutMacDeploy.cmake")
    install(DIRECTORY assets/licenses/hunspell DESTINATION scout.app/Contents/Resources/licenses)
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
set(CPACK_DEBIAN_PACKAGE_DEPENDS "fonts-noto-color-emoji, libhunspell-1.7-0, libarchive13t64 | libarchive13, libc6 (>= 2.34), libgcc-s1 (>= 3.0), libstdc++6 (>= 5), libqt6core6t64 (>= 6.4.0) | libqt6core6 (>= 6.4.0), libqt6gui6t64 (>= 6.4.0) | libqt6gui6 (>= 6.4.0), libqt6widgets6t64 (>= 6.4.0) | libqt6widgets6 (>= 6.4.0), libqt6network6t64 (>= 6.4.0) | libqt6network6 (>= 6.4.0), libqt6sql6t64 (>= 6.1.2) | libqt6sql6 (>= 6.1.2), libqt6sql6-sqlite (>= 6.4.0)")
include(CPack)
