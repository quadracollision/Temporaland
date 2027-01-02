.DEFAULT_GOAL := all
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include $(ROOT)/build-support/native.mk

.PHONY: all tempsamp temporacid fm338 check check-python check-native clean native-helpers run-tempsamp run-temporacid run-temptape run-figsynth2
all: tempsamp temporacid
.PHONY: local
local: all
	./temporaland
tempsamp: $(TEMPSAMP_BIN) native-helpers
temporacid: $(TEMPORACID_BIN) native-helpers
native-helpers:
	@mkdir -p $(BUILD_DIR)/tempsamp $(BUILD_DIR)/temporacid
	cp $(NATIVE)/file_picker.py $(BUILD_DIR)/tempsamp/acid-picker.py
	cp $(NATIVE)/file_picker.py $(BUILD_DIR)/temporacid/acid-picker.py
	cp $(SAMPLER)/hydrogen_kit.py $(BUILD_DIR)/tempsamp/hydrogen_kit.py
fm338:
	sh $(ROOT)/apps/fm338/desktop/build.sh
check: check-python check-native
check-python:
	$(ROOT)/scripts/validate-repository.sh
check-native: $(TEST_ENGINE) $(TEST_ACID) $(TEST_FX) $(OSCILLATOR_BANK)
	$(TEST_ENGINE)
	cd $(BUILD_DIR)/temporacid && $(TEST_ACID)
	$(TEST_FX)
run-tempsamp: tempsamp
	TEMPORAMAN_FIGSYNTH_ROOT=$(ROOT)/apps/figsynth2 $(TEMPSAMP_BIN)
run-temporacid: temporacid
	$(TEMPORACID_BIN)
run-temptape:
	$(PYTHON) $(ROOT)/apps/temptape/main.py
run-figsynth2:
	$(PYTHON) $(ROOT)/apps/figsynth2/main.py
clean:
	rm -rf $(ROOT)/build
