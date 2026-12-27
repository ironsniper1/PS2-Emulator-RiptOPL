/* PS2 front end. Works like POPS: it is started once per game by a launcher and has no menu of its own.
 *
 *   genesis.elf <game.md> [-k] [-r=<elf>]
 *     <game.md>   full path, or a bare name looked up beside genesis.elf
 *     -k          keep the I/O processor as the launcher left it (drives stay mounted, any device works)
 *     -r=<elf>    program to go back to on exit; without it, the PS2 browser
 *
 * With no arguments, a copy named after a game ("Game.ELF") runs "Game.md", ".gen", ".bin" or ".smd" from the same folder,
 * the way POPSTARTER does. Without -k the I/O processor is reset and USB and memory card drivers are loaded here.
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

#include "../gen.h"

#define PATH_LEN     300
#define AUDIO_TARGET (GEN_AUDIO_RATE / 60 * 4 * 3) /* bytes kept queued: 3 frames */

#define IRX(name) extern unsigned char name##_irx[]; extern unsigned int size_##name##_irx
IRX(iomanX); IRX(fileXio); IRX(sio2man); IRX(mcman); IRX(mcserv); IRX(padman);
IRX(usbd); IRX(bdm); IRX(bdmfs_fatfs); IRX(usbmass_bd); IRX(libsd); IRX(audsrv);
#define LOAD(name) SifExecModuleBuffer(name##_irx, size_##name##_irx, 0, NULL, &irx_result)
static int irx_result;

static char rom_path[PATH_LEN], save_path[PATH_LEN], return_elf[PATH_LEN];
static int keep_iop, other_ext;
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
    else if (strcasecmp(base_name(self), "genesis.elf") != 0) {
        const char *dot = strrchr(base_name(self), '.');
        if (dot)
            snprintf(rom_path, sizeof(rom_path) - 2, "%.*s.md", (int)(dot - self), self); /* -2: room for longer ones */
        other_ext = dot != NULL;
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

/* A B C sit in a row on the real pad: Square, Cross, Circle. X Y Z above them: L1, Triangle, R1. */
static u32 to_gen(int h)
{
    u32 r = 0;
    if (h & PAD_SQUARE) r |= GEN_PAD_A;
    if (h & PAD_CROSS) r |= GEN_PAD_B;
    if (h & PAD_CIRCLE) r |= GEN_PAD_C;
    if (h & (PAD_L1 | PAD_L2)) r |= GEN_PAD_X;
    if (h & PAD_TRIANGLE) r |= GEN_PAD_Y;
    if (h & (PAD_R1 | PAD_R2)) r |= GEN_PAD_Z;
    if (h & PAD_SELECT) r |= GEN_PAD_MODE;
    if (h & PAD_START) r |= GEN_PAD_START;
    /* a real pad cannot press opposite directions, and some games misbehave if it happens */
    if (h & PAD_UP) r |= GEN_PAD_UP;
    else if (h & PAD_DOWN) r |= GEN_PAD_DOWN;
    if (h & PAD_LEFT) r |= GEN_PAD_LEFT;
    else if (h & PAD_RIGHT) r |= GEN_PAD_RIGHT;
    return r;
}
/* ---- errors ---- */
static void fail(const char *what, const char *detail)
{
    init_scr();
    scr_printf("\n\n\n    Genesis: %s\n\n    %s\n\n    Press START to go back.\n", what, detail);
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

static int open_rom(void)
{
    static const char *const exts[] = {"md", "gen", "bin", "smd"};
    char *ext = strrchr(rom_path, '.');
    int fd = open(rom_path, O_RDONLY);

    /* Started as a renamed copy: the game may have any of the extensions */
    for (int i = 0; fd < 0 && other_ext && i < 4; i++) {
        strcpy(ext + 1, exts[i]);
        fd = open(rom_path, O_RDONLY);
    }
    return fd;
}

static int load_rom(void)
{
    int fd = -1, size, got;

    /* After a reset the USB drive takes a few seconds to appear */
    for (int i = 0; i < (keep_iop ? 1 : 50); i++) {
        if ((fd = open_rom()) >= 0)
            break;
        DelayThread(200000);
    }
    if (fd < 0)
        fail("could not open the game", rom_path[0] ? rom_path : "No game was given. Start games from the Genesis page in RiptOPL.");
    size = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    if (size <= 0 || size > GEN_ROM_MAX + 512 || !(rom = memalign(64, size + 64)))
        fail("the game file is empty or too large", rom_path);
    got = read_all(fd, rom, size);
    close(fd);
    if (got != size)
        fail("could not read the whole game", rom_path);
    return size;
}

/* Battery saves: <game folder>/SAVES/<game>.srm */
static void save_locate(void)
{
    const char *name = base_name(rom_path), *dot = strrchr(name, '.');
    int dir = name - rom_path;
    char sep = dir > 0 && rom_path[dir - 1] == '\\' ? '\\' : '/';

    snprintf(save_path, sizeof(save_path), "%.*sSAVES", dir, rom_path);
    mkdir(save_path, 0777);
    snprintf(save_path, sizeof(save_path), "%.*sSAVES%c%.*s.srm", dir, rom_path, sep, (int)(dot ? dot - name : (int)strlen(name)), name);
}

static u8 *sram, *saved; /* the cartridge's memory, and what the save file holds */
static size_t sram_size;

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
    ok = read_all(fd, saved, sram_size) == (int)sram_size;
    close(fd);
    memcpy(ok ? sram : saved, ok ? saved : sram, sram_size);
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
    ok = write(fd, saved, sram_size) == (int)sram_size;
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
    if (!save_failed && !memcmp(saved, sram, sram_size))
        return 0;
    memcpy(saved, sram, sram_size);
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
static u32 vram_pixels, vram_palettes;
#define PALETTE_BYTES 512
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

    sema.max_count = 1;
    vsync_sema = CreateSema(&sema);

    gs = gsKit_init_global();
    gs->Mode = gen_is_pal() ? GS_MODE_PAL : GS_MODE_NTSC; /* European games run at 50 Hz */
    gs->Interlace = GS_INTERLACED;
    gs->Field = GS_FIELD;
    gs->Width = 640;
    gs->Height = gen_is_pal() ? 512 : 448;
    gs->PSM = GS_PSM_CT24;
    gs->ZBuffering = GS_SETTING_OFF;
    gs->DoubleBuffering = GS_SETTING_ON;
    gs->PrimAlphaEnable = GS_SETTING_OFF;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);

    memset(&tex, 0, sizeof(tex));
    tex.Width = GEN_PITCH;
    tex.Filter = GS_FILTER_LINEAR;
    vram_pixels = gsKit_vram_alloc(gs, gsKit_texture_size(GEN_PITCH, 256, GS_PSM_CT16), GSKIT_ALLOC_USERBUFFER);
    vram_palettes = gsKit_vram_alloc(gs, GEN_LINES * PALETTE_BYTES, GSKIT_ALLOC_USERBUFFER);
    gsKit_add_vsync_handler(on_vsync);
}

