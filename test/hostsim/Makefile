# Host simulator: the firmware's portable command code (cmd.c, fir_model.c, filter_taps.c),
# compiled unchanged for the PC, with a simulated backend. See backend_host.c.
FW      := ../../src/FMAC_FIR_DMAToIT
CC      ?= gcc
CFLAGS  := -std=c99 -O2 -Wall -Wextra -Wshadow -Wformat=2 -Werror -I$(FW)/Inc -I.
SRCS    := $(FW)/Src/cmd.c $(FW)/Src/fir_model.c $(FW)/Src/lms.c $(FW)/Src/filter_taps.c backend_host.c main_host.c
OUT     := build/hostsim

$(OUT): $(SRCS) $(wildcard $(FW)/Inc/*.h) backend_host.h Makefile
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRCS) -lm -o $@

clean:
	rm -rf build

.PHONY: clean
