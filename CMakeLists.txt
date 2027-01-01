cmake_minimum_required(VERSION 3.20)
project(F4NoLoadingScreens LANGUAGES CXX RC)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/W4 /EHsc /permissive- /utf-8)
add_compile_definitions(NOMINMAX)

set(PLUGIN_SOURCES src/FrameHold.cpp src/Hook.cpp src/Log.cpp src/Preload.cpp src/main.cpp src/version.rc)
add_library(F4NoLoadingScreens SHARED ${PLUGIN_SOURCES})
target_link_libraries(F4NoLoadingScreens PRIVATE shell32 ole32)

# The same plugin for game version 1.10.163, in its own folder because the file name is the same.
add_library(F4NoLoadingScreens_1_10_163 SHARED ${PLUGIN_SOURCES})
target_compile_definitions(F4NoLoadingScreens_1_10_163 PRIVATE GAME_1_10_163)
target_link_libraries(F4NoLoadingScreens_1_10_163 PRIVATE shell32 ole32)
set_target_properties(F4NoLoadingScreens_1_10_163 PROPERTIES OUTPUT_NAME F4NoLoadingScreens
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/1.10.163 ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/1.10.163
    PDB_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/1.10.163)

# Offline check: runs without starting the game. See test/test_hooks.cpp
foreach(name test_hooks test_hooks_1_10_163)
    add_executable(${name} test/test_hooks.cpp src/Hook.cpp src/Log.cpp src/Preload.cpp)
    target_link_libraries(${name} PRIVATE shell32 ole32)
    target_include_directories(${name} PRIVATE src)
endforeach()
target_compile_definitions(test_hooks_1_10_163 PRIVATE GAME_1_10_163)

add_executable(test_framehold test/test_framehold.cpp src/FrameHold.cpp)
target_include_directories(test_framehold PRIVATE src)
target_link_libraries(test_framehold PRIVATE d3d11 dxgi user32)

add_executable(test_menuguard test/test_menuguard.cpp)
target_include_directories(test_menuguard PRIVATE src)