/* The graphics chip wants entries 8-15 and 16-23 of every 32 the other way round */
static void send_palettes(const gen_picture_t *p)
{
    static u16 out[GEN_LINES][256] __attribute__((aligned(64)));

    for (int n = 0; n < p->palette_count; n++)
        for (int i = 0; i < 256; i += 32) {
            const u16 *from = p->palettes[n] + i;
            u16 *to = out[n] + i;
            memcpy(to, from, 16);
            memcpy(to + 8, from + 16, 16);
            memcpy(to + 16, from + 8, 16);
            memcpy(to + 24, from + 24, 16);
        }
    SyncDCache(out, out[p->palette_count]);
    for (int n = 0; n < p->palette_count; n++)
        gsKit_texture_send((u32 *)out[n], 16, 16, vram_palettes + n * PALETTE_BYTES, GS_PSM_CT16, 1, GS_CLUT_PALLETE);
}

static void video_draw(void)
{
    const u64 plain = GS_SETREG_RGBAQ(0x80, 0x80, 0x80, 0x80, 0);
    gen_picture_t p;
    int y0, first, last;

    gen_picture(&p);
    while (flip) /* the other buffer is still on screen */
        WaitSema(vsync_sema);
    gsKit_clear(gs, GS_SETREG_RGBAQ(0, 0, 0, 0x80, 0));

    tex.Vram = vram_pixels;
    tex.Height = p.height;
    if (p.colours) {
        tex.PSM = GS_PSM_CT16;
        tex.VramClut = 0;
        tex.Mem = (u32 *)p.colours;
    } else {
        tex.PSM = GS_PSM_T8;
        tex.ClutPSM = GS_PSM_CT16;
        tex.Mem = (u32 *)p.pixels;
        send_palettes(&p);
    }
    gsKit_setup_tbw(&tex);
    FlushCache(0); /* quicker than looking for each line of the picture */
    gsKit_texture_send(tex.Mem, GEN_PITCH, p.height, tex.Vram, tex.PSM, tex.TBW, p.colours ? GS_CLUT_NONE : GS_CLUT_TEXTURE);

    /* Every line becomes two. The picture is as wide on the TV with 320 pixels as with 256: 584 of 640, as on a real
     * console. A picture taller than the screen loses the same at the top and bottom. */
    y0 = (int)gs->Height / 2 - p.height;
    first = y0 < 0 ? -y0 / 2 : 0;
    last = p.height - first;
    /* a piece for every change of palette */
    for (int y = first, end; y < last; y = end) {
        int left = p.colours ? 0 : GEN_LEFT;
        for (end = y + 1; end < last && (p.colours || p.line_palette[end] == p.line_palette[y]); end++)
            ;
        if (!p.colours)
            tex.VramClut = vram_palettes + p.line_palette[y] * PALETTE_BYTES;
        gsKit_prim_sprite_texture(gs, &tex, 28.0f, y0 + y * 2, left, y, 612.0f, y0 + end * 2, left + p.width, end, 1, plain);
    }
    gsKit_queue_exec(gs);
    dmaKit_wait_fast(); /* the game may draw again; the graphics chip is done well before the TV starts on this picture */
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
static volatile int audio_queued; /* what was still to be played, one frame ago */
static char audio_data[4 * (GEN_AUDIO_MAX + 8)] __attribute__((aligned(64)));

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
    struct audsrv_fmt_t fmt = {GEN_AUDIO_RATE, 16, 2};
    audio_ok = audsrv_init() == 0;
    if (!audio_ok)
        return;
    audsrv_set_format(&fmt);
    audsrv_set_volume(MAX_VOLUME);
    audio_room = audsrv_queued();
    audio_room += audsrv_available();
    audio_free = new_sema(1);
    audio_wake = new_sema(0);
    start_thread(audio_thread, stack, sizeof(stack), 30);
}

