/* PS2 front end. Works like POPS: it is started once per game by a launcher and has no menu of its own.
 *
 *   nes.elf <game.nes> [-k] [-r=<elf>]
 *     <game.nes>  full path, or a bare name looked up beside nes.elf
 *     -k          keep the I/O processor as the launcher left it (drives stay mounted, any device works)
 *     -r=<elf>    program to go back to on exit; without it, the PS2 browser
 *
 * With no arguments, a copy named after a game ("Game.ELF") runs "Game.nes" from the same folder, the way
 * POPSTARTER does. Without -k the I/O processor is reset and USB and memory card drivers are loaded here.
 *
 * In game: L1+L2+R1+R2+SELECT+START leaves (after saving), L3+R3 resets. */
#include <audsrv.h>
#include <ctype.h>
#include <debug.h>
#include <delaythread.h>
#include <dmaKit.h>
#include <elf-loader.h>
#include <fcntl.h>
#include <gsKit.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <kernel.h>
#include <libpad.h>
#include <loadfile.h>
#include <malloc.h>
#include <sbv_patches.h>
#include <sifrpc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define NEWLIB_PORT_AWARE
#include <fileXio_rpc.h>

#include "nes.h"

#define PATH_LEN     300
#define ROM_MAX      (4 * 1024 * 1024)
#define AUDIO_RATE   48000
#define AUDIO_TARGET 4800 /* bytes kept queued: 3 frames */

#define IRX(name) extern unsigned char name##_irx[]; extern unsigned int size_##name##_irx
IRX(iomanX); IRX(fileXio); IRX(sio2man); IRX(mcman); IRX(mcserv); IRX(padman);
IRX(usbd); IRX(bdm); IRX(bdmfs_fatfs); IRX(usbmass_bd); IRX(libsd); IRX(audsrv);
#define LOAD(name) SifExecModuleBuffer(name##_irx, size_##name##_irx, 0, NULL, &irx_result)
static int irx_result;

static char rom_path[PATH_LEN], save_path[PATH_LEN], return_elf[PATH_LEN];
static int keep_iop;
static u8 *rom;

/* ---- start-up ---- */
static const char *base_name(const char *path)
{
    const char *base = path;
    for (; *path; path++)
        if (*path == '/' || *path == '\\' || *path == ':')
            base = path + 1;
    return base;
}

static void parse_args(int argc, char *argv[])
{
    const char *self = argc > 0 && argv[0] ? argv[0] : "", *game = NULL;
    int dir = base_name(self) - self;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-k"))
            keep_iop = 1;
        else if (!strncmp(argv[i], "-r=", 3))
            snprintf(return_elf, sizeof(return_elf), "%s", argv[i] + 3);
        else if (!game)
            game = argv[i];
    }
    if (game && strchr(game, ':'))
        snprintf(rom_path, sizeof(rom_path), "%s", game);
    else if (game)
        snprintf(rom_path, sizeof(rom_path), "%.*s%s", dir, self, game);
    else if (strcasecmp(base_name(self), "nes.elf") != 0) {
        const char *dot = strrchr(base_name(self), '.');
        if (dot)
            snprintf(rom_path, sizeof(rom_path), "%.*s.nes", (int)(dot - self), self);
    }
}

static void start_iop(void)
{
    SifInitRpc(0);
    if (!keep_iop) {
        while (!SifIopReset("", 0))
            ;
        while (!SifIopSync())
            ;
        SifInitRpc(0);
    }
    SifInitIopHeap();
    SifLoadFileInit();
    sbv_patch_enable_lmb();
    sbv_patch_disable_prefix_check();
    if (!keep_iop) {
        LOAD(iomanX);
        LOAD(fileXio);
        LOAD(sio2man);
        LOAD(mcman);
        LOAD(mcserv);
        LOAD(padman);
        LOAD(usbd);
        LOAD(bdm);
        LOAD(bdmfs_fatfs);
        LOAD(usbmass_bd);
    }
    /* The launcher may have these already; a second copy then refuses to stay, which is harmless. */
    LOAD(libsd);
    LOAD(audsrv);
    fileXioInit();
}

