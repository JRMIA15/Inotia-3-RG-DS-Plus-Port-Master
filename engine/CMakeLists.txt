cmake_minimum_required(VERSION 3.16)
project(inotia3_rgds LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BUILD_SDL_APP "Build SDL2 RG DS Plus dual-screen binary" ON)
option(BUILD_HLE_TEST "Build headless C++ HLE verification test" OFF)

add_library(inotia3_hle_core STATIC
    src/lzma_com2us.cpp
    src/asset_formats.cpp
    src/game_database.cpp
    src/hle_arm_cpu.cpp
    src/hle_elf_loader.cpp
    src/hle_libc.cpp
    src/hle_gles1.cpp
    src/hle_jni.cpp
    src/hle_native_accel.cpp
    src/hle_game_hooks.cpp
    src/hle_runtime.cpp
)

target_include_directories(inotia3_hle_core PUBLIC src)
if(CMAKE_CROSSCOMPILING AND EXISTS "/usr/lib/aarch64-linux-gnu/libz.a")
    set(INOTIA_ZLIB_LIB "/usr/lib/aarch64-linux-gnu/libz.a")
elseif(EXISTS "/usr/lib/x86_64-linux-gnu/libz.so.1")
    set(INOTIA_ZLIB_LIB "/usr/lib/x86_64-linux-gnu/libz.so.1")
else()
    find_package(ZLIB REQUIRED)
    set(INOTIA_ZLIB_LIB ZLIB::ZLIB)
endif()
target_link_libraries(inotia3_hle_core PUBLIC ${INOTIA_ZLIB_LIB})
target_compile_options(inotia3_hle_core PRIVATE
    -O3
    -fomit-frame-pointer
    -Wall
    -Wextra
    -Wno-unused-parameter
)
if(CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|ARM64")
    target_compile_options(inotia3_hle_core PRIVATE -mcpu=cortex-a55 -flto=auto)
endif()

if(BUILD_SDL_APP)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SDL2 REQUIRED sdl2)
    pkg_check_modules(SDL2_MIXER REQUIRED SDL2_mixer)

    add_executable(inotia3_rgds
        src/main.cpp
        src/tile_renderer.cpp
        src/audio_manager.cpp
        src/bitmap_text.cpp
        src/ui_assets.cpp
        src/party_system.cpp
        src/hud_bottom.cpp
        src/dual_screen.cpp
        src/input_rgds.cpp
    )

    target_include_directories(inotia3_rgds PRIVATE
        src
        ${SDL2_INCLUDE_DIRS}
        ${SDL2_MIXER_INCLUDE_DIRS}
    )

    target_link_libraries(inotia3_rgds PRIVATE
        inotia3_hle_core
        ${SDL2_LIBRARIES}
        ${SDL2_MIXER_LIBRARIES}
    )

    target_link_options(inotia3_rgds PRIVATE
        -static-libstdc++
        -static-libgcc
    )

    target_compile_options(inotia3_rgds PRIVATE
        -O3
        -fomit-frame-pointer
        -Wall
        -Wextra
        -Wno-unused-parameter
    )
    if(CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|ARM64")
        target_compile_options(inotia3_rgds PRIVATE -mcpu=cortex-a55 -flto=auto)
        target_link_options(inotia3_rgds PRIVATE -mcpu=cortex-a55 -flto=auto)
    endif()
endif()

if(BUILD_HLE_TEST)
    add_executable(inotia3_hle_test
        tests/hle_smoke_test.cpp
        src/party_system.cpp
    )
    target_link_libraries(inotia3_hle_test PRIVATE inotia3_hle_core)
    target_compile_options(inotia3_hle_test PRIVATE -O3 -fomit-frame-pointer -Wall -Wextra -Wno-unused-parameter)

    if(NOT CMAKE_CROSSCOMPILING AND EXISTS "/usr/include/SDL2/SDL.h" AND EXISTS "/usr/lib/x86_64-linux-gnu/libz.so.1")
        add_executable(inotia3_ui_preview
            tests/ui_preview_test.cpp
            tests/sdl_sw_shim.cpp
            src/bitmap_text.cpp
            src/hud_bottom.cpp
            src/party_system.cpp
            src/tile_renderer.cpp
            src/ui_assets.cpp
        )
        target_include_directories(inotia3_ui_preview BEFORE PRIVATE tests/shim_inc src)
        target_link_libraries(inotia3_ui_preview PRIVATE inotia3_hle_core)
        target_compile_options(inotia3_ui_preview PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter)
    endif()
endif()
