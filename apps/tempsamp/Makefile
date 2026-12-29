# App entry point; shared objects are built once by the workspace Makefile.
.PHONY: all check run clean
all:
	$(MAKE) -C ../.. tempsamp
check:
	$(MAKE) -C ../.. check-native
run:
	$(MAKE) -C ../.. run-tempsamp
clean:
	$(MAKE) -C ../.. clean