static void leave(void)
{
    padEnd();
    if (return_elf[0]) {
        char *args[1] = {return_elf};
        LoadELFFromFile(return_elf, 1, args);
    }
    /* No launcher named, or it could not be started */
    SifExitRpc();
    LoadExecPS2("rom0:OSDSYS", 0, NULL);
    SleepThread();
}

/* ---- controllers ---- */
static char pad_buf[2][256] __attribute__((aligned(64)));

static void pads_open(void)
{
    padInit(0);
    padPortOpen(0, 0, pad_buf[0]);
    padPortOpen(1, 0, pad_buf[1]);
}

/* Held buttons (libpad's PAD_ bits), with the left stick read as the D-pad */
static int pad_held(int port)
{
    struct padButtonStatus b;
    int held;

    if (padGetState(port, 0) != PAD_STATE_STABLE && padGetState(port, 0) != PAD_STATE_FINDCTP1)
        return 0;
    if (padRead(port, 0, &b) == 0)
        return 0;
    held = 0xFFFF ^ b.btns;
    if ((b.mode >> 4) == 7 || (b.mode >> 4) == 5) {
        if (b.ljoy_h < 0x40) held |= PAD_LEFT;
        if (b.ljoy_h > 0xC0) held |= PAD_RIGHT;
        if (b.ljoy_v < 0x40) held |= PAD_UP;
        if (b.ljoy_v > 0xC0) held |= PAD_DOWN;
    }
    return held;
}

static u8 to_nes(int h)
{
    u8 r = 0;
    if (h & (PAD_CROSS | PAD_CIRCLE)) r |= NES_A;
    if (h & (PAD_SQUARE | PAD_TRIANGLE)) r |= NES_B;
    if (h & PAD_SELECT) r |= NES_SELECT;
    if (h & PAD_START) r |= NES_START;
    /* a real pad cannot press opposite directions, and some games misbehave if it happens */
    if (h & PAD_UP) r |= NES_UP;
    else if (h & PAD_DOWN) r |= NES_DOWN;
    if (h & PAD_LEFT) r |= NES_LEFT;
    else if (h & PAD_RIGHT) r |= NES_RIGHT;
    return r;
}

/* ---- errors ---- */
static void fail(const char *what, const char *detail)
{
    init_scr();
    scr_printf("\n\n\n    NES: %s\n\n    %s\n\n    Press START to go back.\n", what, detail);
    pads_open();
    while (!(pad_held(0) & PAD_START))
        DelayThread(20000);
    leave();
}

/* ---- threads ---- */
/* The game runs at 40: sound (30) goes before it, writing saves (100) uses what time it leaves */
static int new_sema(int count)
{
    ee_sema_t sema = {0};
    sema.init_count = count;
    sema.max_count = 1;
    return CreateSema(&sema);
}

static void start_thread(void *func, void *stack, int size, int priority)
{
    ee_thread_t thread = {0};
    thread.func = func;
    thread.stack = stack;
    thread.stack_size = size;
    thread.gp_reg = &_gp;
    thread.initial_priority = priority;
    StartThread(CreateThread(&thread), NULL);
}

/* ---- files ---- */
static int read_all(int fd, void *buf, int size)
{
    int got = 0;
    while (got < size) {
        int n = read(fd, (u8 *)buf + got, size - got);
        if (n <= 0)
            break;
        got += n;
    }
    return got;
}

static int load_rom(void)
{
    int fd = -1, size, got;

    /* After a reset the USB drive takes a few seconds to appear */
    for (int i = 0; i < (keep_iop ? 1 : 50); i++) {
        if ((fd = open(rom_path, O_RDONLY)) >= 0)
            break;
        DelayThread(200000);
    }
    if (fd < 0)
        fail("could not open the game", rom_path[0] ? rom_path : "No game was given. Start games from the NES page in RiptOPL.");
    size = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    if (size <= 0 || size > ROM_MAX || !(rom = memalign(64, size + 64)))
        fail("the game file is empty or too large", rom_path);
    got = read_all(fd, rom, size);
    close(fd);
    if (got != size)
        fail("could not read the whole game", rom_path);
    return size;
}

