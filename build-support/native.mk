CC ?= cc
PYTHON ?= python3
PYTHON_CONFIG ?= python3-config
CYTHON ?= $(PYTHON) -m cython
PKG_CONFIG ?= pkg-config
BUILD_DIR ?= $(ROOT)/build
NATIVE := $(ROOT)/libs/native-common
TRANSFER := $(ROOT)/libs/sample-transfer
SAMPLER := $(ROOT)/apps/tempsamp
ACID := $(ROOT)/apps/temporacid
FIGLIB := $(ROOT)/libs/figlib
FIG_BUILD := $(BUILD_DIR)/figlib
CPPFLAGS += $(shell $(PKG_CONFIG) --cflags sdl2) -I$(NATIVE) -I$(TRANSFER) -I$(SAMPLER) -I$(ACID)
CFLAGS ?= -O2
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic
LDLIBS += $(shell $(PKG_CONFIG) --libs sdl2) -lm
FIGLIB_LDLIBS := $(shell $(PYTHON_CONFIG) --embed --ldflags) -pthread
objects = $(addprefix $(BUILD_DIR)/,$(1:.c=.o))
CORE_OBJECTS := $(call objects,libs/native-common/engine.c libs/native-common/files.c libs/native-common/step_fx.c)
TRANSFER_OBJECTS := $(call objects,libs/sample-transfer/sample_share.c libs/sample-transfer/tape_send.c)
FIGLIB_OBJECTS := $(TRANSFER_OBJECTS) $(BUILD_DIR)/libs/native-common/figlib_fx.o $(FIG_BUILD)/figlib_bridge.o
UI_OBJECTS := $(call objects,libs/native-common/mobile.c libs/native-common/bitmap.c)
SAMPLER_OBJECTS := $(call objects,apps/tempsamp/main.c apps/tempsamp/sampler_mobile.c apps/tempsamp/app_step_fx.c apps/tempsamp/app_figlib.c apps/tempsamp/ui.c apps/tempsamp/face.c apps/tempsamp/face303.c apps/tempsamp/file_defaults.c)
ACID_ENGINE := $(call objects,apps/temporacid/acid.c apps/temporacid/project.c apps/temporacid/acid_clean.c apps/temporacid/acid_session.c apps/temporacid/acid_media.c apps/temporacid/acid_fx.c apps/temporacid/acid_monitor.c apps/temporacid/acid_waves.c)
ACID_UI := $(call objects,apps/temporacid/acid_ui.c apps/temporacid/acid_mobile.c)
TEMPSAMP_BIN := $(BUILD_DIR)/tempsamp/tempsamp
TEMPORACID_BIN := $(BUILD_DIR)/temporacid/temporacid
OSCILLATOR_BANK := $(BUILD_DIR)/temporacid/acid-oscillators.bin
TEST_ENGINE := $(BUILD_DIR)/tests/test_engine
TEST_ACID := $(BUILD_DIR)/tests/test_acid
TEST_FX := $(BUILD_DIR)/tests/test_step_fx

$(BUILD_DIR)/%.o: $(ROOT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/libs/native-common/figlib_fx.o: CPPFLAGS += $(shell $(PYTHON_CONFIG) --includes) -I$(FIG_BUILD) -DLOCAL_FIGLIB_ROOT='"$(FIGLIB)"'
$(BUILD_DIR)/libs/native-common/figlib_fx.o: $(FIG_BUILD)/figlib_bridge.o
$(FIG_BUILD)/figlib_bridge.c: $(NATIVE)/figlib_bridge.pyx $(NATIVE)/figlib_fx.h $(NATIVE)/engine.h
	@mkdir -p $(dir $@)
	$(CYTHON) -3 -o $@ $<
$(FIG_BUILD)/figlib_bridge.o: $(FIG_BUILD)/figlib_bridge.c
	$(CC) $(CPPFLAGS) $(filter-out -Wpedantic,$(CFLAGS)) $(shell $(PYTHON_CONFIG) --includes) -I$(NATIVE) -Wno-deprecated-declarations -Wno-missing-field-initializers -MMD -MP -c $< -o $@

$(TEMPSAMP_BIN): $(SAMPLER_OBJECTS) $(UI_OBJECTS) $(CORE_OBJECTS) $(FIGLIB_OBJECTS)
	@mkdir -p $(dir $@)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) $(FIGLIB_LDLIBS) -o $@
$(TEMPORACID_BIN): $(ACID_UI) $(ACID_ENGINE) $(UI_OBJECTS) $(CORE_OBJECTS) $(FIGLIB_OBJECTS) | $(OSCILLATOR_BANK)
	@mkdir -p $(dir $@)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) $(FIGLIB_LDLIBS) -o $@
$(OSCILLATOR_BANK): $(ACID)/render-acid-oscillators.py $(ACID)/acid_waves.def $(FIGLIB)/src/pySynth/oscillator.py
	@mkdir -p $(dir $@)
	$(PYTHON) $< $(FIGLIB) $@.tmp
	mv $@.tmp $@

$(TEST_ENGINE): $(BUILD_DIR)/tests/native/test_engine.o $(CORE_OBJECTS)
	@mkdir -p $(dir $@)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@
$(TEST_ACID): $(BUILD_DIR)/tests/native/test_acid.o $(ACID_ENGINE) $(CORE_OBJECTS) $(FIGLIB_OBJECTS)
	@mkdir -p $(dir $@)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) $(FIGLIB_LDLIBS) -o $@
$(TEST_FX): $(BUILD_DIR)/tests/native/test_step_fx.o $(CORE_OBJECTS) $(FIGLIB_OBJECTS)
	@mkdir -p $(dir $@)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) $(FIGLIB_LDLIBS) -o $@

# Automatic header dependencies cover both shared and app-owned headers.
-include $(shell test ! -d '$(BUILD_DIR)' || find '$(BUILD_DIR)' -name '*.d' -type f)
