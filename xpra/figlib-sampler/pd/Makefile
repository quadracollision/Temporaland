CC ?= cc
PD_INCLUDE ?= /usr/include/pd
CFLAGS ?= -O2 -Wall -Wextra -Wno-cast-function-type

figlib_pd.pd_linux: figlib_pd.c
	$(CC) $(CFLAGS) -I$(PD_INCLUDE) -fPIC -shared $< -o $@
