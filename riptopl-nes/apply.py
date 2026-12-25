#!/usr/bin/env python3
"""Hook the NES page into a RiptOPL checkout: apply.py <checkout>. Stops if any anchor is not found exactly once."""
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


shutil.copy(here / 'nessupport.h', root / 'include/nessupport.h')
shutil.copy(here / 'nessupport.cpp', root / 'src/sources/nessupport.cpp')

edit('include/iosupport.h', (
    "    MMCE_MODE1, // mmce1: (Slot 2); appended last so existing mode values don't shift\n",
    "    MMCE_MODE1, // mmce1: (Slot 2); appended last so existing mode values don't shift\n"
    "    NES_MODE,   // NES/*.nes from every device (nessupport.h); appended for the same reason\n"))
edit('ps2.yaml', ('src/sources/appsupport.cpp, ', 'src/sources/appsupport.cpp, src/sources/nessupport.cpp, '))

base = root / 'lng/tmpl/_base.yml'
text = base.read_text(encoding='utf-8')
base.write_text(text.rstrip('\n') + '''
- comment: Page title, the console's name.
  label: NES
  string: NES
- comment: Shown with the missing file's path.
  label: NES_ELF_MISSING
  string: "The NES emulator is missing. Copy nes.elf into the NES folder of this device."
''', encoding='utf-8', newline='\n')

edit('src/app/opl.cpp',
     ('#include "include/appsupport.h"\n', '#include "include/appsupport.h"\n#include "include/nessupport.h"\n'),
     ('        startMode = gAPPStartMode;\n',
      '        startMode = gAPPStartMode;\n'
      '    else if (mode == NES_MODE)\n'
      '        startMode = START_MODE_AUTO; // reads only devices that are started, and stays hidden without games\n'),
     ('            if (!menuHasRegisteredItems()) {\n',
      '            if (mode != NES_MODE && !menuHasRegisteredItems()) { // never land on the hidden NES page\n'),
     ('    initSupport(favGetObject(0), FAV_MODE, force_reinit);\n',
      '    initSupport(favGetObject(0), FAV_MODE, force_reinit);\n'
      '    initSupport(nesGetObject(0), NES_MODE, force_reinit);\n'
      '    list_support[NES_MODE].menuItem.visible = nesGameCount() > 0; // initSupport shows every page it starts\n'),
     ('        if (curMode != APP_MODE && curMode != FAV_MODE && !viewFlip && !ps1RetryOnly) {\n            gShouldAppsUpdate = 1;\n',
      '        if (curMode != APP_MODE && curMode != FAV_MODE && curMode != NES_MODE && !viewFlip && !ps1RetryOnly) {\n'
      '            gShouldAppsUpdate = 1;\n'
      '            // The NES page is gathered from the same devices.\n'
      '            libViewMarkDirty(NES_MODE);\n'
      '            opl_io_module_t *nesMod = &list_support[NES_MODE];\n'
      '            if (nesMod->support != NULL && nesMod->support->enabled)\n'
      '                ioPutRequestUnlessWaiting(IO_MENU_UPDATE_DEFFERED, &nesMod->support->mode);\n'),
     ('        if ((gFAVStartMode || gAllGames) && mod->support->mode != FAV_MODE)\n            loadFavourites();\n',
      '        if ((gFAVStartMode || gAllGames) && mod->support->mode != FAV_MODE && mod->support->mode != NES_MODE)\n            loadFavourites();\n'),
     ('        if (gFAVStartMode || gAllGames)\n            menuAddHint(&mod->menuItem, _STR_FAV_HINT, R3_ICON);\n',
      '        if ((gFAVStartMode || gAllGames) && mod->support->mode != NES_MODE)\n            menuAddHint(&mod->menuItem, _STR_FAV_HINT, R3_ICON);\n'))

edit('src/ui/menuitems.cpp',
     ('#include "include/appsupport.h"\n', '#include "include/appsupport.h"\n#include "include/nessupport.h"\n'),
     ('    submenu_item_t *it = &curMenu->current->item;\n\n    // Folder browsing: on a source list',
      '    if (support->mode == NES_MODE) // not kept in favourites.bin: it knows PS2, PS1 and app rows\n'
      '        return;\n\n'
      '    submenu_item_t *it = &curMenu->current->item;\n\n    // Folder browsing: on a source list'),
     ('                itemRecordRecent(support, &curMenu->current->item);\n                gsOf(support)->launch(support, launchId, configSet);\n',
      '                if (support->mode != NES_MODE)\n                    itemRecordRecent(support, &curMenu->current->item);\n                gsOf(support)->launch(support, launchId, configSet);\n'),
     ('                !(support->mode == APP_MODE && appIsReadOnly(support, row.id))) {\n',
      '                !(support->mode == APP_MODE && appIsReadOnly(support, row.id)) &&\n'
      '                !(support->mode == NES_MODE && nesIsReadOnly(row.id))) {\n'),
     ('        ps1CacheForceRefresh(support->mode);\n',
      '        ps1CacheForceRefresh(support->mode);\n        if (support->mode == NES_MODE)\n            libViewMarkDirty(NES_MODE);\n'))

