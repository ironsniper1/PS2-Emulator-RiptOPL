/*
  The NES page. See include/nessupport.h.

  nes.elf is started the way Ember is: the I/O processor is left running, so the drive stays mounted and any
  device OPL can list from can also be played from. Arguments: the game's path, "-k" (keep the I/O processor)
  and "-r=<elf>", the program to return to.
*/

#include "include/opl.h"
#include "include/oplint.h" // gBootElfName
#include "include/ioman.h"
#include "include/lang.h"
#include "include/system.h"
#include "include/host.h"
#include "include/textures.h"
#include "include/libview.h" // LIB_VIEW_ELF
#include "include/texcache.h"
#include "include/bdmsupport.h" // bdmIsReadOnlyPath
#include "include/supportbase.h"
#include "include/elfldr_args.h"
#include "include/nessupport.h"

#include <new>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>

// Built on first use, like every source: nothing may run before main on the EE.
static NesSource *nesInstance(void)
{
    alignas(NesSource) static unsigned char storage[sizeof(NesSource)];
    static NesSource *instance = NULL;

    if (instance == NULL)
        instance = new (storage) NesSource();
    return instance;
}

item_list_t *nesGetObject(int initOnly)
{
    if (initOnly && !nesInstance()->enabled)
        return NULL;
    return nesInstance();
}
int nesGameCount(void) { return nesInstance()->gameCount(); }
int nesIsReadOnly(int id) { return nesInstance()->isReadOnly(id); }

// Rescans follow the other devices' (menuDeferredUpdate marks this page dirty), so there is no refresh delay of its own.
NesSource::NesSource()
    : GameSource(NES_MODE, -1, MODE_FLAG_NO_COMPAT | MODE_FLAG_NO_UPDATE, MENU_MIN_INACTIVE_FRAMES, MENU_UPD_DELAY_NOUPDATE, GameSource::OMIT_PREFIX | GameSource::OMIT_GAME | GameSource::OMIT_CHECK_VMC | GameSource::CAP_ROW_VIEW)
{
}

void NesSource::init(item_list_t *itemList)
{
    LOG("NESSUPPORT Init\n");
    delay = gArtDelay;
    dirty_ = 1;
    enabled = 1;
}

int NesSource::needsUpdate(item_list_t *itemList)
{
    int update = dirty_;

    dirty_ = 0;
    if (host::library().consumeDirty(NES_MODE))
        update = 1;
    return update;
}

void NesSource::freeList()
{
    free(games_);
    games_ = NULL;
    count_ = room_ = 0;
}

void NesSource::scanDevice(int mode)
{
    item_list_t *device = host::app().page(mode);
    char path[sizeof(dirs_[0])];
    struct dirent *entry;
    DIR *dir;

    dirs_[mode][0] = '\0';
    // HTTP is a catalogue without a file system; its prefix is another device's
    if (mode == NES_MODE || mode == HTTP_MODE || device == NULL || !device->enabled || !gsOf(device)->hasPrefix())
        return;
    const char *prefix = gsOf(device)->prefix(device);
    if (prefix == NULL || prefix[0] == '\0') // no device there: a bare "NES" would name OPL's own folder (#253)
        return;

    // "mass0:NES" -> "mass0:/NES": nes.elf derives its own folder from this path
    const char *colon = strchr(prefix, ':');
    const char *root = (colon != NULL && colon[1] != '/' && colon[1] != '\\') ? "/" : "";
    int devLen = colon != NULL ? (int)(colon - prefix) + 1 : 0;
    if ((unsigned int)snprintf(path, sizeof(path), "%.*s%s%s%s", devLen, prefix, root, prefix + devLen, NES_FOLDER) >= sizeof(path) - 1)
        return;
    if ((dir = opendir(path)) == NULL)
        return;
    snprintf(dirs_[mode], sizeof(dirs_[mode]), "%s%c", path, mode == ETH_MODE ? '\\' : '/');

    while ((entry = readdir(dir)) != NULL) {
        int len = (int)strlen(entry->d_name) - 4;
        if (len <= 0 || len > NES_NAME_MAX || entry->d_name[0] == '.' || entry->d_type == DT_DIR ||
            strcasecmp(entry->d_name + len, ".nes") != 0)
            continue;
        if (count_ == room_) {
            int room = room_ ? room_ * 2 : 64;
            nes_game_t *grown = static_cast<nes_game_t *>(realloc(games_, room * sizeof(nes_game_t)));
            if (grown == NULL) {
                LOG("NESSUPPORT out of memory after %d games\n", count_);
                break;
            }
            games_ = grown;
            room_ = room;
        }
        nes_game_t *game = &games_[count_++];
        snprintf(game->name, sizeof(game->name), "%.*s", len, entry->d_name);
        snprintf(game->ext, sizeof(game->ext), "%s", entry->d_name + len);
        game->mode = mode;
    }
    closedir(dir);
}

