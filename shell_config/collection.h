/*
 * collection.h - shell settings, Content tree and game/program scanner.
 */

#ifndef CD_COLLECTION_H
#define CD_COLLECTION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#include "path_util.h"

#define COLLECTION_MAX_SHORTCUTS 64

typedef enum ShellLanguage {
    SHELL_LANG_AUTO = 0,
    SHELL_LANG_RU = 1,
    SHELL_LANG_EN = 2
} ShellLanguage;

typedef struct ShellSettings {
    wchar_t window_title[CD_NAME_CHARS];
    wchar_t install_dir[CD_PATH_CHARS];
    bool create_folders_auto;
    bool play_music;
    /* [Shell] DarkMode: 1 - dark UI theme (default), 0 - light UI theme. */
    bool dark_mode;
    ShellLanguage language;
    /* [Shell] Publisher: default publisher of the collection ("" = not set). */
    wchar_t publisher[CD_NAME_CHARS];
    wchar_t ini_path[CD_PATH_CHARS];
} ShellSettings;

void shell_settings_defaults(ShellSettings *settings);
bool shell_settings_load(ShellSettings *settings, const wchar_t *exe_dir,
                         const wchar_t *exe_name);

typedef enum CollectionItemType {
    ITEM_TYPE_RAR = 0,
    ITEM_TYPE_EXE = 1
} CollectionItemType;

typedef struct GameShortcut {
    wchar_t *name;
    wchar_t *exefile;
    wchar_t *icon;
    wchar_t *args;
    wchar_t *wrkdir;
    /* [Icons] DesktopN= / StartMenuN=, inherited from [System] when absent. */
    bool desktop;
    bool start_menu;
} GameShortcut;

typedef struct GameItem {
    CollectionItemType type;
    wchar_t file_path[CD_PATH_CHARS];
    wchar_t folder[CD_PATH_CHARS];
    wchar_t file_name[CD_NAME_CHARS];
    wchar_t base_name[CD_NAME_CHARS];
    wchar_t title[CD_NAME_CHARS];
    wchar_t ini_path[CD_PATH_CHARS];
    wchar_t cover_path[CD_PATH_CHARS];
    wchar_t reg_path[CD_PATH_CHARS];
    wchar_t reg_file[512];          /* [System] RegFile=<file>             */
    wchar_t publisher[CD_NAME_CHARS];  /* [System] Publisher=<name>        */

    uint64_t size_bytes;
    bool size_from_disk;
    bool has_size_mb;
    bool installed;

    /* [System] values, also present for EXE items where applicable. */
    wchar_t args[512];
    wchar_t work_dir[512];
    wchar_t run_after[512];
    wchar_t run_after_par[512];
    wchar_t run_after_dir[512];
    bool run_after_is_reg;
    /* [System] Desktop= / StartMenu=: default for every [Icons] entry. */
    bool desktop;
    bool start_menu;

    GameShortcut *shortcuts;
    size_t shortcut_count;
} GameItem;

typedef struct GameList {
    GameItem *items;
    size_t count;
    size_t capacity;
} GameList;

typedef struct CollectionFolder {
    wchar_t path[CD_PATH_CHARS];
    wchar_t name[CD_NAME_CHARS];
    struct CollectionFolder *parent;
    struct CollectionFolder *first_child;
    struct CollectionFolder *next_sibling;
} CollectionFolder;

typedef struct Collection {
    wchar_t exe_dir[CD_PATH_CHARS];
    wchar_t content_dir[CD_PATH_CHARS];
    CollectionFolder *root;
    bool content_exists;
} Collection;

void game_list_free(GameList *list);
void game_list_refresh_installed(GameList *list, const wchar_t *install_dir,
                                 bool create_folders);

bool collection_build_tree(Collection *collection, const wchar_t *exe_dir);
void collection_tree_free(Collection *collection);
bool collection_scan_folder(const Collection *collection,
                            const wchar_t *folder,
                            const wchar_t *install_dir,
                            bool create_folders,
                            GameList *out,
                            wchar_t *error, size_t error_cap);

bool collection_is_secondary_volume(const wchar_t *file_name);
bool collection_is_first_volume(const wchar_t *file_name);
void collection_item_target_dir(const GameItem *item,
                                const wchar_t *install_dir,
                                bool create_folders,
                                wchar_t *dst, size_t cap);

#endif /* CD_COLLECTION_H */
