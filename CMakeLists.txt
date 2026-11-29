cmake_minimum_required(VERSION 3.16)
project(navi VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

option(NAVI_ENABLE_FFMPEG "Video thumbnails via FFmpeg" ON)

include(GNUInstallDirs)

find_package(PkgConfig REQUIRED)
find_package(Qt6 COMPONENTS Core Gui Widgets REQUIRED)

if(NAVI_ENABLE_FFMPEG)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FFMPEG IMPORTED_TARGET
        libavformat libavcodec libswscale libavutil)   # no REQUIRED
endif()


add_executable(${PROJECT_NAME}
    src/main.cpp
    src/Navi.cpp
    src/Model.cpp
    src/KeyHandler.cpp
    src/TableView.cpp
    src/PathBar.cpp
    src/PreviewPanel.cpp
    src/SearchBar.cpp
    src/ImageWidget.cpp
    src/StatusBar.cpp
    src/TabWidget.cpp
    src/MarkList.cpp
    src/CommandBar.cpp
    src/VideoThumbnailer.cpp

    include/TableView.hpp
    include/Model.hpp
    include/KeyHandler.hpp
    include/Navi.hpp
    include/PathBar.hpp
    include/PreviewPanel.hpp
    include/SearchBar.hpp
    include/ImageWidget.hpp
    include/StatusBar.hpp
    include/TabWidget.hpp
    include/MarkList.hpp
    include/CommandBar.hpp
    include/VideoThumbnailer.hpp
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
)

if(FFMPEG_FOUND)
    message(STATUS "FFmpeg found: video thumbnails enabled")
    target_sources(navi PRIVATE src/VideoThumbnailer.cpp)
    target_link_libraries(navi PRIVATE PkgConfig::FFMPEG)
    target_compile_definitions(navi PRIVATE NAVI_HAS_FFMPEG)
endif()

install(TARGETS ${PROJECT_NAME}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
