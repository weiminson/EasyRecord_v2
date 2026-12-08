cmake_minimum_required(VERSION 3.21)
project(EasyRecord VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

qt_standard_project_setup()

qt_add_executable(EasyRecord WIN32
    src/main.cpp
    src/app.rc
    src/Theme.cpp
    src/Config.cpp
    src/Capture.cpp
    src/FrameStore.cpp
    src/AudioCapture.cpp
    src/Media.cpp
    src/Hotkeys.cpp
    src/Shortcut.cpp
    src/TimelineWidget.cpp
    src/ProgressDialog.cpp
    src/OverlayWindow.cpp
    src/PlayWindow.cpp
    src/SettingsDialog.cpp
    src/MainWindow.cpp
    src/Theme.h
    src/Config.h
    src/Capture.h
    src/AudioCapture.h
    src/Media.h
    src/Hotkeys.h
    src/Shortcut.h
    src/TimelineWidget.h
    src/ProgressDialog.h
    src/OverlayWindow.h
    src/PlayWindow.h
    src/SettingsDialog.h
    src/MainWindow.h
    src/Types.h
    src/Util.h
)

qt_add_resources(EasyRecord "branding"
    PREFIX "/"
    BASE "assets"
    FILES assets/easyrecord-icon.png
)

target_include_directories(EasyRecord PRIVATE src)

target_link_libraries(EasyRecord PRIVATE
    Qt6::Widgets
    d3d11
    dxgi
    gdi32
    user32
    shell32
    ole32
    uuid
)

target_compile_definitions(EasyRecord PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
)

if(MSVC)
    target_compile_options(EasyRecord PRIVATE /MP /W3 /utf-8)
endif()

find_program(WINDEPLOYQT_EXE windeployqt
    HINTS "${Qt6_DIR}/../../../bin" "${Qt6_DIR}/../../../../bin")
if(WINDEPLOYQT_EXE)
    add_custom_command(TARGET EasyRecord POST_BUILD
        COMMAND "${WINDEPLOYQT_EXE}" --no-translations "$<TARGET_FILE:EasyRecord>"
        COMMENT "Deploying Qt runtime next to EasyRecord.exe")
endif()

set(EASYRECORD_FFMPEG_DIR "${CMAKE_SOURCE_DIR}/third_party/ffmpeg")
if(EXISTS "${EASYRECORD_FFMPEG_DIR}/ffmpeg.exe" AND EXISTS "${EASYRECORD_FFMPEG_DIR}/ffprobe.exe")
    add_custom_command(TARGET EasyRecord POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${EASYRECORD_FFMPEG_DIR}/ffmpeg.exe"
            "${EASYRECORD_FFMPEG_DIR}/ffprobe.exe"
            "$<TARGET_FILE_DIR:EasyRecord>"
        COMMENT "Copying FFmpeg next to EasyRecord.exe")
endif()