/* Battery saves: <game folder>/SAVES/<game>.sav */
static void save_locate(void)
{
    const char *name = base_name(rom_path), *dot = strrchr(name, '.');
    int dir = name - rom_path;
    char sep = dir > 0 && rom_path[dir - 1] == '\\' ? '\\' : '/';

    snprintf(save_path, sizeof(save_path), "%.*sSAVES", dir, rom_path);
    mkdir(save_path, 0777);
    snprintf(save_path, sizeof(save_path), "%.*sSAVES%c%.*s.sav", dir, rom_path, sep, (int)(dot ? dot - name : (int)strlen(name)), name);
}

static u8 saved[sizeof(nes_wram)] __attribute__((aligned(64)));

static const char *save_new(void)
{
    static char path[PATH_LEN + 4];
    snprintf(path, sizeof(path), "%s.new", save_path);
    return path;
}

static int save_read(const char *path)
{
    int fd = open(path, O_RDONLY), ok;
    if (fd < 0)
        return 0;
    ok = read_all(fd, saved, sizeof(saved)) == sizeof(saved);
    close(fd);
    if (ok)
        memcpy(nes_wram, saved, sizeof(saved));
    else
        memset(saved, 0, sizeof(saved));
    return ok;
}

static void save_load(void)
{
    /* Only the new file is there if power was lost just before it took the old one's place */
    if (!save_read(save_path))
        save_read(save_new());
}

static int save_write(const char *path)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666), ok;
    if (fd < 0)
        return 0;
    ok = write(fd, saved, sizeof(saved)) == sizeof(saved);
    return close(fd) >= 0 && ok;
}

static int save_write_all(void)
{
    /* Written beside the old save first, so losing power half way cannot destroy it */
    if (!save_write(save_new())) {
        unlink(save_new());
        return 0;
    }
    unlink(save_path);
    if (rename(save_new(), save_path) == 0)
        return 1;
    /* a device that cannot rename */
    if (!save_write(save_path))
        return 0;
    unlink(save_new());
    return 1;
}

/* Writing takes up to a third of a second on a USB drive, so a thread does it that runs while the game waits for the TV.
 * It alone uses `saved` while save_busy is set. */
static volatile int save_busy, save_failed;
static int save_wake;

static void save_thread(void *arg)
{
    (void)arg;
    for (;;) {
        WaitSema(save_wake);
        save_failed = !save_write_all();
        save_busy = 0;
    }
}

static void save_start(void)
{
    static u8 stack[16 * 1024] __attribute__((aligned(16)));
    save_wake = new_sema(0);
    start_thread(save_thread, stack, sizeof(stack), 100);
}

/* Copy what is to be written, if there is anything new */
static int save_take(void)
{
    if (!save_failed && !memcmp(saved, nes_wram, sizeof(saved)))
        return 0;
    memcpy(saved, nes_wram, sizeof(saved));
    return 1;
}

/* Returns 0 when the last save is still being written */
static int save_later(void)
{
    if (save_busy)
        return 0;
    if (save_take()) {
        save_busy = 1;
        SignalSema(save_wake);
    }
    return 1;
}

static int save_now(void)
{
    while (save_busy)
        DelayThread(1000);
    return !save_take() || save_write_all();
}

/* ---- video ---- */
static GSGLOBAL *gs;
static GSTEXTURE tex;
static volatile int vblanks, flip;
static u64 flip_to; /* the finished picture, shown at the next blank */
static int vsync_sema;

static int on_vsync(int cause)
{
    (void)cause;
    vblanks++;
    if (flip) {
        *GS_DISPFB2 = flip_to;
        flip = 0;
    }
    iSignalSema(vsync_sema);
    ExitHandler();
    return 0;
}

