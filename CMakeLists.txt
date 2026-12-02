cmake_minimum_required(VERSION 3.20)
project(MapDrawer VERSION 1.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_compile_definitions(NOMINMAX UNICODE _UNICODE)

if(MSVC)
    # Static CRT (/MT) for zero runtime dependencies, optimize for size (/O1 /Os)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_library(mapdrawer_core STATIC
    src/font.cpp
    src/layout.cpp
    src/config.cpp
    src/dota_window.cpp
    src/hook_input.cpp
    src/input_engine.cpp
    src/emoji.cpp
)
target_include_directories(mapdrawer_core PUBLIC src)
target_link_libraries(mapdrawer_core PUBLIC user32 gdi32 winmm)

add_executable(MapDrawer WIN32
    src/main.cpp
    src/app.cpp
    src/overlay_windows.cpp
    src/emoji_icons.cpp
    resources/app.rc
)
target_link_libraries(MapDrawer PRIVATE mapdrawer_core shell32 gdiplus d2d1 dwrite windowscodecs ole32)

if(MSVC)
    target_compile_options(mapdrawer_core PRIVATE /W4 /WX /utf-8 /EHsc $<$<CONFIG:Release>:/O1 /Os /GL>)
    target_compile_options(MapDrawer PRIVATE /W4 /WX /utf-8 /EHsc $<$<CONFIG:Release>:/O1 /Os /GL>)
    target_link_options(MapDrawer PRIVATE /MANIFEST:NO $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>)
endif()

enable_testing()
add_executable(mapdrawer_tests
    tests/unit_tests.cpp
    src/overlay_windows.cpp
    src/emoji_icons.cpp
)
target_link_libraries(mapdrawer_tests PRIVATE mapdrawer_core gdiplus d2d1 dwrite windowscodecs ole32)
if(MSVC)
    target_compile_options(mapdrawer_tests PRIVATE /W4 /WX /utf-8 /EHsc)
endif()
add_test(NAME unit_tests COMMAND mapdrawer_tests)

option(BUILD_SAMPLING_LAB "Build standalone MapDrawerSamplingLab research executable and tests" ON)
if(BUILD_SAMPLING_LAB)
    add_subdirectory(research/sampling_lab)
endif()
