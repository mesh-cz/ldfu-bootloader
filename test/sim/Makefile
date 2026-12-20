# LDFU simulator: host build of the radio DFU code of this bootloader and of
# the LDFU updater session, run against each other in virtual time.
#
#   make -C test/sim run       build and run every scenario, in both builds
#   make -C test/sim run S=loss    one scenario, with its log
#
# Two programs: ldfu_sim (this bootloader, protocol v2) and ldfu_sim_v1 (the
# frozen transport of release 1.0.1, protocol v1, v1/): the updater must work
# with both.
#
# Needs a host gcc/g++. On 64-bit Linux the binary is linked at fixed low
# addresses (-no-pie): the bootloader code casts pointers to uint32_t.

ROOT    := ../..
CC      ?= gcc
CXX     ?= g++
OUT     ?= build
X       := $(if $(filter Windows_NT,$(OS)),.exe,)
EXE     := $(OUT)/ldfu_sim$(X)
EXE_V1  := $(OUT)/ldfu_sim_v1$(X)

INC := -Istub -I$(ROOT)/src/ldfu -I$(ROOT)/src \
       -I$(ROOT)/lib/sdk11/components/libraries/bootloader_dfu \
       -I$(ROOT)/lib/sdk/components/libraries/crc16

WARN  := -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable \
         -Wno-missing-braces -Wno-maybe-uninitialized
COMMON := -O2 -g $(WARN)
ifneq ($(OS),Windows_NT)
  COMMON += -no-pie -fno-pie
  LDFLAGS += -no-pie
endif

CFLAGS   += $(COMMON) -std=gnu11 -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast $(INC)
CXXFLAGS += $(COMMON) -std=gnu++11 -Wno-sign-compare -Istub -Iupd_stub -Iupdater -I. -I$(ROOT)/src/ldfu

C_SRC   := crc16.c ldfu_sha256.c
CXX_SRC := world.cpp upd_env.cpp scenarios.cpp session.cpp scan.cpp

SHARED := $(patsubst %.c,$(OUT)/%.o,$(C_SRC)) $(patsubst %.cpp,$(OUT)/%.o,$(CXX_SRC))
OBJ    := $(OUT)/bl_unit.o $(SHARED)
OBJ_V1 := $(OUT)/bl_unit_v1.o $(SHARED)

vpath %.c   . $(ROOT)/lib/sdk/components/libraries/crc16 $(ROOT)/src/ldfu
vpath %.cpp . updater

all: $(EXE) $(EXE_V1)

$(OUT):
	mkdir -p $(OUT)

$(OUT)/%.o: %.c | $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/bl_unit_v1.o: bl_unit.c | $(OUT)
	$(CC) $(CFLAGS) -DSIM_BL_V1 -c $< -o $@

$(OUT)/%.o: %.cpp | $(OUT)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(EXE): $(OBJ)
	$(CXX) $(LDFLAGS) $(OBJ) -o $@

$(EXE_V1): $(OBJ_V1)
	$(CXX) $(LDFLAGS) $(OBJ_V1) -o $@

run: $(EXE) $(EXE_V1)
	$(EXE) $(if $(S),-v $(S),)
	$(EXE_V1) $(if $(S),-v $(S),)

clean:
	rm -rf $(OUT)

.PHONY: all run clean