int NesSource::update(item_list_t *itemList)
{
    // The art worker looks games up in the list that is about to be freed
    cacheAbortMmceImageLoadsTimed(500);
    (void)cacheCancelPendingImageLoadsTimed(500);

    freeList();
    for (int mode = 0; mode < MODE_COUNT; mode++)
        scanDevice(mode);

    // The page exists only while there is something on it
    if (owner != NULL)
        static_cast<opl_io_module_t *>(owner)->menuItem.visible = count_ > 0;
    LOG("NESSUPPORT %d games\n", count_);
    return count_;
}

int NesSource::count(item_list_t *itemList) { return count_; }

char *NesSource::name(item_list_t *itemList, int id)
{
    return id >= 0 && id < count_ ? games_[id].name : const_cast<char *>("");
}
int NesSource::nameLength(item_list_t *itemList, int id) { return NES_NAME_MAX + 1; }
char *NesSource::startup(item_list_t *itemList, int id) { return name(itemList, id); }

int NesSource::filePath(int id, char *out, int size) const
{
    if (id < 0 || id >= count_)
        return 0;
    const nes_game_t *game = &games_[id];
    return snprintf(out, size, "%s%s%s", dirs_[game->mode], game->name, game->ext) < size;
}

int NesSource::isReadOnly(int id) const
{
    char path[256];
    return filePath(id, path, sizeof(path)) && bdmIsReadOnlyPath(path);
}

void NesSource::deleteGame(item_list_t *itemList, int id)
{
    char path[256];

    // The save in NES/SAVES stays: it is the player's, and a new copy of the game picks it up again
    if (filePath(id, path, sizeof(path)))
        unlink(path);
    dirty_ = 1;
}

void NesSource::rename(item_list_t *itemList, int id, char *newName)
{
    char from[256], to[256];

    if (!filePath(id, from, sizeof(from)) || newName[0] == '\0' || strlen(newName) > (size_t)NES_NAME_MAX)
        return;
    const nes_game_t *game = &games_[id];
    const char *dir = dirs_[game->mode];
    const char sep = game->mode == ETH_MODE ? '\\' : '/';

    if (snprintf(to, sizeof(to), "%s%s%s", dir, newName, game->ext) >= (int)sizeof(to))
        return;
    if (::rename(from, to) == 0) {
        // The save is named after the game
        snprintf(from, sizeof(from), "%sSAVES%c%s.sav", dir, sep, game->name);
        snprintf(to, sizeof(to), "%sSAVES%c%s.sav", dir, sep, newName);
        ::rename(from, to);
    }
    dirty_ = 1;
}

