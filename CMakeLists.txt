cmake_minimum_required(VERSION 3.20)
project(F4NoLoadingScreens LANGUAGES CXX RC)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/W4 /EHsc /permissive- /utf-8)
add_compile_definitions(NOMINMAX)

add_library(F4NoLoadingScreens SHARED src/FrameHold.cpp src/Hook.cpp src/Log.cpp src/Preload.cpp src/main.cpp src/version.rc)
target_link_libraries(F4NoLoadingScreens PRIVATE shell32 ole32)

# Offline check: runs without starting the game. See test/test_hooks.cpp
add_executable(test_hooks test/test_hooks.cpp src/Hook.cpp src/Log.cpp src/Preload.cpp)
target_link_libraries(test_hooks PRIVATE shell32 ole32)
target_include_directories(test_hooks PRIVATE src)

add_executable(test_framehold test/test_framehold.cpp src/FrameHold.cpp)
target_include_directories(test_framehold PRIVATE src)
target_link_libraries(test_framehold PRIVATE d3d11 dxgi user32)

add_executable(test_menuguard test/test_menuguard.cpp)
target_include_directories(test_menuguard PRIVATE src)
