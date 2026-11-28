cmake_minimum_required(VERSION 3.20)
project(Vicarius VERSION 2.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

# Build SDL3 statically and strip unused subsystems for a tiny, fast binary.
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
set(SDL_VIDEO OFF CACHE BOOL "" FORCE)
set(SDL_RENDER OFF CACHE BOOL "" FORCE)
set(SDL_GPU OFF CACHE BOOL "" FORCE)
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.20
    GIT_SHALLOW TRUE
)

FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.8
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(SDL3 imgui)

add_library(imgui_dx11 STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp
)

target_include_directories(imgui_dx11 PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)

target_compile_definitions(imgui_dx11 PUBLIC
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00
)

add_executable(Vicarius WIN32
    src/main.cpp
    src/battery_tracker.cpp
    src/battery_tracker.h
    src/config.cpp
    src/config.h
    src/gui_window.cpp
    src/gui_window.h
    src/manga_osk.cpp
    src/manga_osk.h
    src/manga_ui.cpp
    src/manga_ui.h
    src/input_handler.cpp
    src/input_handler.h
    src/tray_icon.cpp
    src/tray_icon.h
    src/win_utils.cpp
    src/win_utils.h
    src/app.rc
    src/resource.h
)

set_source_files_properties(src/app.rc PROPERTIES
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/Agdasima-Regular.ttf;${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/Agdasima-Bold.ttf"
)

target_include_directories(Vicarius PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(Vicarius PRIVATE
    SDL3::SDL3
    imgui_dx11
    user32
    shell32
    ole32
    uuid
    advapi32
    winmm
    d3d11
    dxgi
    d3dcompiler
    dwmapi
    setupapi
)

target_compile_definitions(Vicarius PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    UNICODE
    _UNICODE
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00
)

if(MINGW)
    target_link_options(Vicarius PRIVATE -static -static-libgcc -static-libstdc++ $<$<CONFIG:Release>:-s>)
endif()

if(MSVC)
    target_compile_options(Vicarius PRIVATE /W4 $<$<CONFIG:Release>:/O2>)
else()
    target_compile_options(Vicarius PRIVATE -Wall -Wextra -Wpedantic $<$<CONFIG:Release>:-O2>)
endif()
