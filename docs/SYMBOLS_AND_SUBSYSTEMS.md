# `libgame.so` Symbols & Subsystems Analysis

- **Binary:** `apktool/lib/armeabi/libgame.so` (1.359.908 bytes)
- **Architecture:** ELF32, ARM (`EM_ARM = 40`), soft-float EABI (`armeabi`)
- **Total `.dynsym` entries:** 7896 (182 imports, 5962 exported functions, 1751 exported objects)
- **Dynamic dependencies (`DT_NEEDED`):** `libGLESv1_CM.so`, `libdl.so`, `liblog.so`, `libstdc++.so`, `libm.so`, `libc.so`

## 1. Imported Native Symbols (182)

| Category | Count | Symbols |
|---|---:|---|
| `GLESv1_CM` | 58 | `glActiveTexture`, `glClientActiveTexture`, `glDepthMask`, `glStencilMask`, `glDisable`, `glEnable`, `glBlendFunc`, `glShadeModel`, `glEnableClientState`, `glDisableClientState`, `glTexCoordPointer`, `glVertexPointer`, `glColorPointer`, `glTexEnvx`, `glGenTextures`, `glBindTexture`, `glTexParameteri`, `glTexImage2D`, `glMatrixMode`, `glLoadIdentity`, `glColor4x`, `glDrawArrays`, `glViewport`, `glOrthox`, `glTranslatex`, `glScalex`, `glRotatex`, `glTexSubImage2D`, `glDeleteTextures`, `glAlphaFunc`, `glClear`, `glClearColor`, `glClearColorx`, `glCompressedTexImage2D`, `glCopyTexImage2D`, `glCopyTexSubImage2D`, `glDrawElements`, `glFinish`, `glFrustumx`, `glGetError`, `glGetFixedv`, `glGetIntegerv`, `glGetPointerv`, `glIsEnabled`, `glLightxv`, `glLineWidthx`, `glLoadMatrixf`, `glLoadMatrixx`, `glMultMatrixx`, `glNormalPointer`, `glPointSizex`, `glPopMatrix`, `glPushMatrix`, `glScissor`, `glTexEnvf`, `glTexEnvxv`, `glTexParameterf`, `glTexParameterx` |
| `pthread` | 23 | `pthread_mutex_destroy`, `pthread_mutex_lock`, `pthread_mutex_unlock`, `pthread_mutex_init`, `pthread_setspecific`, `pthread_getspecific`, `pthread_key_create`, `pthread_key_delete`, `pthread_create`, `pthread_self`, `pthread_detach`, `pthread_exit`, `pthread_mutex_trylock`, `pthread_mutexattr_init`, `pthread_mutexattr_settype`, `pthread_mutexattr_destroy`, `pthread_cond_signal`, `pthread_cond_destroy`, `pthread_cond_init`, `pthread_equal`, `pthread_join`, `pthread_cond_timedwait`, `pthread_cond_wait` |
| `posix_fs` | 25 | `fwrite`, `fopen`, `fclose`, `fgetc`, `dup`, `fgets`, `remove`, `lseek`, `write`, `read`, `statfs`, `open`, `close`, `stat`, `opendir`, `readdir`, `closedir`, `mkdir`, `rename`, `unlink`, `lstat`, `fsync`, `feof`, `fstat`, `fread` |
| `posix_net` | 11 | `inet_ntoa`, `inet_addr`, `getaddrinfo`, `freeaddrinfo`, `select`, `getsockopt`, `recvfrom`, `send`, `socket`, `fcntl`, `connect` |
| `libdl` | 3 | `dlopen`, `dlsym`, `dlclose` |
| `liblog` | 1 | `__android_log_write` |
| `libm` | 4 | `sin`, `cos`, `__isinf`, `pow` |
| `libc_cxx_other` | 57 | `__cxa_finalize`, `__cxa_atexit`, `strlen`, `memset`, `__stack_chk_fail`, `__stack_chk_guard`, `strcpy`, `atoll`, `memcpy`, `strcat`, `malloc`, `free`, `strcmp`, `atoi`, `strncpy`, `strtok`, `strstr`, `strncat`, `memcmp`, `memmove`, `__aeabi_atexit`, `lrand48`, `sprintf`, `snprintf`, `qsort`, `vsnprintf`, `time`, `__errno`, `strtoll`, `__sF`, `strerror`, `strchr`, `strtod`, `abort`, `realloc`, `munmap`, `mmap`, `__assert2`, `fprintf`, `raise`, `__gnu_Unwind_Find_exidx`, `strdup`, `gettimeofday`, `getpid`, `kill`, `sleep`, `system`, `strrchr`, `strncmp`, `usleep`, `calloc`, `vsprintf`, `__page_size`, `nanosleep`, `srand48`, `longjmp`, `setjmp` |

## 2. Exported Engine & Game Subsystems (Top 60 of 431)

