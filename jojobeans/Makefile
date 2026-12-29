CC ?= cc
PYTHON_CONFIG ?= python3-config
PYTHON ?= python3
CYTHON ?= python3 -m cython
FIGLIB_BUILD := .figlib-build
FIGLIB_OBJECTS := sample_share.o tape_send.o figlib_fx.o $(FIGLIB_BUILD)/figlib_bridge.o
FIGLIB_LDLIBS = $(shell $(PYTHON_CONFIG) --embed --ldflags) -pthread
PKG_CONFIG ?= pkg-config
CPPFLAGS += $(shell $(PKG_CONFIG) --cflags sdl2)
CFLAGS ?= -O2
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic
LDLIBS += $(shell $(PKG_CONFIG) --libs sdl2) -lm

.PHONY: all check clean
all: jojobeans temporaman-acid

jojobeans: main.o sampler_mobile.o mobile.o engine.o files.o step_fx.o app_step_fx.o app_figlib.o ui.o face.o face303.o file_defaults.o bitmap.o $(FIGLIB_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) $(FIGLIB_LDLIBS) -o $@
temporaman-acid: acid_ui.o acid_mobile.o mobile.o acid_session.o acid_media.o acid_fx.o acid_monitor.o acid.o acid_clean.o acid_waves.o bitmap.o engine.o files.o step_fx.o $(FIGLIB_OBJECTS) | acid-oscillators.bin
	$(CC) $(LDFLAGS) $^ $(LDLIBS) $(FIGLIB_LDLIBS) -o $@
acid-oscillators.bin: render-acid-oscillators.py acid_waves.def ../xpra/figlib-sampler/figlib54/src/pySynth/oscillator.py
	$(PYTHON) render-acid-oscillators.py ../xpra/figlib-sampler $@.tmp
	mv $@.tmp $@
main.o engine.o files.o step_fx.o ui.o face.o face303.o file_defaults.o test_engine.o: engine.h
main.o ui.o face.o face303.o file_defaults.o app_step_fx.o app_figlib.o: ui.h figlib_fx.h
figlib_fx.o: figlib_fx.h engine.h $(FIGLIB_BUILD)/figlib_bridge.o
figlib_fx.o: private CPPFLAGS += $(shell $(PYTHON_CONFIG) --includes) -I$(FIGLIB_BUILD) -DLOCAL_FIGLIB_ROOT='"$(abspath ../xpra/figlib-sampler)"'
$(FIGLIB_BUILD)/figlib_bridge.o: figlib_bridge.pyx figlib_fx.h engine.h
	mkdir -p $(FIGLIB_BUILD)
	$(CYTHON) -3 -o $(FIGLIB_BUILD)/figlib_bridge.c $<
	$(CC) $(CPPFLAGS) $(filter-out -Wpedantic,$(CFLAGS)) $(shell $(PYTHON_CONFIG) --includes) -I. -Wno-deprecated-declarations -Wno-missing-field-initializers -c $(FIGLIB_BUILD)/figlib_bridge.c -o $@
face.o face303.o: face.h
acid.o acid_clean.o acid_ui.o acid_media.o acid_fx.o acid_waves.o test_acid.o files.o: acid.h acid_waves.def engine.h
acid_ui.o acid_session.o acid_media.o acid_fx.o acid_monitor.o: acid_app.h acid.h engine.h figlib_fx.h
acid_mobile.o: acid_app.h mobile.h acid.h
mobile.o acid_ui.o: mobile.h
sampler_mobile.o: ui.h mobile.h engine.h
main.o: mobile.h
bitmap.o ui.o acid_ui.o: bitmap.h
main.o ui.o face.o face303.o file_defaults.o acid_ui.o: hold_repeat.h
check: test_engine test_acid test_step_fx acid-oscillators.bin
	./test_engine
	./test_acid
	./test_step_fx
test_engine: test_engine.o engine.o files.o step_fx.o
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@
test_acid.o: acid_app.h figlib_fx.h
test_acid: test_acid.o acid.o acid_clean.o acid_session.o acid_fx.o acid_media.o acid_monitor.o acid_waves.o engine.o files.o step_fx.o $(FIGLIB_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) $(FIGLIB_LDLIBS) -o $@
test_step_fx.o: figlib_fx.h engine.h
test_step_fx: test_step_fx.o engine.o files.o step_fx.o $(FIGLIB_OBJECTS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) $(FIGLIB_LDLIBS) -o $@
clean:
	rm -f jojobeans temporaman-acid test_engine test_acid test_step_fx acid-oscillators.bin acid-oscillators.bin.tmp *.o
	rm -rf $(FIGLIB_BUILD)

tape_send.o acid.o acid_ui.o acid_media.o acid_fx.o acid_monitor.o test_acid.o figlib_fx.o main.o ui.o face.o face303.o file_defaults.o app_step_fx.o app_figlib.o: tape_send.h

sample_share.o sampler_mobile.o acid_mobile.o ui.o acid_ui.o: sample_share.h
