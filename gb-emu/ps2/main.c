/* PS2 front end. Works like POPS: it is started once per game by a launcher and has no menu of its own.
 *
 *   gb.elf <game> [-k] [-r=<elf>]
 *     <game>      a .gb or .gbc file: full path, or a bare name looked up beside gb.elf
 *     -k          keep the I/O processor as the launcher left it (drives stay mounted, any device works)
 *     -r=<elf>    program to go back to on exit; without it, the PS2 browser
 *
 * With no arguments, a copy named after a game ("Game.ELF") runs "Game.gbc" or "Game.gb" from the same folder, the way
 * POPSTARTER does. Without -k the I/O processor is reset and USB and memory card drivers are loaded here.
 *
 * In game: L1+L2+R1+R2+SELECT+START leaves (after saving), L3+R3 resets, L1 changes the colours, R1 the picture's size. */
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
#include <libcdvd.h>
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

#include "gb.h"

#define PATH_LEN     300
#define ROM_MAX      (8 * 1024 * 1024 + 512)
#define AUDIO_RATE   48000
#define GAME_RATE    47830 /* a Game Boy draws 59.73 pictures a second and a TV 59.94: this keeps the sound with the picture */
#define AUDIO_TARGET 9600  /* bytes kept queued: 3 frames */

#define IRX(name) extern unsigned char name##_irx[]; extern unsigned int size_##name##_irx
IRX(iomanX); IRX(fileXio); IRX(sio2man); IRX(mcman); IRX(mcserv); IRX(padman);
IRX(usbd); IRX(bdm); IRX(bdmfs_fatfs); IRX(usbmass_bd); IRX(libsd); IRX(audsrv);
#define LOAD(name) SifExecModuleBuffer(name##_irx, size_##name##_irx, 0, NULL, &irx_result)
static int irx_result;

