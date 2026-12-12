# SPDX-License-Identifier: GPL-3.0-only
# Ndless additional permission: ../THIRD_PARTY_NOTICES.md
DEVICE_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
NDLESS_SDK ?= $(shell nspire-tools path)
OUT_DIR ?= $(DEVICE_DIR)../build/device
OUT_DIR := $(abspath $(OUT_DIR))

export PATH := $(NDLESS_SDK)/bin:$(NDLESS_SDK)/toolchain/install/bin:$(PATH)
# Use the installed loader, not make-prg's SDK-source build path.
export _NDLESS_ZEHN_PATH := $(NDLESS_SDK)/tools/zehn_loader

CC := nspire-gcc
CXX := nspire-g++
LD := nspire-ld
GENZEHN := genzehn
MAKE_PRG := make-prg

CPPFLAGS += -I$(DEVICE_DIR)../shared
COMMON_FLAGS := -Os -marm -Wall -Wextra -ffunction-sections -fdata-sections
CFLAGS += $(COMMON_FLAGS) -std=c11
CXXFLAGS += $(COMMON_FLAGS) -std=c++11 -fno-exceptions -fno-rtti -fno-threadsafe-statics
DEVICE_LDFLAGS := -Wl,--gc-sections
ZEHNFLAGS := --name "nRemote II Agent" --author "nRemote II contributors" --240x320-support true --uses-lcd-blit true

OBJECTS := $(OUT_DIR)/agent.o $(OUT_DIR)/launcher.o $(OUT_DIR)/nrp.o $(OUT_DIR)/screen.o
ELF := $(OUT_DIR)/nremoteii_agent.elf
ZEHN := $(OUT_DIR)/nremoteii_agent.zehn
TNS := $(OUT_DIR)/nremoteii_agent.tns

.PHONY: all clean nremoteii_agent.tns
.DELETE_ON_ERROR:
all: $(TNS)
nremoteii_agent.tns: $(TNS)

$(OUT_DIR):
	mkdir -p "$@"

$(OUT_DIR)/%.o: $(DEVICE_DIR)%.cpp | $(OUT_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c "$<" -o "$@"

$(OUT_DIR)/%.o: $(DEVICE_DIR)../shared/%.c | $(OUT_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"

$(ELF): $(OBJECTS)
	$(LD) $(DEVICE_LDFLAGS) $(LDFLAGS) $(OBJECTS) -lz -o "$@"

$(ZEHN): $(ELF)
	$(GENZEHN) --input "$<" --output "$@" $(ZEHNFLAGS)

$(TNS): $(ZEHN)
	$(MAKE_PRG) "$<" "$@"

clean:
	rm -f $(OBJECTS) $(OBJECTS:.o=.d) "$(ELF)" "$(ZEHN)" "$(TNS)"

-include $(OBJECTS:.o=.d)
