# make            build genesis.elf (needs PS2DEV, PS2SDK and GSKIT)
# make bench      build bench.elf, which measures speed with the programs from tests/make_roms.py
OUT ?= build
MODULES = iomanX fileXio sio2man mcman mcserv padman usbd bdm bdmfs_fatfs usbmass_bd libsd audsrv
# the others are included by these
CORE = $(filter-out %/pico_cmn.c %/carthw_cfg.c %/cz80jmp.c core/cpu/cz80/cz80_%,$(wildcard core/pico/*.c core/pico/*/*.c core/pico/*/*/*.c core/cpu/*/*.c))
CORE_OBJS = $(CORE:%.c=$(OUT)/%.o) $(OUT)/gen.o

EE_OBJS = $(OUT)/main.o $(CORE_OBJS) $(MODULES:%=$(OUT)/%_irx.o)
EE_OPTFLAGS = -O2
EE_CFLAGS = -DNO_SMS -DNO_32X -DEMU_F68K -D_USE_CZ80 -DPICODRIVE_HACK -DNDEBUG -DUSE_BGR555 -fno-strict-aliasing -mno-abicalls
EE_INCS = -Icore -I$(GSKIT)/include -I$(PS2SDK)/ports/include
EE_LDFLAGS = -L$(GSKIT)/lib -L$(PS2SDK)/ports/lib -s
EE_LIBS = -lgskit -ldmakit -laudsrv -lpad -lfileXio -lelf-loader -lpatches -ldebug -lm
HEADERS = gen.h $(wildcard core/pico/*.h core/pico/*/*.h core/pico/*/*/*.h core/cpu/*.h core/cpu/*/*.h) core/pico/pico_cmn.c core/pico/carthw_cfg.c $(wildcard core/cpu/cz80/*.c)

all: $(OUT)/genesis.elf
bench: $(OUT)/bench.elf

$(OUT)/genesis.elf: $(OUT)/genesis.unpacked.elf
	$(PS2DEV)/bin/ps2-packer $< $@
$(OUT)/genesis.unpacked.elf: $(EE_OBJS)
	$(EE_CC) $(EE_CFLAGS) $(EE_OPTFLAGS) -T$(EE_LINKFILE) -o $@ $(EE_OBJS) $(EE_LDFLAGS) $(EE_LIBS)
$(OUT)/bench.elf: $(OUT)/bench.o $(CORE_OBJS)
	$(EE_CC) $(EE_CFLAGS) $(EE_OPTFLAGS) -T$(EE_LINKFILE) -o $@ $^ $(EE_LDFLAGS) -lm

$(OUT)/main.o: ps2/main.c gen.h
	@mkdir -p $(OUT)
	$(EE_CC) $(EE_CFLAGS) -Wextra $(EE_INCS) -c $< -o $@
$(OUT)/bench.o: ps2/bench.c $(HEADERS)
	@mkdir -p $(OUT)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@
$(OUT)/gen.o: gen.c $(HEADERS)
	@mkdir -p $(OUT)
	$(EE_CC) $(EE_CFLAGS) $(EE_INCS) -c $< -o $@
# -w: the core is PicoDrive's code, with its own style
$(OUT)/core/%.o: core/%.c $(HEADERS)
	@mkdir -p $(@D)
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