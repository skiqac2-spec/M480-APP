# gpSP 인터프리터 빌드용 소스 목록과 정의 (HAVE_DYNAREC 없음 = JIT 없음)
# GPSP 변수에 gpSP 소스 폴더를 넣고 include 한다.
GPSP_COMM := $(GPSP)/libretro/libretro-common

GPSP_C := main.c gba_memory.c savestate.c input.c sound.c cheats.c memmap.c \
          serial.c gbp.c rfu.c serial_proto.c libretro/libretro.c gba_cc_lut.c
GPSP_COMM_C := compat/compat_posix_string.c compat/compat_strl.c compat/fopen_utf8.c \
          encodings/encoding_utf.c file/file_path.c file/file_path_io.c \
          streams/file_stream.c string/stdstring.c time/rtime.c vfs/vfs_implementation.c
GPSP_CC := video.cc cpu.cc
GPSP_ASM := bios_data.S

GPSP_SRCS := $(addprefix $(GPSP)/,$(GPSP_C) $(GPSP_CC) $(GPSP_ASM)) \
             $(addprefix $(GPSP_COMM)/,$(GPSP_COMM_C))

GPSP_DEFS := -DHAVE_STRINGS_H -DHAVE_STDINT_H -DHAVE_INTTYPES_H -D__LIBRETRO__ \
             -DINLINE=inline -DFRONTEND_SUPPORTS_RGB565 -DNDEBUG
GPSP_INC  := -I$(GPSP) -I$(GPSP)/libretro -I$(GPSP_COMM)/include