static char rom_path[PATH_LEN], save_path[PATH_LEN], return_elf[PATH_LEN];
static int keep_iop, either; /* either: the game may also be a .gb */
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
    else if (strcasecmp(base_name(self), "gb.elf") != 0) {
        const char *dot = strrchr(base_name(self), '.');
        if (dot)
            snprintf(rom_path, sizeof(rom_path), "%.*s.gbc", (int)(dot - self), self);
        either = 1;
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
static char pad_buf[256] __attribute__((aligned(64)));

static void pads_open(void)
{
    padInit(0);
    padPortOpen(0, 0, pad_buf);
}

/* Held buttons (libpad's PAD_ bits), with the left stick read as the D-pad */
static int pad_held(void)
{
    struct padButtonStatus b;
    int held;

    if (padGetState(0, 0) != PAD_STATE_STABLE && padGetState(0, 0) != PAD_STATE_FINDCTP1)
        return 0;
    if (padRead(0, 0, &b) == 0)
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

static u8 to_gb(int h)
{
    u8 r = 0;
    if (h & (PAD_CROSS | PAD_CIRCLE)) r |= GB_A;
    if (h & (PAD_SQUARE | PAD_TRIANGLE)) r |= GB_B;
    if (h & PAD_SELECT) r |= GB_SELECT;
    if (h & PAD_START) r |= GB_START;
    /* a real pad cannot press opposite directions, and some games misbehave if it happens */
    if (h & PAD_UP) r |= GB_UP;
    else if (h & PAD_DOWN) r |= GB_DOWN;
    if (h & PAD_LEFT) r |= GB_LEFT;
    else if (h & PAD_RIGHT) r |= GB_RIGHT;
    return r;
}

/* ---- errors ---- */
static void fail(const char *what, const char *detail)
{
    init_scr();
    scr_printf("\n\n\n    Game Boy: %s\n\n    %s\n\n    Press START to go back.\n", what, detail);
    pads_open();
    while (!(pad_held() & PAD_START))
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
        if (either) {
            char *end = strrchr(rom_path, '.');
            strcpy(end, ".gb");
            if ((fd = open(rom_path, O_RDONLY)) >= 0)
                break;
            strcpy(end, ".gbc");
        }
        DelayThread(200000);
    }
    if (fd < 0)
        fail("could not open the game", rom_path[0] ? rom_path : "No game was given. Start games from the GameBoy page in RiptOPL.");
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

/* Seconds since 1970 from the console's clock, or 0. It keeps Japanese time whatever the user's time zone is. */
static s64 now(void)
{
    static const short before[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    sceCdCLOCK c;
    int y, m, d;
#define BCD(v) (((v) >> 4) * 10 + ((v) & 15))

    if (!sceCdReadClock(&c) || c.stat)
        return 0;
    y = BCD(c.year);
    m = BCD(c.month & 0x7F);
    d = BCD(c.day);
    if (m < 1 || m > 12 || d < 1)
        return 0;
    d += before[m - 1] - 1 + y * 365 + (y + 3) / 4 + (y % 4 == 0 && m > 2);
    return 946684800LL + (s64)d * 86400 + BCD(c.hour) * 3600 + BCD(c.minute) * 60 + BCD(c.second) - 9 * 3600;
}

/* The save file: the cartridge's RAM, then its clock if it has one */
static u8 saved[sizeof(gb_ram) + GB_CLOCK_SIZE] __attribute__((aligned(64)));

static const char *save_new(void)
{
    static char path[PATH_LEN + 4];
    snprintf(path, sizeof(path), "%s.new", save_path);
    return path;
}

static int save_read(const char *path)
{
    int fd = open(path, O_RDONLY), got;

    if (fd < 0)
        return 0;
    got = read_all(fd, saved, gb_ram_size + GB_CLOCK_SIZE);
    close(fd);
    if (got < gb_ram_size) {
        memset(saved, 0, sizeof(saved));
        return 0;
    }
    memcpy(gb_ram, saved, gb_ram_size);
    if (gb_has_clock && got >= gb_ram_size + GB_CLOCK_SIZE - 4) { /* some emulators leave out the last 4 bytes */
        memset(saved + got, 0, gb_ram_size + GB_CLOCK_SIZE - got);
        gb_clock_load(saved + gb_ram_size, now());
    }
    return 1;
}

static void save_load(void)
{
    /* Only the new file is there if power was lost just before it took the old one's place */
    if (!save_read(save_path))
        save_read(save_new());
}

static int save_write(const char *path, int size)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666), ok;
    if (fd < 0)
        return 0;
    ok = write(fd, saved, size) == size;
    return close(fd) >= 0 && ok;
}

/* Writing takes up to a third of a second on a USB drive, and many games use this memory for other things as they go. So
 * it is done by a thread that runs while the game waits for the TV. It alone uses `saved` while save_busy is set. */
static volatile int save_busy, save_failed;
static int save_wake;

static int save_size(void) { return gb_ram_size + (gb_has_clock ? GB_CLOCK_SIZE : 0); }

static int save_write_all(void)
{
    /* Written beside the old save first, so losing power half way cannot destroy it */
    if (!save_write(save_new(), save_size())) {
        unlink(save_new());
        return 0;
    }
    unlink(save_path);
    if (rename(save_new(), save_path) < 0) { /* a device that cannot rename */
        if (!save_write(save_path, save_size()))
            return 0;
        unlink(save_new());
    }
    return 1;
}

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

/* Copy what is to be written. leaving: also when only the time has changed. */
static int save_take(int leaving)
{
    if (!save_failed && !memcmp(saved, gb_ram, gb_ram_size) && !(leaving && gb_has_clock))
        return 0;
    memcpy(saved, gb_ram, gb_ram_size);
    if (gb_has_clock)
        gb_clock_save(saved + gb_ram_size, now());
    return 1;
}

/* Returns 0 when the last save is still being written */
static int save_later(void)
{
    if (save_busy)
        return 0;
    if (save_take(0)) {
        save_busy = 1;
        SignalSema(save_wake);
    }
    return 1;
}

static int save_now(void)
{
    while (save_busy)
        DelayThread(1000);
    return !save_take(1) || save_write_all();
}

/* ---- video ---- */
static GSGLOBAL *gs;
static GSTEXTURE tex;
static volatile int vblanks, flip;
static u64 flip_to; /* the finished picture, shown at the next blank */
static int vsync_sema;
static int full_size;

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

    sema.max_count = 1;
    vsync_sema = CreateSema(&sema);

    gs = gsKit_init_global();
    gs->Mode = GS_MODE_NTSC; /* the games run at 60 Hz, on PAL consoles too */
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
    tex.Width = GB_PITCH; /* only the first GB_W are drawn: the GS wants rows of 64 pixels */
    tex.Height = GB_H;
    tex.PSM = GS_PSM_CT16;
    tex.Filter = GS_FILTER_LINEAR;
    tex.Mem = (u32 *)gb_fb;
    tex.Vram = gsKit_vram_alloc(gs, gsKit_texture_size(tex.Width, tex.Height, tex.PSM), GSKIT_ALLOC_USERBUFFER);
    gsKit_add_vsync_handler(on_vsync);
}

