cmake_minimum_required(VERSION 3.16)
project(navi VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Build type: cmake -DCMAKE_BUILD_TYPE=Debug|Release (default: Release)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS Debug Release)
endif()

option(NAVI_SANITIZE "Enable ASan/UBSan (Debug builds only)" OFF)

set(CMAKE_CXX_FLAGS_DEBUG "-O0 -g3 -Wall -Wextra -DNAVI_DEBUG")
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")

if(NAVI_SANITIZE AND CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

option(NAVI_ENABLE_MUPDF "Document thumbnails via MuPDF" ON)
option(NAVI_ENABLE_FFMPEG "Video thumbnails via FFmpeg" ON)
option(NAVI_ENABLE_IMAGEMAGICK "Image thumbnails via ImageMagick" ON)
option(NAVI_ENABLE_DJVU "DjVu document thumbnails via DjVuLibre" ON)
option(NAVI_ENABLE_SYNTAX_HIGHLIGHTING "Syntax highlighting in text previews via KSyntaxHighlighting" ON)
option(NAVI_ENABLE_LIBARCHIVE "Support for comic book archives (cbr, cb7) via libarchive" ON)

include(GNUInstallDirs)

find_package(PkgConfig REQUIRED)
find_package(Qt6 COMPONENTS Core Gui Widgets DBus REQUIRED)
pkg_check_modules(LUA REQUIRED IMPORTED_TARGET lua5.4)

if(NAVI_ENABLE_SYNTAX_HIGHLIGHTING)
    find_package(KF6SyntaxHighlighting QUIET)
endif()

if (NAVI_ENABLE_DJVU)
    pkg_check_modules(DJVU IMPORTED_TARGET ddjvuapi)
endif()

if(NAVI_ENABLE_FFMPEG)
    pkg_check_modules(FFMPEG IMPORTED_TARGET
        libavformat libavcodec libswscale libavutil)
endif()

if (NAVI_ENABLE_IMAGEMAGICK)
    find_package(ImageMagick COMPONENTS Magick++ REQUIRED)
    pkg_check_modules(IMAGEMAGICK IMPORTED_TARGET Magick++)
endif()

if (NAVI_ENABLE_LIBARCHIVE)
    find_package(LibArchive REQUIRED)
    pkg_check_modules(LIBARCHIVE IMPORTED_TARGET libarchive)
endif()

if (NAVI_ENABLE_MUPDF)
    pkg_check_modules(MUPDF IMPORTED_TARGET mupdf)
    # RAR/7z comic books (cbr, cb7): MuPDF is usually built without
    # libarchive, so they are unpacked here and handed over as a zip.
    pkg_check_modules(LIBARCHIVE IMPORTED_TARGET libarchive)
endif()


add_executable(${PROJECT_NAME}
    src/main.cpp
    src/Navi.cpp
    src/FileOps.cpp
    src/Job.cpp
    src/JobModel.cpp
    src/JobList.cpp
    src/Model.cpp
    src/KeyHandler.cpp
    src/TableView.cpp
    src/View.cpp
    src/PathBar.cpp
    src/PathCompleter.cpp
    src/PreviewPanel.cpp
    src/SearchBar.cpp
    src/ImageWidget.cpp
    src/StatusBar.cpp
    src/TabWidget.cpp
    src/MarkList.cpp
    src/CommandBar.cpp
    src/PropertiesDialog.cpp
    src/DeviceList.cpp
    src/DeviceModel.cpp
    src/Lua.cpp
    src/EventBus.cpp
    src/BookmarkManager.cpp
    src/BookmarkList.cpp

    include/TableView.hpp
    include/View.hpp
    include/Model.hpp
    include/KeyHandler.hpp
    include/Navi.hpp
    include/FileOps.hpp
    include/Job.hpp
    include/JobModel.hpp
    include/JobList.hpp
    include/OpError.hpp
    include/PathBar.hpp
    include/PathCompleter.hpp
    include/DirList.hpp
    include/PreviewPanel.hpp
    include/SearchBar.hpp
    include/ImageWidget.hpp
    include/StatusBar.hpp
    include/TabWidget.hpp
    include/MarkList.hpp
    include/CommandBar.hpp
    include/VideoThumbnailer.hpp
    include/PropertiesDialog.hpp
    include/DeviceList.hpp
    include/DeviceModel.hpp
    include/EventBus.hpp
    include/BookmarkManager.hpp
    include/BookmarkList.hpp
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    PROJECT_NAME="${PROJECT_NAME}"
    PROJECT_VERSION="${PROJECT_VERSION}"
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::DBus
    PkgConfig::LUA
)

if(FFMPEG_FOUND)
    message(STATUS "FFmpeg found: video thumbnails enabled")
    target_sources(navi PRIVATE src/VideoThumbnailer.cpp)
    target_link_libraries(navi PRIVATE PkgConfig::FFMPEG)
    target_compile_definitions(navi PRIVATE NAVI_HAS_FFMPEG)
endif()

if (IMAGEMAGICK_FOUND)
    message(STATUS "ImageMagick found: image thumbnails with ImageMagick enabled")
    target_sources(navi PRIVATE src/ImageThumbnailer.cpp)
    target_link_libraries(navi PRIVATE PkgConfig::IMAGEMAGICK)
    target_compile_definitions(navi PRIVATE NAVI_HAS_IMAGEMAGICK)
endif()

if (MUPDF_FOUND)
    message(STATUS "MuPDF found: document thumbnails enabled")
    target_sources(navi PRIVATE src/MuPDFThumbnailer.cpp)
    target_link_libraries(navi PRIVATE PkgConfig::MUPDF)
    target_compile_definitions(navi PRIVATE NAVI_HAS_MUPDF)
    if (LIBARCHIVE_FOUND)
        target_link_libraries(navi PRIVATE PkgConfig::LIBARCHIVE)
        target_compile_definitions(navi PRIVATE HAVE_LIBARCHIVE)
    endif()
endif()

if(KF6SyntaxHighlighting_FOUND)
    message(STATUS "KSyntaxHighlighting found: text preview highlighting enabled")
    target_link_libraries(navi PRIVATE KF6::SyntaxHighlighting)
    target_compile_definitions(navi PRIVATE NAVI_HAS_SYNTAX_HIGHLIGHTING)
endif()

if (DJVU_FOUND)
    message(STATUS "DjVuLibre found: DjVu document thumbnails enabled")
    target_sources(navi PRIVATE src/DjVuThumbnailer.cpp)
    target_link_libraries(navi PRIVATE PkgConfig::DJVU)
    target_compile_definitions(navi PRIVATE NAVI_HAS_DJVU)
endif()

if (NAVI_ENABLE_LIBARCHIVE AND LIBARCHIVE_FOUND)
    message(STATUS "libarchive found: archive preview support enabled")
    target_link_libraries(navi PRIVATE PkgConfig::LIBARCHIVE)
    target_compile_definitions(navi PRIVATE NAVI_HAS_LIBARCHIVE)
endif()

install(TARGETS ${PROJECT_NAME}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# LuaLS stubs, for pointing an editor's `workspace.library` at.
install(FILES lua/navi.lua
    DESTINATION ${CMAKE_INSTALL_DATADIR}/${PROJECT_NAME}/lua
)
