# Makefile: the Seed 3 test harness, built with libDaisy's build system.
# Run from this folder, inside the embedded container, with this repo at /work
# and libDaisy at /libDaisy (see the docker run command in the README).

# BOOT_SRAM: stored in QSPI, then copied into SRAM by the Daisy bootloader. Application runs from SRAM
APP_TYPE = BOOT_SRAM

TARGET = seed3_test_harness

# Where things are, relative to this folder
REPO_DIR     = ../..
UNITY_DIR    = $(REPO_DIR)/build-arm/_deps/unity-src/src
LIBDAISY_DIR = /libDaisy

# C++: the harness itself, and the function that catches Unity's output
CPP_SOURCES = seed3_test_harness.cpp unity_output.cpp

# C: each file's main becomes <name>_main, called by the harness
C_SOURCES = \
	$(REPO_DIR)/src/tests/test_dsp_tools.c \
	$(REPO_DIR)/src/tests/test_fx_chain.c \
	$(REPO_DIR)/src/tests/test_one_pole.c \
	$(REPO_DIR)/src/tests/test_biquad.c \
	$(UNITY_DIR)/unity.c \
	$(REPO_DIR)/src/util/plat_alloc_seed.c \
	seed_alloc.c \
	$(REPO_DIR)/src/analysis/effect_profiler.c \
	platform_seed.c \
	$(REPO_DIR)/src/util/dsp_tools.c \
	$(REPO_DIR)/src/util/test_signals.c \
	$(REPO_DIR)/extensions/BiquadFilter/Biquad.c \
	$(REPO_DIR)/extensions/BiquadFilter/one_pole.c \
	$(REPO_DIR)/src/fx_chain.c \
	$(REPO_DIR)/src/effects_engine.c \
	$(REPO_DIR)/src/effect_registry.c \
	$(REPO_DIR)/src/amp_model.c \
	$(REPO_DIR)/src/effects/amplitude_effects.c \
	$(REPO_DIR)/src/effects/bitcrush_effects.c \
	$(REPO_DIR)/src/effects/compressor_effects.c \
	$(REPO_DIR)/src/effects/delay_effects.c \
	$(REPO_DIR)/src/effects/EQ_effects.c \
	$(REPO_DIR)/src/effects/gain_effects.c \
	$(REPO_DIR)/src/effects/master_effects.c \
	$(REPO_DIR)/src/effects/modulation_effects.c \
	$(REPO_DIR)/src/effects/reverb_effects.c

C_INCLUDES = \
	-I. \
	-I$(UNITY_DIR) \
	-I$(REPO_DIR)/src \
	-I$(REPO_DIR)/src/effects \
	-I$(REPO_DIR)/src/util \
	-I$(REPO_DIR)/src/analysis \
	-I$(REPO_DIR)/extensions/BiquadFilter

# UNITY_INCLUDE_CONFIG_H: Unity reads unity_config.h, so its output goes to unity_output.cpp
# EXTERNAL_TEST_MAIN:     each file's main gets its own name, for the harness to call
# the profiler's batch: 64 buffers is 32 KB, which fits in fast RAM
C_DEFS = -DUNITY_INCLUDE_CONFIG_H -DEXTERNAL_TEST_MAIN -DNUM_BUFFERS=64
# TEST_BUFFER: put the tests' big static arrays in SDRAM, not DTCM
C_DEFS += -DTEST_BUFFER='__attribute__((section(".sdram_bss")))'

# Floats in printf/snprintf (the tests format messages with %.1f)
LDFLAGS += -u _printf_float

# libDaisy's shared Makefile does the rest: flags, startup code, linker script
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile