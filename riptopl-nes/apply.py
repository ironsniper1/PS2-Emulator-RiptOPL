#!/usr/bin/env python3
"""Hook the console pages (NES, SNES, Genesis and GameBoy) into a RiptOPL checkout: apply.py <checkout>. Stops if any anchor is not found exactly once."""
from pathlib import Path
import shutil
import sys

root = Path(sys.argv[1])
here = Path(__file__).resolve().parent


def edit(path, *pairs):
    f = root / path
    text = f.read_text(encoding='utf-8')
    for old, new in pairs:
        assert text.count(old) == 1, f'{path}: {text.count(old)} matches for {old!r}'
        text = text.replace(old, new)
    f.write_text(text, encoding='utf-8', newline='\n')


shutil.copy(here / 'romsupport.h', root / 'include/romsupport.h')
shutil.copy(here / 'romsupport.cpp', root / 'src/sources/romsupport.cpp')

edit('include/iosupport.h', (
    "    MMCE_MODE1, // mmce1: (Slot 2); appended last so existing mode values don't shift\n",
    "    MMCE_MODE1, // mmce1: (Slot 2); appended last so existing mode values don't shift\n"
    "    NES_MODE,   // NES/*.nes from every device (romsupport.h); appended for the same reason\n"
    "    SNES_MODE,  // SNES/*.sfc and *.smc, likewise\n"
    "    GENESIS_MODE, // GENESIS/*.md, *.gen, *.smd and *.bin, likewise\n"
    "    GB_MODE,      // GB/*.gb and *.gbc, likewise; the last of the console pages\n"),
     ('    MODE_COUNT\n};\n', '    MODE_COUNT\n};\n\n// A console page, gathered from the other devices\n'
      'static inline int isRomMode(int mode) { return mode >= NES_MODE && mode <= GB_MODE; }\n'))
edit('ps2.yaml', ('src/sources/appsupport.cpp, ', 'src/sources/appsupport.cpp, src/sources/romsupport.cpp, '))

base = root / 'lng/tmpl/_base.yml'
text = base.read_text(encoding='utf-8')
base.write_text(text.rstrip('\n') + '''
- comment: Page title, the console's name.
  label: NES
  string: NES
- comment: Shown with the missing file's path.
  label: NES_ELF_MISSING
  string: "The NES emulator is missing. Copy nes.elf into the NES folder of this device."
- comment: Page title, the console's name.
  label: SNES
  string: SNES
- comment: Shown with the missing file's path.
  label: SNES_ELF_MISSING
  string: "The SNES emulator is missing. Copy snes.elf into the SNES folder of this device."
- comment: Page title, the console's name (Mega Drive outside North America).
  label: GENESIS
  string: Genesis
- comment: Shown with the missing file's path.
  label: GENESIS_ELF_MISSING
  string: "The Genesis emulator is missing. Copy genesis.elf into the GENESIS folder of this device."
- comment: Page title, the console's name.
  label: GB
  string: GameBoy
- comment: Shown with the missing file's path.
  label: GB_ELF_MISSING
  string: "The Game Boy emulator is missing. Copy gb.elf into the GB folder of this device."
''', encoding='utf-8', newline='\n')

edit('src/app/opl.cpp',
     ('#include "include/appsupport.h"\n', '#include "include/appsupport.h"\n#include "include/romsupport.h"\n'),
     ('        startMode = gAPPStartMode;\n',
      '        startMode = gAPPStartMode;\n'
      '    else if (isRomMode(mode))\n'
      '        startMode = START_MODE_AUTO; // reads only devices that are started, and stays hidden without games\n'),
     ('            if (!menuHasRegisteredItems()) {\n',
      '            if (!isRomMode(mode) && !menuHasRegisteredItems()) { // never land on a hidden console page\n'),
     ('    initSupport(favGetObject(0), FAV_MODE, force_reinit);\n',
      '    initSupport(favGetObject(0), FAV_MODE, force_reinit);\n'
      '    for (int mode = NES_MODE; mode <= GB_MODE; mode++) {\n'
      '        initSupport(romGetObject(mode, 0), mode, force_reinit);\n'
      '        list_support[mode].menuItem.visible = romGameCount(mode) > 0; // initSupport shows every page it starts\n'
      '    }\n'),
     ('        if (curMode != APP_MODE && curMode != FAV_MODE && !viewFlip && !ps1RetryOnly) {\n            gShouldAppsUpdate = 1;\n',
      '        if (curMode != APP_MODE && curMode != FAV_MODE && !isRomMode(curMode) && !viewFlip && !ps1RetryOnly) {\n'
      '            gShouldAppsUpdate = 1;\n'
      '            // The console pages are gathered from the same devices.\n'
      '            for (int romMode = NES_MODE; romMode <= GB_MODE; romMode++) {\n'
      '                opl_io_module_t *romMod = &list_support[romMode];\n'
      '                libViewMarkDirty(romMode);\n'
      '                if (romMod->support != NULL && romMod->support->enabled)\n'
      '                    ioPutRequestUnlessWaiting(IO_MENU_UPDATE_DEFFERED, &romMod->support->mode);\n'
      '            }\n'),
     ('        if ((gFAVStartMode || gAllGames) && mod->support->mode != FAV_MODE)\n            loadFavourites();\n',
      '        if ((gFAVStartMode || gAllGames) && mod->support->mode != FAV_MODE && !isRomMode(mod->support->mode))\n            loadFavourites();\n'),
     ('        if (gFAVStartMode || gAllGames)\n            menuAddHint(&mod->menuItem, _STR_FAV_HINT, R3_ICON);\n',
      '        if ((gFAVStartMode || gAllGames) && !isRomMode(mod->support->mode))\n            menuAddHint(&mod->menuItem, _STR_FAV_HINT, R3_ICON);\n'))