static void video_draw(void)
{
    /* Square pixels, as on the real screen. Games use it to the very edge, which many TVs hide: so not quite the full height. */
    float w = full_size ? 533.0f : 476.0f, h = full_size ? 448.0f : 400.0f, x = (640 - w) / 2, y = (448 - h) / 2;

    while (flip) /* the other buffer is still on screen */
        WaitSema(vsync_sema);
    gsKit_clear(gs, GS_SETREG_RGBAQ(0, 0, 0, 0x80, 0));
    FlushCache(0); /* quicker than looking for each line of the picture */
    gsKit_texture_upload(gs, &tex);
    gsKit_prim_sprite_texture(gs, &tex, x, y, 0.0f, 0.0f, x + w, y + h, GB_W, GB_H, 1, GS_SETREG_RGBAQ(0x80, 0x80, 0x80, 0x80, 0));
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
static char audio_data[GB_AUDIO_MAX * 4] __attribute__((aligned(64)));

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
    struct audsrv_fmt_t fmt = {AUDIO_RATE, 16, 2};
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
    static int rate = GAME_RATE;
    int queued, want;

    if (!audio_ok)
        return;
    queued = audio_queued;
    audio_send(gb_audio, gb_audio_count * 4);
    /* The TV and the sound chip run on different clocks: stretch by up to 0.5% to keep the queue level */
    want = GAME_RATE + (AUDIO_TARGET - queued) / 26;
    if (want > GAME_RATE + 240) want = GAME_RATE + 240;
    if (want < GAME_RATE - 240) want = GAME_RATE - 240;
    if (want != rate)
        gb_set_sample_rate(rate = want);
}

int main(int argc, char *argv[])
{
    int size, err, next, quiet = 0, skipped = 0, draw = 1, combo = 0, was = 0, shades = 0;
    const int LEAVE = PAD_L1 | PAD_L2 | PAD_R1 | PAD_R2 | PAD_SELECT | PAD_START;

    parse_args(argc, argv);
    start_iop();
    size = load_rom();
    err = gb_load(rom, size);
    if (err == GB_ERR_MAPPER) {
        char text[64];
        snprintf(text, sizeof(text), "Its type is %02X. Supported: MBC1, MBC2, MBC3, MBC5, HuC1.", gb_type);
        fail("this cartridge type is not supported", text);
    } else if (err < 0)
        fail("this is not a valid Game Boy game", rom_path);

    if (gb_has_clock)
        sceCdInit(SCECdINoD);
    if (gb_battery) {
        save_locate();
        save_load();
        gb_ram_dirty = 0;
        save_start();
    }
    ChangeThreadPriority(GetThreadId(), 40);
    pads_open();
    video_start();
    audio_start();
    gb_set_sample_rate(GAME_RATE);

    next = vblanks + 1;
    for (;;) {
        int held = pad_held(), late;

        if ((held & LEAVE) == LEAVE)
            break;
        if ((held & (PAD_L3 | PAD_R3)) == (PAD_L3 | PAD_R3)) {
            if (!combo)
                gb_reset();
            combo = 1;
        } else
            combo = 0;
        if (held & ~was & PAD_L1)
            gb_set_palette(++shades);
        if (held & ~was & PAD_R1)
            full_size ^= 1;
        was = held;
        gb_pad = to_gb(held);

        gb_frame(draw);
        audio_push();
        if (draw)
            video_draw();

        /* A picture takes the TV a whole frame to show, so after a delay only leaving one out catches up. Otherwise the
         * game would stay behind the controls from then on. At most 3 in a row are left out. */
        late = vblanks - next;
        draw = late < 0 || skipped == 3;
        skipped = draw ? 0 : skipped + 1;
        if (late > 6)
            next = vblanks;
        wait_vblank(next);
        next++;

        /* Save once the game has left its RAM alone for 2 seconds. Some games never do; those save on exit. */
        if (gb_battery) {
            if (gb_ram_dirty) {
                gb_ram_dirty = 0;
                quiet = 1;
            } else if (quiet && ++quiet > 120 && save_later())
                quiet = 0;
        }
    }
    audio_stop();
    if (gb_battery && !save_now())
        fail("the save could not be written", save_path);
    leave();
    return 0;
}
