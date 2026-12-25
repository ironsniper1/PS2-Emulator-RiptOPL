# make            build nes.elf (needs PS2DEV, PS2SDK and GSKIT)
# make test       run the core's tests on this PC
OUT ?= build
MODULES = iomanX fileXio sio2man mcman mcserv padman usbd bdm bdmfs_fatfs usbmass_bd libsd audsrv

EE_BIN = $(OUT)/nes.unpacked.elf
EE_OBJS = $(OUT)/main.o $(OUT)/nes.o $(MODULES:%=$(OUT)/%_irx.o)
EE_OPTFLAGS = -O3
EE_CFLAGS = -Wextra
EE_INCS = -Icore -I$(GSKIT)/include -I$(PS2SDK)/ports/include
EE_LDFLAGS = -L$(GSKIT)/lib -L$(PS2SDK)/ports/lib -s
EE_LIBS = -lgskit -ldmakit -laudsrv -lpad -lfileXio -lelf-loader -lpatches -ldebug

TESTS = alu cpu timing ppu sprite0 mappers mmc3irq apu pads fuzz

ifeq ($(MAKECMDGOALS),test)
test: $(TESTS:%=run-%)
$(OUT)/test: tests/test.c core/nes.c core/nes.h
	mkdir -p $(OUT)
	gcc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined tests/test.c -o $@ -lm
run-%: $(OUT)/test
	$(OUT)/test $*
.PHONY: test
else
all: $(OUT)/nes.elf

$(OUT)/nes.elf: $(EE_BIN)
	$(PS2DEV)/bin/ps2-packer $< $@

$(OUT)/main.o: ps2/main.c core/nes.h
	mkdir -p $(OUT)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@
$(OUT)/nes.o: core/nes.c core/nes.h
	mkdir -p $(OUT)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@
$(OUT)/%_irx.c: $(PS2SDK)/iop/irx/%.irx
	mkdir -p $(OUT)
	$(PS2SDK)/bin/bin2c $< $@ $*_irx
$(OUT)/%_irx.o: $(OUT)/%_irx.c
	$(EE_CC) $(EE_CFLAGS) -c $< -o $@

clean:
	rm -rf $(OUT)

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
endif