static void video_start(void)
{
    ee_sema_t sema = {0};
    u32 *clut;

    sema.max_count = 1;
    vsync_sema = CreateSema(&sema);

    gs = gsKit_init_global();
    gs->Mode = GS_MODE_NTSC; /* NES games run at 60 Hz, on PAL consoles too */
    gs->Interlace = GS_INTERLACED;
    gs->Field = GS_FIELD;
    gs->Width = 640;
    gs->Height = 448;
    gs->PSM = GS_PSM_CT24;
    gs->ZBuffering = GS_SETTING_OFF;
    gs->DoubleBuffering = GS_SETTING_ON;
    gs->PrimAlphaEnable = GS_SETTING_OFF;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);

    memset(&tex, 0, sizeof(tex));
    tex.Width = NES_W;
    tex.Height = NES_H;
    tex.PSM = GS_PSM_T8;
    tex.ClutPSM = GS_PSM_CT32;
    tex.Filter = GS_FILTER_LINEAR;
    tex.Mem = (u32 *)nes_fb;
    clut = memalign(128, 256 * 4);
    for (int i = 0; i < 256; i++) {
        /* the GS wants colours 8-15 and 16-23 of every 32 exchanged */
        int at = (i & 0xE7) | (i & 8) << 1 | (i & 16) >> 1;
        const u8 *c = nes_palette[i & 63];
        clut[at] = 0x80000000 | c[2] << 16 | c[1] << 8 | c[0];
    }
    SyncDCache(clut, clut + 256);
    tex.Clut = clut;
    tex.Vram = gsKit_vram_alloc(gs, gsKit_texture_size(tex.Width, tex.Height, tex.PSM), GSKIT_ALLOC_USERBUFFER);
    tex.VramClut = gsKit_vram_alloc(gs, gsKit_texture_size(16, 16, GS_PSM_CT32), GSKIT_ALLOC_USERBUFFER);
    gsKit_add_vsync_handler(on_vsync);
}

static void video_draw(void)
{
    while (flip) /* the other buffer is still on screen */
        WaitSema(vsync_sema);
    gsKit_clear(gs, GS_SETREG_RGBAQ(0, 0, 0, 0x80, 0));
    FlushCache(0); /* quicker than looking for each line of the picture */
    gsKit_texture_upload(gs, &tex);
    /* Lines 8-231 doubled to 448; 584 wide gives the 8:7 pixels of a real NES on a 4:3 screen */
    gsKit_prim_sprite_texture(gs, &tex, 28.0f, 0.0f, 0.0f, 8.0f, 612.0f, 448.0f, 256.0f, 232.0f, 1, GS_SETREG_RGBAQ(0x80, 0x80, 0x80, 0x80, 0));
    gsKit_queue_exec(gs);
    dmaKit_wait_fast(); /* the game may draw again; the graphics chip is done well before the TV starts on this picture */
    /* Shown by on_vsync: changing it while the TV is drawing would tear the picture */
    flip_to = (u64)(gs->ScreenBuffer[gs->ActiveBuffer & 1] / 8192) | (u64)(gs->Width / 64) << 9 | (u64)gs->PSM << 15;
    flip = 1;
    gs->ActiveBuffer ^= 1;
    gsKit_setactive(gs);
}

static void wait_vblank(int target)
{
    while (vblanks - target < 0)
        WaitSema(vsync_sema);
}

/* ---- sound ---- */
/* A call to the I/O processor takes a while, and there are two for every frame. A thread of its own waits for them while
 * the game goes on. */
static int audio_ok, audio_room, audio_free, audio_wake, audio_bytes;
static volatile int audio_queued = AUDIO_TARGET; /* what was still to be played, one frame ago */
static char audio_data[NES_AUDIO_MAX * 2] __attribute__((aligned(64)));

static void audio_thread(void *arg)
{
    (void)arg;
    for (;;) {
        int queued;
        WaitSema(audio_wake);
        queued = audsrv_queued();
        if (audio_room - queued >= audio_bytes)
            audsrv_play_audio(audio_data, audio_bytes);
        audio_queued = queued;
        SignalSema(audio_free);
    }
}

static void audio_send(const void *data, int bytes)
{
    WaitSema(audio_free);
    memcpy(audio_data, data, bytes);
    audio_bytes = bytes;
    SignalSema(audio_wake);
}

