#ifndef __NES_SUPPORT_H
#define __NES_SUPPORT_H

#include "include/gamesource.h"

// The NES page: every NES/*.nes on every started device, run by NES/nes.elf from the same device. The page is
// registered but hidden while there are no games, so it appears and disappears with them.

constexpr int NES_NAME_MAX = 160; // longest file name listed, without ".nes": the launch arguments share 256 bytes
#define NES_FOLDER   "NES"
#define NES_ELF_NAME "nes.elf"

typedef struct
{
    char name[NES_NAME_MAX + 1]; // file name without its extension: title, art key and identity
    char ext[5];                 // ".nes" as the file spells it
    short int mode;              // the device page it was found through
} nes_game_t;

class NesSource: public GameSource
{
public:
    NesSource();

    void init(item_list_t *itemList) override;
    int needsUpdate(item_list_t *itemList) override;
    int update(item_list_t *itemList) override;
    int count(item_list_t *itemList) override;
    char *name(item_list_t *itemList, int id) override;
    int nameLength(item_list_t *itemList, int id) override;
    char *startup(item_list_t *itemList, int id) override;
    void deleteGame(item_list_t *itemList, int id) override;
    void rename(item_list_t *itemList, int id, char *newName) override;
    void launch(item_list_t *itemList, int id, config_set_t *configSet) override;
    config_set_t *config(item_list_t *itemList, int id) override;
    int image(item_list_t *itemList, char *folder, int isRelative, char *value, char *suffix, GSTEXTURE *resultTex, short psm) override;
    int textId(item_list_t *itemList) override;
    int iconId(item_list_t *itemList) override;
    int rowView(item_list_t *itemList, int id) override;
    int rowArtMode(const char *startup) override;
    void cleanUp(item_list_t *itemList, int exception) override;
    void shutdown(item_list_t *itemList) override;

    int gameCount() const { return count_; }
    int isReadOnly(int id) const;

private:
    void freeList();
    void scanDevice(int mode);
    int filePath(int id, char *out, int size) const;

    nes_game_t *games_ = NULL;
    int count_ = 0;
    int room_ = 0;
    volatile int dirty_ = 1;
    char dirs_[MODE_COUNT][72] = {}; // each device's NES folder, with its closing separator
};

item_list_t *nesGetObject(int initOnly);
int nesGameCount(void);                  // the page is shown only when this is not 0
int nesIsReadOnly(int id);               // 1 when the game is on a device that does not keep changes

#endif
