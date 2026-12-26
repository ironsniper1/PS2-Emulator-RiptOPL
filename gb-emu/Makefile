# make            build gb.elf (needs PS2DEV, PS2SDK and GSKIT)
# make test       run the core's tests on this PC
OUT ?= build
MODULES = iomanX fileXio sio2man mcman mcserv padman usbd bdm bdmfs_fatfs usbmass_bd libsd audsrv

EE_BIN = $(OUT)/gb.unpacked.elf
EE_OBJS = $(OUT)/main.o $(OUT)/gb.o $(MODULES:%=$(OUT)/%_irx.o)
EE_OPTFLAGS = -O3
EE_CFLAGS = -Wextra
EE_INCS = -Icore -I$(GSKIT)/include -I$(PS2SDK)/ports/include
EE_LDFLAGS = -L$(GSKIT)/lib -L$(PS2SDK)/ports/lib -s
EE_LIBS = -lgskit -ldmakit -laudsrv -lpad -lfileXio -lelf-loader -lpatches -ldebug -lcdvd

TESTS = cpu ppu irq apu map demo save clock pads bad

ifeq ($(MAKECMDGOALS),test)
test: $(TESTS:%=run-%)
$(OUT)/test: tests/test.c core/gb.c core/gb.h
	mkdir -p $(OUT)
	gcc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined tests/test.c -o $@ -lm
$(OUT)/roms: tests/make_roms.py
	python3 tests/make_roms.py $@
run-%: $(OUT)/test $(OUT)/roms
	$(OUT)/test $* $(OUT)/roms tests/expected.txt
.PHONY: test
else
all: $(OUT)/gb.elf

$(OUT)/gb.elf: $(EE_BIN)
	$(PS2DEV)/bin/ps2-packer $< $@

$(OUT)/main.o: ps2/main.c core/gb.h
	mkdir -p $(OUT)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@
$(OUT)/gb.o: core/gb.c core/gb.h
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