static void audio_push(void)
{
    static s16 out[2 * (GEN_AUDIO_MAX + 8)] __attribute__((aligned(64)));
    int count, want, queued;
    const s16 *pcm = gen_sound(&count);

    if (!audio_ok)
        return;
    /* The TV and the sound chip run on different clocks: a frame made 4 samples longer or shorter now and then keeps the
     * queue level */
    queued = audio_queued;
    want = queued < AUDIO_TARGET - 1000 ? count + 4 : queued > AUDIO_TARGET + 1000 ? count - 4 : count;
    if (want != count) {
        int step = ((count - 1) << 12) / (want - 1);
        for (int i = 0, at = 0; i < want; i++, at += step) {
            const s16 *p = pcm + (at >> 12) * 2;
            int part = at & 4095, more = (at >> 12) + 1 < count ? 2 : 0;
            out[i * 2] = p[0] + ((p[more] - p[0]) * part >> 12);
            out[i * 2 + 1] = p[1] + ((p[more + 1] - p[1]) * part >> 12);
        }
        pcm = out;
    }
    audio_send(pcm, want * 4);
}
int main(int argc, char *argv[])
{
    int size, next, quiet = 0, skipped = 0, draw = 1, combo = 0;
    const int LEAVE = PAD_L1 | PAD_L2 | PAD_R1 | PAD_R2 | PAD_SELECT | PAD_START;

    parse_args(argc, argv);
    start_iop();
    size = load_rom();
    if (!gen_init())
        fail("not enough memory", rom_path);
    if (!gen_load(rom, size))
        fail("this is not a valid Genesis game", rom_path);
    free(rom);

    sram = gen_sram(&sram_size);
    if (sram_size && !(saved = memalign(64, sram_size)))
        fail("not enough memory", rom_path);
    if (sram_size) {
        memcpy(saved, sram, sram_size);
        save_locate();
        save_load();
        save_start();
    }
    ChangeThreadPriority(GetThreadId(), 40);
    pads_open();
    audio_start();
    video_start();
    next = vblanks + 1;
    for (;;) {
        int held = pad_held(0), late;

        if ((held & LEAVE) == LEAVE)
            break;
        if ((held & (PAD_L3 | PAD_R3)) == (PAD_L3 | PAD_R3)) {
            if (!combo)
                gen_reset();
            combo = 1;
        } else
            combo = 0;
        gen_pad[0] = to_gen(held);
        gen_pad[1] = to_gen(pad_held(1));

        gen_frame(draw);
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
        if (sram_size) {
            if (gen_sram_written()) {
                quiet = 1;
            } else if (quiet && ++quiet > 120 && save_later())
                quiet = 0;
        }
    }
    audio_stop();
    if (sram_size && !save_now())
        fail("the save could not be written", save_path);
    leave();
    return 0;
}