edit('src/ui/menuitems.cpp',
     ('#include "include/appsupport.h"\n', '#include "include/appsupport.h"\n#include "include/romsupport.h"\n'),
     ('    submenu_item_t *it = &curMenu->current->item;\n\n    // Folder browsing: on a source list',
      '    if (isRomMode(support->mode)) // not kept in favourites.bin: it knows PS2, PS1 and app rows\n'
      '        return;\n\n'
      '    submenu_item_t *it = &curMenu->current->item;\n\n    // Folder browsing: on a source list'),
     ('                itemRecordRecent(support, &curMenu->current->item);\n                gsOf(support)->launch(support, launchId, configSet);\n',
      '                if (!isRomMode(support->mode))\n                    itemRecordRecent(support, &curMenu->current->item);\n                gsOf(support)->launch(support, launchId, configSet);\n'),
     ('                !(support->mode == APP_MODE && appIsReadOnly(support, row.id))) {\n',
      '                !(support->mode == APP_MODE && appIsReadOnly(support, row.id)) &&\n'
      '                !(isRomMode(support->mode) && romIsReadOnly(support->mode, row.id))) {\n'),
     ('        ps1CacheForceRefresh(support->mode);\n',
      '        ps1CacheForceRefresh(support->mode);\n        if (isRomMode(support->mode))\n            libViewMarkDirty(support->mode);\n'))

edit('src/ui/menusys.cpp',
     ('        if (support->mode == APP_MODE || support->mode == HTTP_MODE)\n            return 0;\n',
      '        if (support->mode == APP_MODE || support->mode == HTTP_MODE || isRomMode(support->mode))\n            return 0;\n'),
     ('                if (support->mode != APP_MODE && menuDeleteEverything(submenu, &row))\n',
      '                if (support->mode != APP_MODE && !isRomMode(support->mode) && menuDeleteEverything(submenu, &row))\n'),
     ('    if (support->mode == APP_MODE)\n        return 4;\n', '    if (support->mode == APP_MODE || isRomMode(support->mode))\n        return 4;\n'))

edit('src/gfx/themeelems.cpp',
     ("// The art a row's cover is: ART_PS2, ART_PS1 or ART_APP, or -1 for a folder or no list.\n",
      "// The art a row's cover is: ART_PS2, ART_PS1, ART_APP, ART_NES or ART_SNES, or -1 for a folder or no list.\n"),
     ('       ART_PS1,\n       ART_APP };\n',
      '       ART_PS1,\n       ART_APP,\n       ART_NES, // NES and Genesis: a portrait box like a PS2 case, without the logo band that Cover Shape trims\n'
      '       ART_SNES }; // SNES boxes are mostly wider than high and Game Boy ones square: drawn in the square app box\n'),
     ("    // Favourites also consults the record's SOURCE device: an app favourite",
      "    if (isRomMode(menuList->mode))\n        return menuList->mode == NES_MODE || menuList->mode == GENESIS_MODE ? ART_NES : ART_SNES;\n"
      "    // Favourites also consults the record's SOURCE device: an app favourite"),
     ('    int isApp = art == ART_APP;\n', '    int isApp = art == ART_APP || art == ART_SNES;\n'),
     ('    if (art == ART_PS2) {\n        theme_elems_t *ps2 =',
      '    if (art == ART_NES) // Mixed: the page draws with the PS2 family, whose box fits\n        return elem;\n'
      '    if (art == ART_PS2) {\n        theme_elems_t *ps2 ='))