void NesSource::launch(item_list_t *itemList, int id, config_set_t *configSet)
{
    char game[256], elf[128], back[8 + sizeof(gBootDir) + sizeof(gBootElfName)];
    char keep[] = "-k";
    char *argv[4];
    int argc = 0;

    if (!filePath(id, game, sizeof(game))) {
        host::ui().msgBox(_l(_STR_ERR_FILE_INVALID), 0, NULL);
        return;
    }
    snprintf(elf, sizeof(elf), "%s%s", dirs_[games_[id].mode], NES_ELF_NAME);
    int fd = open(elf, O_RDONLY);
    if (fd < 0) {
        host::ui().missingFile(_l(_STR_NES_ELF_MISSING), elf);
        return;
    }
    close(fd);

    argv[argc++] = elf;
    argv[argc++] = game;
    argv[argc++] = keep;
    if (!elfldrArgsFit(elf, argc, argv, NULL, NULL)) {
        host::ui().msgBox(_l(_STR_ERR_FILE_INVALID), 0, NULL);
        return;
    }
    // Return to OPL on exit when its path is known and still fits. pfs: is a mount, not a lasting name.
    if (gBootElfName[0] != '\0' && gBootDir[0] != '\0' && strncasecmp(gBootDir, "pfs", 3) != 0) {
        const char last = gBootDir[strlen(gBootDir) - 1];
        const char *join = (last == '/' || last == '\\') ? "" : (strchr(gBootDir, '\\') != NULL ? "\\" : "/");
        snprintf(back, sizeof(back), "-r=%s%s%s", gBootDir, join, gBootElfName);
        argv[argc] = back;
        if (elfldrArgsFit(elf, argc + 1, argv, NULL, NULL))
            argc++;
    }

    // Everything used below is on the stack: deinit frees the list. The mounts stay, the controller
    // session ends (nes.elf opens its own), as for an ordinary app that keeps the I/O processor.
    host::app().deinit(UNMOUNT_EXCEPTION | KEEPIOP_EXCEPTION | APP_PAD_END_EXCEPTION, IO_MODE_SELECTED_ALL_SPARE);
    if (sysLoadELFKeepIOP(elf, "", argc, argv) < 0)
        exit(0); // the menu is already gone
}

config_set_t *NesSource::config(item_list_t *itemList, int id)
{
    char path[256], size[16];
    config_set_t *config;

    if (!filePath(id, path, sizeof(path)) || (config = configAlloc(0, NULL, NULL)) == NULL)
        return NULL;
    configSetStr(config, CONFIG_ITEM_NAME, games_[id].name);
    configSetStr(config, CONFIG_ITEM_LONGNAME, games_[id].name);
    configSetStr(config, CONFIG_ITEM_STARTUP, path);
    configSetStr(config, CONFIG_ITEM_MEDIA, "NES");
    configSetStr(config, CONFIG_ITEM_FORMAT, "NES");
    float mb = 0.0f;
    if (sbConfigStatSizeEnabled()) {
        int fd = open(path, O_RDONLY);
        if (fd >= 0) {
            mb = lseek(fd, 0, SEEK_END) / (1024.0f * 1024.0f);
            close(fd);
        }
    }
    snprintf(size, sizeof(size), "%.2f", mb);
    configSetStr(config, CONFIG_ITEM_SIZE, size);
    return config;
}

int NesSource::rowArtMode(const char *startup)
{
    for (int i = 0; startup != NULL && i < count_; i++)
        if (!strcmp(games_[i].name, startup))
            return games_[i].mode;
    return -1;
}

// ART/<game name>_COV.png and so on, on the device the game is on
int NesSource::image(item_list_t *itemList, char *folder, int isRelative, char *value, char *suffix, GSTEXTURE *resultTex, short psm)
{
    if (!isRelative) { // a theme's own picture, not a game's
        char path[256];
        snprintf(path, sizeof(path), "%s%s_%s", folder, value, suffix);
        return texDiscoverArt(resultTex, path);
    }
    int mode = rowArtMode(value);
    return mode < 0 ? -1 : oplGetAppImageByMode(mode, folder, isRelative, value, suffix, resultTex, psm);
}

int NesSource::textId(item_list_t *itemList) { return _STR_NES; }
int NesSource::iconId(item_list_t *itemList) { return APP_ICON; }
int NesSource::rowView(item_list_t *itemList, int id) { return LIB_VIEW_ELF; } // neither a PS2 nor a PS1 disc

// These may be called without init()
void NesSource::cleanUp(item_list_t *itemList, int exception)
{
    if (enabled)
        freeList();
}
void NesSource::shutdown(item_list_t *itemList)
{
    if (enabled)
        freeList();
}
