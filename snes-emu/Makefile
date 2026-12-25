# make            build snes.elf (needs PS2DEV, PS2SDK and GSKIT)
# make bench      build bench.elf, which measures speed with the programs from tests/make_roms.py
OUT ?= build
MODULES = iomanX fileXio sio2man mcman mcserv padman usbd bdm bdmfs_fatfs usbmass_bd libsd audsrv
CORE = $(filter-out $(addprefix core/,dsp1emu.c dsp2emu.c dsp4emu.c),$(wildcard core/*.c))
CORE_OBJS = $(CORE:core/%.c=$(OUT)/core/%.o) $(OUT)/snes.o

EE_OBJS = $(OUT)/main.o $(CORE_OBJS) $(MODULES:%=$(OUT)/%_irx.o)
EE_OPTFLAGS = -O2
EE_CFLAGS = -DLOAD_FROM_MEMORY -DNDEBUG -DSNES_BGR555 -fno-strict-aliasing -mno-abicalls
EE_INCS = -Icompat -I$(GSKIT)/include -I$(PS2SDK)/ports/include
EE_LDFLAGS = -L$(GSKIT)/lib -L$(PS2SDK)/ports/lib -s
EE_LIBS = -lgskit -ldmakit -laudsrv -lpad -lfileXio -lelf-loader -lpatches -ldebug -lm
HEADERS = snes.h $(wildcard core/*.h)

all: $(OUT)/snes.elf
bench: $(OUT)/bench.elf

$(OUT)/snes.elf: $(OUT)/snes.unpacked.elf
	$(PS2DEV)/bin/ps2-packer $< $@
$(OUT)/snes.unpacked.elf: $(EE_OBJS)
	$(EE_CC) $(EE_CFLAGS) $(EE_OPTFLAGS) -T$(EE_LINKFILE) -o $@ $(EE_OBJS) $(EE_LDFLAGS) $(EE_LIBS)
$(OUT)/bench.elf: $(OUT)/bench.o $(CORE_OBJS)
	$(EE_CC) $(EE_CFLAGS) $(EE_OPTFLAGS) -T$(EE_LINKFILE) -o $@ $^ $(EE_LDFLAGS) -lm

$(OUT)/main.o: ps2/main.c snes.h
	@mkdir -p $(OUT)
	$(EE_CC) $(EE_CFLAGS) -Wextra $(EE_INCS) -c $< -o $@
$(OUT)/bench.o: ps2/bench.c $(HEADERS)
	@mkdir -p $(OUT)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@
$(OUT)/snes.o: snes.c $(HEADERS)
	@mkdir -p $(OUT)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@
# -w: the core is Snes9x's code, with its own style
$(OUT)/core/%.o: core/%.c $(HEADERS) $(wildcard core/*emu.c) core/cpuops.c
	@mkdir -p $(OUT)/core
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -w -c $< -o $@
$(OUT)/%_irx.c: $(PS2SDK)/iop/irx/%.irx
	@mkdir -p $(OUT)
	$(PS2SDK)/bin/bin2c $< $@ $*_irx
$(OUT)/%_irx.o: $(OUT)/%_irx.c
	$(EE_CC) $(EE_CFLAGS) -c $< -o $@

clean:
	rm -rf $(OUT)

.PHONY: all bench clean
.SECONDARY:
include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
