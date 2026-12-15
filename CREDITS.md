# Credits & Legal Attributions

## Original Game Intellectual Property
- **The Chronicles of Inotia 3: Children of Carnia** — Copyright © **Com2uS Corp.**
- All game trademarks, characters, story, artwork, sprites, maps, sound effects, music, and proprietary Android binaries/assets (`libgame.so`, `.dat`, `.ogg`, `.png`, `.fnt`) remain the sole intellectual property of Com2uS Corp.
- This repository does **not** distribute any copyrighted Com2uS files. Users must legally own the game and supply their own extracted files.

---

## RG DS Plus Port & Cleanroom HLE Runtime
- **Author / Maintainer:** JRMIA15
- **Scope:** Cleanroom ARMv5/Thumb CPU interpreter, OpenGL ES 1.1 software rasterizer, Android JNI/libc HLE bridge, native Anbernic RG DS Plus dual-screen Linux DRM/KMS & evdev backend, dual-screen Command/Pause/Cutscene UI, and PortMaster packaging.

---

## Open-Source Libraries & Ecosystem
This project builds on and targets the following open-source software and community platforms:

- **SDL2 (Simple DirectMedia Layer)** — zlib License (`https://www.libsdl.org/`)
- **SDL2_mixer** — zlib License (`https://github.com/libsdl-org/SDL_mixer`)
- **zlib** — Jean-loup Gailly & Mark Adler, zlib License (`https://zlib.net/`)
- **Linux Kernel DRM/KMS & evdev** — GPL-2.0 with Linux-syscall-note
- **PortMaster** — Handheld Linux port management framework & community (`https://portmaster.games/`)
- **BananaOS** — Custom firmware for the Anbernic RG DS Plus
- **CMake**, **GCC (`aarch64-linux-gnu-g++`)**, **GNU Binutils**, and **Debian Bookworm** cross-compilation toolchain

---

## Cleanroom & Interoperability Statement
The HLE runtime in `engine/` was written independently in C++17 to provide hardware/OS compatibility and preservation on AArch64 Linux handhelds (Anbernic RG DS Plus / BananaOS) using user-supplied, legally obtained game files. No decompiled proprietary source code or copyrighted assets are included in this repository.
