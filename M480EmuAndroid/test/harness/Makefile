# Builds the core-only test harness.
#   make ARCH=x86_64              native (x86 dynarec)
#   make ARCH=arm64               aarch64-linux-gnu, run with qemu-aarch64 (arm64 dynarec, same as phones)
# CORE_DIR = gpSP source with the M480 patch (see ../../fetch_core.sh)
ARCH ?= x86_64
CORE_DIR ?= ../../app/src/main/cpp/gpsp
FE_DIR := ../../app/src/main/cpp
OUT := out-$(ARCH)

ifeq ($(ARCH),arm64)
  CC := aarch64-linux-gnu-gcc
  CXX := aarch64-linux-gnu-g++
  CPU_ARCH := arm64
  ARCHFLAGS := -DARM64_ARCH
else
  CC := gcc
  CXX := g++
  CPU_ARCH := x86_32
  ARCHFLAGS :=
endif
HAVE_DYNAREC := 1
include $(CORE_DIR)/Makefile.common

FLAGS := -O2 -g -DINLINE=inline -D__LIBRETRO__ -DFRONTEND_SUPPORTS_RGB565 -DHAVE_DYNAREC -DMMAP_JIT_CACHE \
         $(ARCHFLAGS) $(INCFLAGS) -I$(FE_DIR) -w
SRCS := $(SOURCES_C) $(SOURCES_ASM) $(SOURCES_CC) $(FE_DIR)/frontend.c harness.c
OBJS := $(patsubst %,$(OUT)/%.o,$(notdir $(SRCS)))
vpath %.c $(sort $(dir $(SRCS)))
vpath %.cc $(sort $(dir $(SRCS)))
vpath %.S $(sort $(dir $(SRCS)))

$(OUT)/harness: $(OBJS)
	$(CXX) -static -o $@ $^ -lm -lpthread
$(OUT)/%.c.o: %.c | $(OUT)
	$(CC) $(FLAGS) -c $< -o $@
$(OUT)/%.cc.o: %.cc | $(OUT)
	$(CXX) $(FLAGS) -fno-exceptions -fno-rtti -c $< -o $@
$(OUT)/%.S.o: %.S | $(OUT)
	$(CC) $(FLAGS) -c $< -o $@
$(OUT):
	mkdir -p $@
clean:
	rm -rf out-*