| Prefix / Namespace | Functions | Code Size |
|---|---:|---:|
| `(no_prefix)` | 667 | 105.508 B |
| `CS` | 337 | 19.046 B |
| `CHAR` | 304 | 46.728 B |
| `png` | 233 | 47.670 B |
| `` | 189 | 25.862 B |
| `GAMESTATE` | 183 | 29.366 B |
| `C++:other` | 107 | 7.186 B |
| `TouchUIView` | 95 | 17.128 B |
| `SGL` | 89 | 12.982 B |
| `CHARBOSS` | 83 | 14.756 B |
| `CONTROL2` | 80 | 2.982 B |
| `ITEMSYSTEM` | 75 | 9.644 B |
| `GRP` | 71 | 8.000 B |
| `UI` | 70 | 10.178 B |
| `STATEMAINMENU` | 67 | 2.028 B |
| `json` | 62 | 4.038 B |
| `GRPX` | 61 | 2.278 B |
| `SAVE` | 60 | 7.706 B |
| `MAP` | 57 | 10.098 B |
| `CSOGL` | 56 | 7.266 B |
| `CSFB` | 55 | 6.178 B |
| `CONTROL` | 51 | 1.658 B |
| `STATE` | 51 | 5.900 B |
| `MEM` | 50 | 1.324 B |
| `NW` | 48 | 5.520 B |
| `GAME` | 43 | 1.998 B |
| `QUESTSYSTEM` | 42 | 8.424 B |
| `Config` | 41 | 1.808 B |
| `UTIL` | 41 | 2.942 B |
| `JNI_Java` | 40 | 7.850 B |
| `CHARSYSTEM` | 39 | 5.890 B |
| `SNASYS` | 38 | 3.872 B |
| `VP` | 38 | 4.040 B |
| `PARTY` | 36 | 2.692 B |
| `NET` | 35 | 730 B |
| `GameMenu` | 34 | 4.650 B |
| `INVEN` | 32 | 3.936 B |
| `ITEM` | 32 | 3.868 B |
| `MAINMENU` | 31 | 2.016 B |
| `EVTSYSTEM` | 30 | 9.356 B |
| `SOUNDSYSTEM` | 30 | 1.512 B |
| `APPINFO` | 28 | 966 B |
| `SystemMenu` | 28 | 4.600 B |
| `MIXSYSTEM` | 27 | 3.418 B |
| `SystemMenuAdventureShop` | 26 | 4.172 B |
| `C++:File` | 25 | 2.100 B |
| `PLAYER` | 24 | 1.766 B |
| `MERCENARYSYSTEM` | 22 | 2.590 B |
| `EXCELDATA` | 21 | 4.514 B |
| `TEXTINPUTSYSTEM` | 21 | 1.092 B |
| `MAPSYSTEM` | 21 | 1.384 B |
| `C++:SecureVariable` | 21 | 1.694 B |
| `EFFECTSYSTEM` | 20 | 1.086 B |
| `AUTH` | 20 | 1.980 B |
| `C++:ResourceManager` | 20 | 2.596 B |
| `Flurry` | 19 | 38 B |
| `MAPITEMSYSTEM` | 19 | 2.384 B |
| `FILE` | 19 | 360 B |
| `Credit` | 19 | 1.194 B |
| `NM` | 18 | 1.106 B |

## 3. Key Graphics & Engine Entry Points

- **OpenGL ES 1.1 Renderer:** `CSOGL_*` (56 funcs) + `GRP_*` (71 funcs) + `GRPX_*` (61 funcs)
- **LZMA1 Decompression:** `LZMA_GetDecodeSize`, `LZMA_DecodeEx`, `LzmaDecodeProperties`, `LzmaDecode`, `LZMA_Compression_Decode`
- **Map & World:** `MAP_*` (57 funcs) + `MAPSYSTEM_*` (21 funcs)
- **Database / Tables:** `EXCELDATA_*` (21 funcs)
- **Audio:** `SOUNDSYSTEM_*` (30 funcs)
- **Gameplay:** `GAMESTATE_*` (183), `CHAR_*` (304), `CHARBOSS_*` (83), `ITEMSYSTEM_*` (75), `QUESTSYSTEM_*` (42), `PARTY_*` (36)

## 4. Asset References Found in `.rodata`

- `review.dat`
- `UI3.png`
- `worldmap.png`
- `worldmap_focus.png`
- `font.fnt`
- `appinfo.dat`
- `envinfo.dat`
- `init.dat`
- `game.dat`
- `i_pack.dat`
- `filetext.dat`
- `memorytext_fr.dat`
- `memorytext_jp.dat`
- `memorytext_zhhant.dat`
- `memorytext_zhhans.dat`
- `memorytext.dat`
- `memorytext_en.dat`
- `langtype.dat`
- `memorytext_e.dat`
- `i_tile.dat`
- `map.dat`
- `i_mapfeature.dat`
- `save%d.dat`
- `.ogg`
- `i_imgfont.dat`
- `Googleplay.png`
- `Default.png`
- `portrait%d.png`