static void audio_stop(void)
{
    if (!audio_ok)
        return;
    WaitSema(audio_free); /* the last call is over, and there will be no more */
    audio_ok = 0;
    audsrv_stop_audio();
}

static void audio_start(void)
{
    static u8 stack[8 * 1024] __attribute__((aligned(16)));
    static char silence[AUDIO_TARGET] __attribute__((aligned(64)));
    struct audsrv_fmt_t fmt = {AUDIO_RATE, 16, 1};
    audio_ok = audsrv_init() == 0;
    if (!audio_ok)
        return;
    audsrv_set_format(&fmt);
    audsrv_set_volume(MAX_VOLUME);
    audio_room = audsrv_queued();
    audio_room += audsrv_available();
    audsrv_play_audio(silence, sizeof(silence)); /* the queue is full from the first frame on */
    audio_free = new_sema(1);
    audio_wake = new_sema(0);
    start_thread(audio_thread, stack, sizeof(stack), 30);
}

static void audio_push(void)
{
    static int rate = AUDIO_RATE;
    int queued, want;

    if (!audio_ok)
        return;
    queued = audio_queued;
    audio_send(nes_audio, nes_audio_count * 2);
    /* The TV and the sound chip run on different clocks: stretch by up to 0.5% to keep the queue level */
    want = AUDIO_RATE + (AUDIO_TARGET - queued) / 13;
    if (want > AUDIO_RATE + 240) want = AUDIO_RATE + 240;
    if (want < AUDIO_RATE - 240) want = AUDIO_RATE - 240;
    if (want != rate)
        nes_set_sample_rate(rate = want);
}

int main(int argc, char *argv[])
{
    int size, err, next, quiet = 0, skipped = 0, draw = 1, combo = 0;
    const int LEAVE = PAD_L1 | PAD_L2 | PAD_R1 | PAD_R2 | PAD_SELECT | PAD_START;

    parse_args(argc, argv);
    start_iop();
    size = load_rom();
    err = nes_load(rom, size);
    if (err == NES_ERR_MAPPER) {
        char text[64];
        snprintf(text, sizeof(text), "It uses mapper %d. Supported: 0 1 2 3 4 7 11 66 71.", nes_mapper);
        fail("this cartridge type is not supported", text);
    } else if (err < 0)
        fail("this is not a valid .nes file", rom_path);

    if (nes_battery) {
        save_locate();
        save_load();
        nes_wram_dirty = 0;
        save_start();
    }
    ChangeThreadPriority(GetThreadId(), 40);
    pads_open();
    video_start();
    audio_start();
    nes_set_sample_rate(AUDIO_RATE);

    next = vblanks + 1;
    for (;;) {
        int held = pad_held(0), late;

        if ((held & LEAVE) == LEAVE)
            break;
        if ((held & (PAD_L3 | PAD_R3)) == (PAD_L3 | PAD_R3)) {
            if (!combo)
                nes_reset();
            combo = 1;
        } else
            combo = 0;
        nes_pad[0] = to_nes(held);
        nes_pad[1] = to_nes(pad_held(1));

        nes_frame(draw);
        audio_push();
        if (draw)
            video_draw();

        /* A frame may end up to 2 blanks late: a slow one is made up for by the faster ones after it. When that is not
         * enough, up to 3 pictures in a row are left out, so the game and its sound keep their speed. */
        late = vblanks - next;
        draw = late < 2 || skipped == 3;
        skipped = draw ? 0 : skipped + 1;
        if (late > 6)
            next = vblanks;
        wait_vblank(next);
        next++;

        /* Save once the game has left its RAM alone for 2 seconds. Some games never do; those save on exit. */
        if (nes_battery) {
            if (nes_wram_dirty) {
                nes_wram_dirty = 0;
                quiet = 1;
            } else if (quiet && ++quiet > 120 && save_later())
                quiet = 0;
        }
    }
    audio_stop();
    if (nes_battery && !save_now())
        fail("the save could not be written", save_path);
    leave();
    return 0;
}
