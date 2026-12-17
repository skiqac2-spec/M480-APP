# gpSP (libretro) + M480 expanded-ROM mapper + small JNI frontend.
# The gpSP source is fetched by ../../../../fetch_core.sh into ./gpsp
cmake_minimum_required(VERSION 3.18)
project(m480emu C CXX ASM)

set(G ${CMAKE_CURRENT_SOURCE_DIR}/gpsp)
if(NOT EXISTS ${G}/.m480_patched)
  message(FATAL_ERROR "gpSP source missing: run M480EmuAndroid/fetch_core.sh first")
endif()
set(LC ${G}/libretro/libretro-common)

set(SRC
  ${G}/main.c ${G}/gba_memory.c ${G}/savestate.c ${G}/input.c ${G}/sound.c ${G}/cheats.c
  ${G}/memmap.c ${G}/serial.c ${G}/gbp.c ${G}/rfu.c ${G}/serial_proto.c ${G}/libretro/libretro.c
  ${G}/gba_cc_lut.c ${G}/video.cc ${G}/cpu.cc ${G}/bios_data.S
  ${LC}/compat/compat_posix_string.c ${LC}/compat/compat_strl.c ${LC}/compat/fopen_utf8.c
  ${LC}/encodings/encoding_utf.c ${LC}/file/file_path.c ${LC}/file/file_path_io.c
  ${LC}/streams/file_stream.c ${LC}/string/stdstring.c ${LC}/time/rtime.c
  ${LC}/vfs/vfs_implementation.c
  frontend.c jni_bridge.c)

set(DEFS -DINLINE=inline -D__LIBRETRO__ -DFRONTEND_SUPPORTS_RGB565)
if(ANDROID_ABI STREQUAL "arm64-v8a")
  list(APPEND SRC ${G}/cpu_threaded.c ${G}/arm/arm64_stub.S)
  list(APPEND DEFS -DARM64_ARCH -DHAVE_DYNAREC -DMMAP_JIT_CACHE)
elseif(ANDROID_ABI STREQUAL "armeabi-v7a")
  list(APPEND SRC ${G}/cpu_threaded.c ${G}/arm/arm_stub.S)
  list(APPEND DEFS -DARM_ARCH -DHAVE_DYNAREC -DMMAP_JIT_CACHE)
elseif(ANDROID_ABI STREQUAL "x86_64" OR ANDROID_ABI STREQUAL "x86")
  list(APPEND SRC ${G}/cpu_threaded.c ${G}/x86/x86_stub.S)
  list(APPEND DEFS -DHAVE_DYNAREC -DMMAP_JIT_CACHE)
endif()

add_library(m480emu SHARED ${SRC})
target_compile_definitions(m480emu PRIVATE ${DEFS})
target_include_directories(m480emu PRIVATE ${G} ${G}/libretro ${LC}/include ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(m480emu PRIVATE -O2 -w -fno-strict-aliasing
  $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>)
if(ANDROID_ABI STREQUAL "armeabi-v7a")
  target_compile_options(m480emu PRIVATE -marm)
endif()
# bios_data.S includes bios/open_gba_bios.bin relative to the gpSP root
set_source_files_properties(${G}/bios_data.S PROPERTIES COMPILE_OPTIONS "-I${G};-Wa,-I${G}")
target_link_libraries(m480emu log)
target_link_options(m480emu PRIVATE -Wl,-z,max-page-size=16384)
