# 코어 단독 시험 (리눅스/맥 공용)
#   make GPSP=<gpSP 소스 폴더> check
GPSP ?= $(abspath ../build/gpsp)
include ../core/sources.mk

CC  ?= cc
CXX ?= c++
OPT ?= -O2
CFLAGS   = $(OPT) $(GPSP_DEFS) $(GPSP_INC) -I../src -w
CXXFLAGS = $(CFLAGS) -std=c++11 -fno-rtti -fno-exceptions
OBJDIR = ../build/obj-host

OBJS := $(patsubst $(GPSP)/%,$(OBJDIR)/gpsp/%.o,$(GPSP_SRCS)) $(OBJDIR)/emu_core.o $(OBJDIR)/harness.o

all: harness

harness: $(OBJS)
	$(CXX) -o $@ $(OBJS) -lm -lpthread

$(OBJDIR)/gpsp/%.c.o: $(GPSP)/%.c
	@mkdir -p $(dir $@); $(CC) $(CFLAGS) -c $< -o $@
$(OBJDIR)/gpsp/%.cc.o: $(GPSP)/%.cc
	@mkdir -p $(dir $@); $(CXX) $(CXXFLAGS) -c $< -o $@
$(OBJDIR)/gpsp/%.S.o: $(GPSP)/%.S
	@mkdir -p $(dir $@); cd $(GPSP) && $(CC) $(CFLAGS) -c $< -o $(abspath $@)
$(OBJDIR)/emu_core.o: ../src/emu_core.c ../src/emu_core.h
	@mkdir -p $(dir $@); $(CC) $(CFLAGS) -c $< -o $@
$(OBJDIR)/harness.o: harness.c ../src/emu_core.h
	@mkdir -p $(dir $@); $(CC) $(CFLAGS) -c $< -o $@

roms:
	cd testrom && python3 mkrom.py testrom.bin ../../build/xrom48.gba 48 && \
	  python3 mkrom.py testrom.bin ../../build/xrom32.gba 32

check: harness roms
	./harness ../build/xrom48.gba ../build/xrom32.gba ../build/test-out

clean:
	rm -rf $(OBJDIR) harness
