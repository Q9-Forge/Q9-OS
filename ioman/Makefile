#--------------------------------------------------------------------------------------------------
# File:         Makefile
#
# Description:  Builds the Q9 I/O manager: host regression tests (make test) and the 68k system
#               module "ioman" with the Q9 C toolchain (make module, needs Q9_SDK).
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
#---------+-----+--------------------------------------------------------------------------+------

CC     ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -pedantic -O2

# Q9 toolchain: set Q9_SDK to the SDK directory, e.g.
#   make module Q9_SDK=/Volumes/SSD1TB/projects/Q9-Forge/Q9-SDK
Q9_SDK       ?=
Q9_TOOLS_DIR ?= $(Q9_SDK)/macOS/ARM64/CMDS
Q9_QCPP      ?= $(Q9_TOOLS_DIR)/qcpp
Q9_QCIR      ?= $(Q9_TOOLS_DIR)/qcir
Q9_QIR68K    ?= $(Q9_TOOLS_DIR)/qir68k
Q9_QR68K     ?= $(Q9_TOOLS_DIR)/qr68k
Q9_QL68K     ?= $(Q9_TOOLS_DIR)/ql68k
Q9_RFLAGS    ?=

INCLUDES   := -Iioman_common -Iioman_68k
HEADERS    := ioman_common/q9ioman.h ioman_common/q9ioman_system.h ioman_68k/q9ioman_68k.h
HOST_SRC   := ioman_common/q9ioman.c ioman_common/q9ioman_system.c ioman_68k/q9ioman_68k.c
TARGET_SRC := $(HOST_SRC) ioman_68k/q9ioman_68k_target.c
TARGET_ROF := build/q9ioman_68k_entry.r $(patsubst %.c,build/%.r,$(notdir $(TARGET_SRC)))

vpath %.c ioman_common ioman_68k

.PHONY: all test module check-q9-tools clean
.SECONDARY:

all: test

build/test_q9ioman: $(HOST_SRC) tests/test_q9ioman.c $(HEADERS)
	mkdir -p build
	$(CC) $(CFLAGS) $(INCLUDES) $(HOST_SRC) tests/test_q9ioman.c -o $@

test: build/test_q9ioman
	./build/test_q9ioman

check-q9-tools:
	@test -n "$(Q9_SDK)" || { echo "Set Q9_SDK to the Q9 SDK directory"; exit 1; }
	@for t in "$(Q9_QCPP)" "$(Q9_QCIR)" "$(Q9_QIR68K)" "$(Q9_QR68K)" "$(Q9_QL68K)"; do \
	    test -x "$$t" || { echo "Missing Q9 tool: $$t"; exit 1; }; done

module: build/ioman

build/%.i: %.c $(HEADERS) | check-q9-tools
	mkdir -p build
	$(Q9_QCPP) $(INCLUDES) $< $@

build/%.ir: build/%.i
	$(Q9_QCIR) @$< > $@

build/%.s68k: build/%.ir
	$(Q9_QIR68K) $< $@ -os9 -part

build/%.r: build/%.s68k
	$(Q9_QR68K) $(Q9_RFLAGS) $< $@

build/q9ioman_68k_entry.r: ioman_68k/q9ioman_68k_entry.a | check-q9-tools
	mkdir -p build
	$(Q9_QR68K) $(Q9_RFLAGS) $< $@

build/ioman: $(TARGET_ROF)
	$(Q9_QL68K) $(TARGET_ROF) -O=$@ -n=ioman

clean:
	rm -rf build