edit('src/gfx/grid.cpp', ('        case APP_MODE:\n            return GRID_GLYPH_APPS;\n', '        case APP_MODE:\n        case NES_MODE:\n        case SNES_MODE:\n        case GENESIS_MODE:\n        case GB_MODE:\n            return GRID_GLYPH_APPS;\n'))
edit('src/ui/cfgtitle.cpp', ('    if (!gCfgTitlesInLists || support == NULL || support->mode == APP_MODE) {\n',
                            '    if (!gCfgTitlesInLists || support == NULL || support->mode == APP_MODE || isRomMode(support->mode)) {\n'))
texcache = (root / 'src/gfx/texcache.cpp').read_text(encoding='utf-8')
old = '    if (mode == APP_MODE && value != NULL) {\n        int src = appGetArtMode(value'
assert texcache.count(old) == 2
texcache = texcache.replace(old, '    if (isRomMode(mode) && value != NULL) {\n        int src = gsOf(list)->rowArtMode(value);\n        if (src >= 0)\n            mode = src;\n    }\n' + old)
(root / 'src/gfx/texcache.cpp').write_text(texcache, encoding='utf-8', newline='\n')
edit('include/gamesource.h', ('    virtual int sourceId(item_list_t *itemList, int id);\n',
                              '    virtual int sourceId(item_list_t *itemList, int id);\n'
                              '    // For a page gathered from other devices: the page whose storage holds this row\'s art, or -1.\n'
                              '    virtual int rowArtMode(const char *) { return -1; }\n'))

# The host tests compile pieces of the sources against their own short list of pages: tell them about the new ones.
tests = '.github/scripts/'
is_rom = 'static inline int isRomMode(int mode) { return mode >= NES_MODE && mode <= GB_MODE; }\n'
edit(tests + 'test_auto_vmc.py', ('MMCE_MODE=13,MMCE_MODE1,IO_MENU', 'MMCE_MODE=13,MMCE_MODE1,NES_MODE=16,SNES_MODE,GENESIS_MODE,GB_MODE,IO_MENU'),
     ('enum {IO_ERR_IO_BLOCKED=-5,IO_OK=0};\n', 'enum {IO_ERR_IO_BLOCKED=-5,IO_OK=0};\n' + is_rom))
edit(tests + 'test_cfg_titles.py', ('MMCE_MODE1, HTTP_MODE, MODE_COUNT };\n', 'MMCE_MODE1, HTTP_MODE, NES_MODE, SNES_MODE, GENESIS_MODE, GB_MODE, MODE_COUNT };\n' + is_rom))
edit(tests + 'test_explicit_art_refresh.py', ('HDD_MODE, OTHER_MODE };\n', 'HDD_MODE, OTHER_MODE, NES_MODE, SNES_MODE, GENESIS_MODE, GB_MODE };\n' + is_rom))
edit(tests + 'test_favorites_parity.py', ('enum { FAV_MODE = 5, FAV_KIND_VCD', 'enum { NES_MODE = 16, SNES_MODE, GENESIS_MODE, GB_MODE };\n' + is_rom + 'enum { FAV_MODE = 5, FAV_KIND_VCD'))
edit(tests + 'test_io_queue_trims.py', ('#define FAV_MODE 11\n#define MODE_COUNT 12\n', '#define FAV_MODE 11\n#define NES_MODE 12\n#define SNES_MODE 13\n#define GENESIS_MODE 14\n#define GB_MODE 15\n#define MODE_COUNT 16\n' + is_rom),
     ('static int libViewPending(int mode) { (void)mode; return pendingView; }\n',
      'static int libViewPending(int mode) { (void)mode; return pendingView; }\nstatic void libViewMarkDirty(int mode) { (void)mode; }\n'))
edit(tests + 'test_legacy_parity_885_898.py', ('ETH_MODE = 7, FAV_MODE, HDD_MODE,', 'ETH_MODE = 7, FAV_MODE, HDD_MODE, NES_MODE, SNES_MODE, GENESIS_MODE, GB_MODE,'),
     ('struct base_game_info_t { int id; };\nstruct item_list_t { int mode = ETH_MODE', is_rom + 'struct base_game_info_t { int id; };\nstruct item_list_t { int mode = ETH_MODE'))
edit(tests + 'test_ripps2_game_manage.py', ('HTTP_MODE, MMCE_MODE, MODE_COUNT };\n', 'HTTP_MODE, MMCE_MODE, NES_MODE, SNES_MODE, GENESIS_MODE, GB_MODE, MODE_COUNT };\n' + is_rom))
edit(tests + 'test_ripps2_all_games.py', ("assert 'if (gFAVStartMode || gAllGames)\\n ", "assert 'if ((gFAVStartMode || gAllGames) && !isRomMode(mod->support->mode))\\n "))
print('NES, SNES, Genesis and GameBoy pages added')
