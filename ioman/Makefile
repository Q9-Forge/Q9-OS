#--------------------------------------------------------------------------------------------------
# File:         Makefile
#
# Description:  Builds the Q9 I/O manager: host regression tests (make test) and the 68k system
#               module "ioman" with the Q9 C toolchain (make module, needs Q9_SDK).
# Owner:        cla / afoe
# Version:      0.14
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-24| 0.10| Initial version in Q9-OS                                                 | cla
# 26-11-24| 0.11| 68k device layer, device tests, test build, peephole code generation     | cla
# 26-11-26| 0.12| q9ioman_68k_procio.c; link order for a module over 32 KB                 | cla
# 26-11-29| 0.13| Test build: test services linked together after the target code         | cla
# 26-12-06| 0.14| Update qir68k output flag from -os9 to -native                           | gud
# 26-12-12| 0.15| Register convention of Q9-QCC #76; link with -a (far calls into C)      | afoe
#---------+-----+--------------------------------------------------------------------------+------

CC     ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Werror -pedantic -O2

# Q9 toolchain: set Q9_SDK to the SDK directory, e.g.
#   make module Q9_SDK=/path/to/Q9SDK
Q9_SDK       ?=
Q9_TOOLS_DIR ?= $(Q9_SDK)/DEVTOOLS/MACOS_ARM64/BIN
Q9_QCPP      ?= $(Q9_TOOLS_DIR)/qcpp
Q9_QCIR      ?= $(Q9_TOOLS_DIR)/qcir
Q9_QIR68K    ?= $(Q9_TOOLS_DIR)/qir68k
Q9_QR68K     ?= $(Q9_TOOLS_DIR)/qr68k
Q9_QL68K     ?= $(Q9_TOOLS_DIR)/ql68k
Q9_RFLAGS    ?=
# -peephole removes push/pop detours of the code generator and keeps the module small enough
# for 16-bit branches between the files. The linker's far-call table (-a) cannot be used: it
# needs initialized data, which a system module does not have.
Q9_CGFLAGS   ?= -peephole

INCLUDES   := -Iioman_68k -Icore
HEADERS    := $(wildcard ioman_68k/*.h core/*.h)
HOST_SRC   := core/q9ioman.c ioman_68k/q9ioman_system.c ioman_68k/q9ioman_68k.c
DEVICE_SRC := ioman_68k/q9ioman_68k_module.c ioman_68k/q9ioman_68k_bind.c \
              ioman_68k/q9ioman_68k_devtab.c ioman_68k/q9ioman_68k_pathdesc.c
TARGET_ASM := build/q9ioman_68k_entry.r
TEST_ROF   :=
FIRST_SRC  := ioman_68k/q9ioman_68k_target.c

# Test module with the "/q9t" backend and the test services $75..$77:
#   make clean; make module Q9_TEST_BACKEND=1 Q9_SDK=...      (never ship this module)
Q9_DEFINES :=
ifeq ($(Q9_TEST_BACKEND),1)
Q9_DEFINES += -DQ9IOMAN_TEST_BACKEND
TEST_ROF   := build/q9ioman_68k_testsvc.r build/q9ioman_68k_test.r
endif

# Branches between the files are 16 bit and the module is larger than 32 KB, so the order
# matters. Since the register convention (Q9-QCC #76) the code is larger; this order was found
# by trying orders until every branch reached, for the module and for the test module.
# The entry reaches its C functions through relays at the start of q9ioman_68k_kernel.a. The test
# services (assembler part and C part call each other and nothing else) stay together.
# If the linker reports "reference too far" after a change, the order has to be searched again.
TARGET_SRC := $(FIRST_SRC) $(HOST_SRC) $(DEVICE_SRC)

TARGET_ROF := $(TARGET_ASM) build/q9ioman_68k_module.r build/q9ioman_68k_kernel.r \
              build/q9ioman_68k_pathdesc.r build/q9ioman_68k_procio.r build/q9ioman_68k_runtime.r \
              build/q9ioman_68k_target.r build/q9ioman_system.r build/q9ioman_68k_bind.r \
              build/q9ioman_68k_devtab.r build/q9ioman_68k_svc.r $(TEST_ROF) \
              build/q9ioman.r build/q9ioman_68k.r

vpath %.c ioman_68k core

.PHONY: all test module check-q9-tools clean
.SECONDARY:

all: test

build/test_q9ioman: $(HOST_SRC) tests/test_q9ioman.c $(HEADERS)
	mkdir -p build
	$(CC) $(CFLAGS) $(INCLUDES) $(HOST_SRC) tests/test_q9ioman.c -o $@

build/test_q9ioman_68k_device: $(DEVICE_SRC) tests/test_q9ioman_68k_device.c $(HEADERS)
	mkdir -p build
	$(CC) $(CFLAGS) $(INCLUDES) $(DEVICE_SRC) tests/test_q9ioman_68k_device.c -o $@

test: build/test_q9ioman build/test_q9ioman_68k_device
	./build/test_q9ioman
	./build/test_q9ioman_68k_device

check-q9-tools:
	@test -n "$(Q9_SDK)" || { echo "Set Q9_SDK to the Q9 SDK directory"; exit 1; }
	@for t in "$(Q9_QCPP)" "$(Q9_QCIR)" "$(Q9_QIR68K)" "$(Q9_QR68K)" "$(Q9_QL68K)"; do \
	    test -x "$$t" || { echo "Missing Q9 tool: $$t"; exit 1; }; done

module: build/ioman

build/%.i: %.c $(HEADERS) | check-q9-tools
	mkdir -p build
	$(Q9_QCPP) $(INCLUDES) $(Q9_DEFINES) $< $@

build/%.ir: build/%.i
	$(Q9_QCIR) @$< > $@

build/%.s68k: build/%.ir
	$(Q9_QIR68K) $< $@ -native -part $(Q9_CGFLAGS)

build/%.r: build/%.s68k
	$(Q9_QR68K) $(Q9_RFLAGS) $< $@

build/%.r: ioman_68k/%.a | check-q9-tools
	mkdir -p build
	$(Q9_QR68K) $(Q9_RFLAGS) $< $@

build/ioman: $(TARGET_ROF)
	$(Q9_QL68K) $(TARGET_ROF) -O=$@ -n=ioman

clean:
	rm -rf build