edit('src/ui/menusys.cpp',
     ('        if (support->mode == APP_MODE || support->mode == HTTP_MODE)\n            return 0;\n',
      '        if (support->mode == APP_MODE || support->mode == HTTP_MODE || support->mode == NES_MODE)\n            return 0;\n'),
     ('                if (support->mode != APP_MODE && menuDeleteEverything(submenu, &row))\n',
      '                if (support->mode != APP_MODE && support->mode != NES_MODE && menuDeleteEverything(submenu, &row))\n'),
     ('    if (support->mode == APP_MODE)\n        return 4;\n', '    if (support->mode == APP_MODE || support->mode == NES_MODE)\n        return 4;\n'))

edit('src/gfx/themeelems.cpp',
     ("// The art a row's cover is: ART_PS2, ART_PS1 or ART_APP, or -1 for a folder or no list.\n",
      "// The art a row's cover is: ART_PS2, ART_PS1, ART_APP or ART_NES, or -1 for a folder or no list.\n"),
     ('       ART_PS1,\n       ART_APP };\n',
      '       ART_PS1,\n       ART_APP,\n       ART_NES }; // a portrait box like a PS2 case, without the logo band that Cover Shape trims\n'),
     ("    // Favourites also consults the record's SOURCE device: an app favourite",
      "    if (menuList->mode == NES_MODE)\n        return ART_NES;\n"
      "    // Favourites also consults the record's SOURCE device: an app favourite"),
     ('    if (art == ART_PS2) {\n        theme_elems_t *ps2 =',
      '    if (art == ART_NES) // Mixed: the page draws with the PS2 family, whose box fits\n        return elem;\n'
      '    if (art == ART_PS2) {\n        theme_elems_t *ps2 ='))
edit('src/gfx/grid.cpp', ('        case APP_MODE:\n            return GRID_GLYPH_APPS;\n', '        case APP_MODE:\n        case NES_MODE:\n            return GRID_GLYPH_APPS;\n'))
edit('src/ui/cfgtitle.cpp', ('    if (!gCfgTitlesInLists || support == NULL || support->mode == APP_MODE) {\n',
                            '    if (!gCfgTitlesInLists || support == NULL || support->mode == APP_MODE || support->mode == NES_MODE) {\n'))
texcache = (root / 'src/gfx/texcache.cpp').read_text(encoding='utf-8')
old = '    if (mode == APP_MODE && value != NULL) {\n        int src = appGetArtMode(value'
assert texcache.count(old) == 2
texcache = texcache.replace(old, '    if (mode == NES_MODE && value != NULL) {\n        int src = gsOf(list)->rowArtMode(value);\n        if (src >= 0)\n            mode = src;\n    }\n' + old)
(root / 'src/gfx/texcache.cpp').write_text(texcache, encoding='utf-8', newline='\n')
edit('include/gamesource.h', ('    virtual int sourceId(item_list_t *itemList, int id);\n',
                              '    virtual int sourceId(item_list_t *itemList, int id);\n'
                              '    // For a page gathered from other devices: the page whose storage holds this row\'s art, or -1.\n'
                              '    virtual int rowArtMode(const char *) { return -1; }\n'))

# The host tests compile pieces of the sources against their own short list of pages: tell them about the new one.
tests = '.github/scripts/'
edit(tests + 'test_auto_vmc.py', ('MMCE_MODE=13,MMCE_MODE1,IO_MENU', 'MMCE_MODE=13,MMCE_MODE1,NES_MODE=16,IO_MENU'))
edit(tests + 'test_cfg_titles.py', ('MMCE_MODE1, HTTP_MODE, MODE_COUNT };', 'MMCE_MODE1, HTTP_MODE, NES_MODE, MODE_COUNT };'))
edit(tests + 'test_explicit_art_refresh.py', ('HDD_MODE, OTHER_MODE };', 'HDD_MODE, OTHER_MODE, NES_MODE };'))
edit(tests + 'test_favorites_parity.py', ('enum { FAV_MODE = 5, FAV_KIND_VCD', 'enum { FAV_MODE = 5, NES_MODE = 16, FAV_KIND_VCD'))
edit(tests + 'test_io_queue_trims.py', ('#define FAV_MODE 11\n#define MODE_COUNT 12\n', '#define FAV_MODE 11\n#define NES_MODE 12\n#define MODE_COUNT 13\n'),
     ('static int libViewPending(int mode) { (void)mode; return pendingView; }\n',
      'static int libViewPending(int mode) { (void)mode; return pendingView; }\nstatic void libViewMarkDirty(int mode) { (void)mode; }\n'))
edit(tests + 'test_legacy_parity_885_898.py', ('ETH_MODE = 7, FAV_MODE, HDD_MODE,', 'ETH_MODE = 7, FAV_MODE, HDD_MODE, NES_MODE,'))
edit(tests + 'test_ripps2_game_manage.py', ('HTTP_MODE, MMCE_MODE, MODE_COUNT };', 'HTTP_MODE, MMCE_MODE, NES_MODE, MODE_COUNT };'))
edit(tests + 'test_ripps2_all_games.py', ("assert 'if (gFAVStartMode || gAllGames)\\n ", "assert 'if ((gFAVStartMode || gAllGames) && mod->support->mode != NES_MODE)\\n "))
print('NES page added')
