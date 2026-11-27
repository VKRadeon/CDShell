/*
 * collection.c - settings, Content tree and scanner for .rar/.exe items.
 */

#include "collection.h"
#include "ini_file.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define COLLECTION_MAX_DEPTH 32

static void collection_error(wchar_t *buf, size_t cap, const wchar_t *fmt, ...)
{
    va_list args;

    if (buf == NULL || cap == 0) {
        return;
    }
    va_start(args, fmt);
    (void)vswprintf(buf, cap, fmt, args);
    va_end(args);
    buf[cap - 1] = L'\0';
}

void shell_settings_defaults(ShellSettings *settings)
{
    if (settings == NULL) {
        return;
    }
    memset(settings, 0, sizeof *settings);
    cd_string_copy(settings->window_title,
                   sizeof settings->window_title / sizeof settings->window_title[0],
                   L"Best Games Collection");
    cd_string_copy(settings->install_dir,
                   sizeof settings->install_dir / sizeof settings->install_dir[0],
                   L"C:\\Games");
    settings->create_folders_auto = true;
    settings->play_music = true;
    settings->dark_mode = true;
    settings->language = SHELL_LANG_AUTO;
}

static bool shell_settings_apply(ShellSettings *settings, const wchar_t *path)
{
    IniFile ini;
    const wchar_t *value;

    if (!ini_file_load(&ini, path)) {
        return false;
    }
    cd_string_copy(settings->ini_path,
                   sizeof settings->ini_path / sizeof settings->ini_path[0],
                   path);

    value = ini_get(&ini, L"Shell", L"WindowTitle");
    if (value != NULL && value[0] != L'\0') {
        cd_string_copy(settings->window_title,
                       sizeof settings->window_title /
                           sizeof settings->window_title[0],
                       value);
    }

    value = ini_get(&ini, L"Shell", L"DefaultInstallDir");
    if (value != NULL && value[0] != L'\0') {
        wchar_t expanded[CD_PATH_CHARS];

        expanded[0] = L'\0';
        if (ExpandEnvironmentStringsW(value, expanded,
                                      (DWORD)(sizeof expanded /
                                              sizeof expanded[0])) != 0) {
            cd_string_copy(settings->install_dir,
                           sizeof settings->install_dir /
                               sizeof settings->install_dir[0],
                           expanded);
        } else {
            cd_string_copy(settings->install_dir,
                           sizeof settings->install_dir /
                               sizeof settings->install_dir[0],
                           value);
        }
        cd_string_trim(settings->install_dir);
        cd_string_strip_trailing_slashes(settings->install_dir);
        if (settings->install_dir[0] == L'\0') {
            cd_string_copy(settings->install_dir,
                           sizeof settings->install_dir /
                               sizeof settings->install_dir[0],
                           L"C:\\Games");
        }
    }

    settings->create_folders_auto = ini_get_bool(
        &ini, L"Shell", L"CreateFoldersAuto", settings->create_folders_auto);
    settings->play_music =
        ini_get_bool(&ini, L"Shell", L"PlayMusic", settings->play_music);
    settings->dark_mode =
        ini_get_bool(&ini, L"Shell", L"DarkMode", settings->dark_mode);

    /* Publisher is optional: an empty value leaves the ARP field blank. */
    value = ini_get(&ini, L"Shell", L"Publisher");
    if (value != NULL) {
        cd_string_copy(settings->publisher,
                       sizeof settings->publisher /
                           sizeof settings->publisher[0],
                       value);
        cd_string_trim(settings->publisher);
    }

    value = ini_get(&ini, L"Shell", L"Language");
    if (value != NULL) {
        if (_wcsicmp(value, L"ru") == 0) {
            settings->language = SHELL_LANG_RU;
        } else if (_wcsicmp(value, L"en") == 0) {
            settings->language = SHELL_LANG_EN;
        } else {
            settings->language = SHELL_LANG_AUTO;
        }
    }
    ini_file_free(&ini);
    return true;
}

/*
 * Typical autorun.ini written next to the executable when no settings file
 * exists yet.  Pure ASCII so the UTF-8 conversion below is lossless.
 */
static const wchar_t *const k_default_ini =
    L"; ---------------------------------------------------------------\n"
    L"; autorun.ini - CD Shell (autorun.exe) settings\n"
    L";\n"
    L"; This file was created automatically because no <ExeName>.ini\n"
    L"; and no autorun.ini were found next to autorun.exe.\n"
    L"; Edit the values below and restart the program.\n"
    L"; Encodings accepted by the reader: UTF-8, UTF-8 with BOM,\n"
    L"; UTF-16 LE, UTF-16 BE.  Section/key names are case-insensitive.\n"
    L"; ---------------------------------------------------------------\n"
    L"\n"
    L"[Shell]\n"
    L"\n"
    L"; Main window caption.\n"
    L"WindowTitle=Best Games Collection\n"
    L"\n"
    L"; Folder offered as the default install target.\n"
    L"; Environment variables are expanded and trailing slashes are\n"
    L"; stripped (\"%SystemDrive%\\Games\" -> \"C:\\Games\").\n"
    L"DefaultInstallDir=C:\\Games\n"
    L"\n"
    L"; 1 - unpack <BaseName>.rar into <InstallDir>\\<BaseName>\\ automatically.\n"
    L"; 0 - the target folder is chosen per archive.\n"
    L"CreateFoldersAuto=1\n"
    L"\n"
    L"; 1 - play Autorun.mp3 / Autorun.wav (next to autorun.exe) in a loop.\n"
    L"PlayMusic=1\n"
    L"\n"
    L"; 1 - dark UI theme, 0 - light UI theme.\n"
    L"DarkMode=1\n"
    L"\n"
    L"; Publisher of the collection, shown in \"Programs and Features\".\n"
    L"; Empty - the publisher field of an installation is left blank;\n"
    L"; a game .ini may override it with [System] Publisher=.\n"
    L"Publisher=\n"
    L"\n"
    L"; auto - follow the Windows UI language, ru - Russian, en - English.\n"
    L"Language=auto\n";

/* Writes k_default_ini as UTF-8 with BOM; never overwrites an existing file. */
static bool shell_settings_write_template(const wchar_t *path)
{
    HANDLE file;
    char *bytes;
    int length;
    DWORD written = 0;
    BOOL ok;

    length = WideCharToMultiByte(CP_UTF8, 0, k_default_ini, -1, NULL, 0, NULL,
                                 NULL);
    if (length <= 1) {
        return false;
    }
    bytes = (char *)malloc((size_t)length + 3);
    if (bytes == NULL) {
        return false;
    }
    bytes[0] = (char)0xEF;
    bytes[1] = (char)0xBB;
    bytes[2] = (char)0xBF;
    if (WideCharToMultiByte(CP_UTF8, 0, k_default_ini, -1, bytes + 3, length,
                            NULL, NULL) != length) {
        free(bytes);
        return false;
    }
    file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        free(bytes);
        return false;
    }
    ok = WriteFile(file, bytes, (DWORD)(length - 1) + 3, &written, NULL);
    CloseHandle(file);
    free(bytes);
    return ok != 0 && written == (DWORD)(length - 1) + 3;
}

bool shell_settings_load(ShellSettings *settings, const wchar_t *exe_dir,
                         const wchar_t *exe_name)
{
    wchar_t stem[CD_NAME_CHARS];
    wchar_t leaf[CD_NAME_CHARS + 8];
    wchar_t path[CD_PATH_CHARS];

    if (settings == NULL) {
        return false;
    }
    shell_settings_defaults(settings);
    if (exe_dir == NULL || exe_dir[0] == L'\0') {
        return false;
    }

    cd_path_stem(exe_name != NULL ? exe_name : L"autorun", stem,
                 sizeof stem / sizeof stem[0]);
    if (stem[0] != L'\0' &&
        swprintf(leaf, sizeof leaf / sizeof leaf[0], L"%ls.ini", stem) > 0 &&
        cd_path_join(path, sizeof path / sizeof path[0], exe_dir, leaf) &&
        cd_path_file_exists(path) &&
        shell_settings_apply(settings, path)) {
        return true;
    }

    if (exe_name != NULL && exe_name[0] != L'\0' &&
        swprintf(leaf, sizeof leaf / sizeof leaf[0], L"%ls.ini", exe_name) > 0 &&
        cd_path_join(path, sizeof path / sizeof path[0], exe_dir, leaf) &&
        cd_path_file_exists(path) &&
        shell_settings_apply(settings, path)) {
        return true;
    }

    if (cd_path_join(path, sizeof path / sizeof path[0], exe_dir,
                     L"autorun.ini")) {
        if (cd_path_file_exists(path)) {
            return shell_settings_apply(settings, path);
        }
        /* No settings file at all: drop the documented template next to the
         * executable and use it, so the user has a ready file to edit. */
        if (shell_settings_write_template(path)) {
            return shell_settings_apply(settings, path);
        }
    }
    return false;
}

/* ---- Content folder tree ------------------------------------------------ */

static CollectionFolder *folder_new(const wchar_t *path, const wchar_t *name,
                                    CollectionFolder *parent)
{
    CollectionFolder *folder = (CollectionFolder *)calloc(1, sizeof *folder);

    if (folder == NULL) {
        return NULL;
    }
    cd_string_copy(folder->path,
                   sizeof folder->path / sizeof folder->path[0], path);
    cd_string_copy(folder->name,
                   sizeof folder->name / sizeof folder->name[0], name);
    folder->parent = parent;
    return folder;
}

static void folder_free(CollectionFolder *folder)
{
    CollectionFolder *child;

    if (folder == NULL) {
        return;
    }
    child = folder->first_child;
    while (child != NULL) {
        CollectionFolder *next = child->next_sibling;
        folder_free(child);
        child = next;
    }
    free(folder);
}

static bool folder_add_children(CollectionFolder *folder, unsigned depth)
{
    wchar_t pattern[CD_PATH_CHARS];
    WIN32_FIND_DATAW data;
    HANDLE find;
    BOOL more;
    CollectionFolder *child;
    CollectionFolder *next;

    if (depth >= COLLECTION_MAX_DEPTH) {
        return true;
    }
    if (!cd_path_join(pattern, sizeof pattern / sizeof pattern[0],
                      folder->path, L"*")) {
        return false;
    }
    find = FindFirstFileW(pattern, &data);
    if (find == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_FILE_NOT_FOUND;
    }
    more = TRUE;
    while (more) {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
            (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0 &&
            !(data.cFileName[0] == L'.' &&
              (data.cFileName[1] == L'\0' ||
               (data.cFileName[1] == L'.' && data.cFileName[2] == L'\0')))) {
            wchar_t child_path[CD_PATH_CHARS];

            if (cd_path_join(child_path,
                             sizeof child_path / sizeof child_path[0],
                             folder->path, data.cFileName)) {
                child = folder_new(child_path, data.cFileName, folder);
                if (child == NULL) {
                    FindClose(find);
                    return false;
                }
                {
                    CollectionFolder **link = &folder->first_child;
                    while (*link != NULL &&
                           _wcsicmp((*link)->name, child->name) < 0) {
                        link = &(*link)->next_sibling;
                    }
                    child->next_sibling = *link;
                    *link = child;
                }
            }
        }
        more = FindNextFileW(find, &data);
    }
    FindClose(find);

    for (next = folder->first_child; next != NULL;
         next = next->next_sibling) {
        if (!folder_add_children(next, depth + 1)) {
            return false;
        }
    }
    return true;
}

bool collection_build_tree(Collection *collection, const wchar_t *exe_dir)
{
    if (collection == NULL) {
        return false;
    }
    memset(collection, 0, sizeof *collection);
    cd_string_copy(collection->exe_dir,
                   sizeof collection->exe_dir / sizeof collection->exe_dir[0],
                   exe_dir);
    if (!cd_path_join(collection->content_dir,
                      sizeof collection->content_dir /
                          sizeof collection->content_dir[0],
                      exe_dir, L"Content")) {
        return false;
    }
    collection->root = folder_new(collection->content_dir, L"Content", NULL);
    if (collection->root == NULL) {
        return false;
    }
    collection->content_exists = cd_path_dir_exists(collection->content_dir);
    if (!collection->content_exists) {
        return true;
    }
    (void)folder_add_children(collection->root, 0);
    return true;
}

void collection_tree_free(Collection *collection)
{
    if (collection == NULL) {
        return;
    }
    folder_free(collection->root);
    collection->root = NULL;
    collection->content_exists = false;
}

/* ---- item names, volumes and sizes ------------------------------------- */

static bool collection_part_volume(const wchar_t *file_name, bool *is_first)
{
    wchar_t stem[CD_NAME_CHARS];
    size_t n;
    size_t dot;
    size_t i;
    uint64_t value = 0;
    bool digits = false;

    if (!cd_ends_with_i(file_name, L".rar")) {
        return false;
    }
    cd_path_stem(file_name, stem, sizeof stem / sizeof stem[0]);
    n = wcslen(stem);
    dot = n;
    while (dot > 0 && stem[dot - 1] != L'.') {
        dot--;
    }
    if (dot == 0 || dot + 4 >= n) {
        return false;
    }
    if (_wcsnicmp(stem + dot, L"part", 4) != 0) {
        return false;
    }
    for (i = dot + 4; i < n; i++) {
        if (stem[i] < L'0' || stem[i] > L'9') {
            return false;
        }
        digits = true;
        if (value < 1000000u) {
            value = value * 10u + (uint64_t)(stem[i] - L'0');
        }
    }
    if (!digits) {
        return false;
    }
    if (is_first != NULL) {
        *is_first = value == 1u;
    }
    return true;
}

bool collection_is_secondary_volume(const wchar_t *file_name)
{
    bool is_first = false;

    return collection_part_volume(file_name, &is_first) && !is_first;
}

bool collection_is_first_volume(const wchar_t *file_name)
{
    bool is_first = false;

    return collection_part_volume(file_name, &is_first) && is_first;
}

static void collection_strip_part_suffix(wchar_t *stem)
{
    size_t n = wcslen(stem);
    size_t dot = n;
    size_t i;

    while (dot > 0 && stem[dot - 1] != L'.') {
        dot--;
    }
    if (dot == 0 || dot + 4 >= n) {
        return;
    }
    if (_wcsnicmp(stem + dot, L"part", 4) != 0) {
        return;
    }
    for (i = dot + 4; i < n; i++) {
        if (stem[i] < L'0' || stem[i] > L'9') {
            return;
        }
    }
    stem[dot - 1] = L'\0';
}

static void item_make_title(GameItem *item)
{
    size_t i;
    size_t len;

    cd_string_copy(item->title,
                   sizeof item->title / sizeof item->title[0],
                   item->base_name);
    for (i = 0; item->title[i] != L'\0'; i++) {
        if (item->title[i] == L'_') {
            item->title[i] = L' ';
        }
    }
    cd_string_trim(item->title);
    len = wcslen(item->title);
    if (len == 0) {
        cd_path_stem(item->file_name, item->title,
                     sizeof item->title / sizeof item->title[0]);
    }
}

static void shortcut_free(GameShortcut *shortcut)
{
    if (shortcut == NULL) {
        return;
    }
    free(shortcut->name);
    free(shortcut->exefile);
    free(shortcut->icon);
    free(shortcut->args);
    free(shortcut->wrkdir);
}

static void game_item_free(GameItem *item)
{
    size_t i;

    if (item == NULL) {
        return;
    }
    for (i = 0; i < item->shortcut_count; i++) {
        shortcut_free(&item->shortcuts[i]);
    }
    free(item->shortcuts);
    item->shortcuts = NULL;
    item->shortcut_count = 0;
}

void game_list_free(GameList *list)
{
    size_t i;

    if (list == NULL) {
        return;
    }
    for (i = 0; i < list->count; i++) {
        game_item_free(&list->items[i]);
    }
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

static bool game_list_reserve(GameList *list, size_t need)
{
    GameItem *grown;
    size_t capacity;

    if (need <= list->capacity) {
        return true;
    }
    capacity = list->capacity == 0 ? 16 : list->capacity;
    while (capacity < need) {
        if (capacity > (size_t)-1 / 2) {
            return false;
        }
        capacity *= 2;
    }
    if (capacity > (size_t)-1 / sizeof(GameItem)) {
        return false;
    }
    grown = (GameItem *)realloc(list->items, capacity * sizeof(GameItem));
    if (grown == NULL) {
        return false;
    }
    list->items = grown;
    list->capacity = capacity;
    return true;
}

static bool item_add_shortcut(GameItem *item, const wchar_t *name,
                              const wchar_t *exefile, const wchar_t *icon,
                              const wchar_t *args, const wchar_t *wrkdir,
                              bool desktop, bool start_menu)
{
    GameShortcut *grown;
    GameShortcut *shortcut;

    if (item->shortcut_count >= COLLECTION_MAX_SHORTCUTS) {
        return true;
    }
    grown = (GameShortcut *)realloc(
        item->shortcuts, (item->shortcut_count + 1) * sizeof(GameShortcut));
    if (grown == NULL) {
        return false;
    }
    item->shortcuts = grown;
    shortcut = &item->shortcuts[item->shortcut_count];
    memset(shortcut, 0, sizeof *shortcut);
    shortcut->desktop = desktop;
    shortcut->start_menu = start_menu;
    if (name != NULL && name[0] != L'\0') {
        shortcut->name = cd_wcsdup(name);
    } else if (exefile != NULL && exefile[0] != L'\0') {
        shortcut->name = cd_wcsdup(exefile);
    }
    if (exefile != NULL && exefile[0] != L'\0') {
        shortcut->exefile = cd_wcsdup(exefile);
    }
    if (icon != NULL && icon[0] != L'\0') {
        shortcut->icon = cd_wcsdup(icon);
    }
    if (args != NULL && args[0] != L'\0') {
        shortcut->args = cd_wcsdup(args);
    }
    if (wrkdir != NULL && wrkdir[0] != L'\0') {
        shortcut->wrkdir = cd_wcsdup(wrkdir);
    }
    if ((name != NULL && name[0] != L'\0' && shortcut->name == NULL) ||
        (exefile != NULL && exefile[0] != L'\0' &&
         shortcut->exefile == NULL) ||
        (icon != NULL && icon[0] != L'\0' && shortcut->icon == NULL) ||
        (args != NULL && args[0] != L'\0' && shortcut->args == NULL) ||
        (wrkdir != NULL && wrkdir[0] != L'\0' && shortcut->wrkdir == NULL)) {
        shortcut_free(shortcut);
        memset(shortcut, 0, sizeof *shortcut);
        return false;
    }
    item->shortcut_count++;
    return true;
}

static bool item_load_metadata(GameItem *item)
{
    wchar_t raw_stem[CD_NAME_CHARS];
    wchar_t leaf[CD_NAME_CHARS + 8];
    wchar_t candidate[CD_PATH_CHARS];
    IniFile ini;
    const wchar_t *value;
    double size_mb;
    size_t i;

    cd_path_stem(item->file_name, raw_stem,
                 sizeof raw_stem / sizeof raw_stem[0]);
    if (swprintf(leaf, sizeof leaf / sizeof leaf[0], L"%ls.ini",
                 item->base_name) <= 0) {
        return true;
    }
    if (!cd_path_join(candidate, sizeof candidate / sizeof candidate[0],
                      item->folder, leaf)) {
        return true;
    }
    if (!cd_path_file_exists(candidate)) {
        if (swprintf(leaf, sizeof leaf / sizeof leaf[0], L"%ls.ini",
                     raw_stem) <= 0 ||
            !cd_path_join(candidate,
                          sizeof candidate / sizeof candidate[0],
                          item->folder, leaf) ||
            !cd_path_file_exists(candidate)) {
            return true;
        }
    }
    if (!ini_file_load(&ini, candidate)) {
        return true;
    }
    cd_string_copy(item->ini_path,
                   sizeof item->ini_path / sizeof item->ini_path[0],
                   candidate);

    value = ini_get(&ini, L"System", L"Title");
    if (value != NULL && value[0] != L'\0') {
        cd_string_copy(item->title,
                       sizeof item->title / sizeof item->title[0], value);
        cd_string_trim(item->title);
        if (item->title[0] == L'\0') {
            item_make_title(item);
        }
    }
    value = ini_get(&ini, L"System", L"SizeMB");
    if (value != NULL && value[0] != L'\0') {
        size_mb = ini_get_double(&ini, L"System", L"SizeMB", 0.0);
        if (size_mb > 0.0) {
            item->has_size_mb = true;
            if (size_mb >= 1.0e13) {
                item->size_bytes = UINT64_MAX;
            } else {
                item->size_bytes =
                    (uint64_t)(size_mb * 1024.0 * 1024.0 + 0.5);
            }
        }
    }
    value = ini_get(&ini, L"System", L"Args");
    if (value != NULL) {
        cd_string_copy(item->args,
                       sizeof item->args / sizeof item->args[0], value);
    }
    value = ini_get(&ini, L"System", L"WrkDir");
    if (value != NULL) {
        cd_string_copy(item->work_dir,
                       sizeof item->work_dir / sizeof item->work_dir[0],
                       value);
    }
    value = ini_get(&ini, L"System", L"RunAfter");
    if (value != NULL) {
        cd_string_copy(item->run_after,
                       sizeof item->run_after / sizeof item->run_after[0],
                       value);
        item->run_after_is_reg = cd_ends_with_i(item->run_after, L".reg");
        if (item->run_after_is_reg) {
            if (cd_path_join(item->reg_path,
                             sizeof item->reg_path /
                                 sizeof item->reg_path[0],
                             item->folder, item->run_after) &&
                !cd_path_file_exists(item->reg_path)) {
                item->reg_path[0] = L'\0';
            }
        }
    }
    value = ini_get(&ini, L"System", L"RunAfterPar");
    if (value != NULL) {
        cd_string_copy(item->run_after_par,
                       sizeof item->run_after_par /
                           sizeof item->run_after_par[0],
                       value);
    }
    value = ini_get(&ini, L"System", L"RunAfterDir");
    if (value != NULL) {
        cd_string_copy(item->run_after_dir,
                       sizeof item->run_after_dir /
                           sizeof item->run_after_dir[0],
                       value);
    }
    /* RegFile: the .reg payload of the game, applied after the extraction. */
    value = ini_get(&ini, L"System", L"RegFile");
    if (value != NULL) {
        cd_string_copy(item->reg_file,
                       sizeof item->reg_file / sizeof item->reg_file[0],
                       value);
    }
    /* Publisher: per-game override of the [Shell] Publisher= value. */
    value = ini_get(&ini, L"System", L"Publisher");
    if (value != NULL) {
        cd_string_copy(item->publisher,
                       sizeof item->publisher / sizeof item->publisher[0],
                       value);
        cd_string_trim(item->publisher);
    }
    /* Desktop / StartMenu: default for every shortcut of the game. */
    item->desktop =
        ini_get_bool(&ini, L"System", L"Desktop", item->desktop);
    item->start_menu =
        ini_get_bool(&ini, L"System", L"StartMenu", item->start_menu);

    for (i = 0; i < COLLECTION_MAX_SHORTCUTS; i++) {
        wchar_t key[32];
        const wchar_t *name;
        const wchar_t *exefile;
        const wchar_t *icon;
        const wchar_t *args;
        const wchar_t *wrkdir;
        bool desktop;
        bool start_menu;
        bool any;

        if (swprintf(key, sizeof key / sizeof key[0], L"name%lu",
                     (unsigned long)i) <= 0) {
            break;
        }
        name = ini_get(&ini, L"Icons", key);
        if (swprintf(key, sizeof key / sizeof key[0], L"exefile%lu",
                     (unsigned long)i) <= 0) {
            break;
        }
        exefile = ini_get(&ini, L"Icons", key);
        if (swprintf(key, sizeof key / sizeof key[0], L"icon%lu",
                     (unsigned long)i) <= 0) {
            break;
        }
        icon = ini_get(&ini, L"Icons", key);
        if (swprintf(key, sizeof key / sizeof key[0], L"Args%lu",
                     (unsigned long)i) <= 0) {
            break;
        }
        args = ini_get(&ini, L"Icons", key);
        if (swprintf(key, sizeof key / sizeof key[0], L"WrkDir%lu",
                     (unsigned long)i) <= 0) {
            break;
        }
        wrkdir = ini_get(&ini, L"Icons", key);

        desktop = item->desktop;
        if (swprintf(key, sizeof key / sizeof key[0], L"Desktop%lu",
                     (unsigned long)i) > 0) {
            desktop = ini_get_bool(&ini, L"Icons", key, desktop);
        }
        start_menu = item->start_menu;
        if (swprintf(key, sizeof key / sizeof key[0], L"StartMenu%lu",
                     (unsigned long)i) > 0) {
            start_menu = ini_get_bool(&ini, L"Icons", key, start_menu);
        }

        any = (name != NULL) || (exefile != NULL) || (icon != NULL) ||
              (args != NULL) || (wrkdir != NULL);
        if (!any) {
            break;
        }
        if ((name != NULL && name[0] != L'\0') ||
            (exefile != NULL && exefile[0] != L'\0')) {
            if (!item_add_shortcut(item, name, exefile, icon, args, wrkdir,
                                   desktop, start_menu)) {
                ini_file_free(&ini);
                return false;
            }
        }
    }
    ini_file_free(&ini);
    return true;
}

static void item_find_cover(GameItem *item)
{
    static const wchar_t *const extensions[] = {
        L".jpg", L".jpeg", L".png", L".bmp", NULL};
    size_t i;

    item->cover_path[0] = L'\0';
    for (i = 0; extensions[i] != NULL; i++) {
        wchar_t leaf[CD_NAME_CHARS + 16];
        wchar_t path[CD_PATH_CHARS];

        if (swprintf(leaf, sizeof leaf / sizeof leaf[0], L"%ls%ls",
                     item->base_name, extensions[i]) <= 0) {
            continue;
        }
        if (cd_path_join(path, sizeof path / sizeof path[0], item->folder,
                         leaf) &&
            cd_path_file_exists(path)) {
            cd_string_copy(item->cover_path,
                           sizeof item->cover_path /
                               sizeof item->cover_path[0],
                           path);
            return;
        }
    }
}

/*
 * Size of the "Размер" column.  SizeMB from the game .ini wins; otherwise the
 * number comes from the directory entry only (GetFileAttributesExW through
 * cd_path_file_size), so a Content folder with several hundred archives is
 * listed without opening a single .rar.  Reading the headers of every archive
 * (and every volume of every set) would turn the scan into a disk pass and is
 * what made large collections slow.
 */
static void item_measure_size(GameItem *item)
{
    uint64_t disk_size = 0;

    if (item->has_size_mb) {
        item->size_from_disk = false;
        return;
    }
    (void)cd_path_file_size(item->file_path, &disk_size);
    item->size_bytes = disk_size;
    item->size_from_disk = true;
}

void collection_item_target_dir(const GameItem *item,
                                const wchar_t *install_dir,
                                bool create_folders,
                                wchar_t *dst, size_t cap)
{
    if (dst == NULL || cap == 0) {
        return;
    }
    dst[0] = L'\0';
    if (install_dir == NULL || install_dir[0] == L'\0') {
        return;
    }
    if (create_folders && item != NULL && item->base_name[0] != L'\0') {
        (void)cd_path_join(dst, cap, install_dir, item->base_name);
    } else {
        cd_string_copy(dst, cap, install_dir);
    }
}

static bool item_is_installed(const GameItem *item, const wchar_t *install_dir,
                              bool create_folders)
{
    wchar_t target[CD_PATH_CHARS];
    wchar_t path[CD_PATH_CHARS];

    if (item->type != ITEM_TYPE_RAR) {
        return false;
    }
    collection_item_target_dir(item, install_dir, create_folders, target,
                               sizeof target / sizeof target[0]);
    if (cd_path_join(path, sizeof path / sizeof path[0], target,
                     L"uninstall.dat") &&
        cd_path_file_exists(path)) {
        return true;
    }
    if (cd_path_join(path, sizeof path / sizeof path[0], install_dir,
                     L"uninstall.dat") &&
        cd_path_file_exists(path)) {
        return true;
    }
    return false;
}

void game_list_refresh_installed(GameList *list, const wchar_t *install_dir,
                                 bool create_folders)
{
    size_t i;

    if (list == NULL) {
        return;
    }
    for (i = 0; i < list->count; i++) {
        list->items[i].installed =
            item_is_installed(&list->items[i], install_dir, create_folders);
    }
}

/* ---- folder scanning --------------------------------------------------- */

static bool game_list_add(GameList *list, const wchar_t *folder,
                          const wchar_t *file_name, CollectionItemType type,
                          const wchar_t *install_dir, bool create_folders,
                          wchar_t *error, size_t error_cap)
{
    GameItem item;

    memset(&item, 0, sizeof item);
    item.type = type;
    /* [System] Desktop= / StartMenu= default to 1 for every game. */
    item.desktop = true;
    item.start_menu = true;
    cd_string_copy(item.folder,
                   sizeof item.folder / sizeof item.folder[0], folder);
    cd_string_copy(item.file_name,
                   sizeof item.file_name / sizeof item.file_name[0],
                   file_name);
    if (!cd_path_join(item.file_path,
                      sizeof item.file_path / sizeof item.file_path[0],
                      folder, file_name)) {
        collection_error(error, error_cap, L"path is too long: %ls",
                         file_name);
        return false;
    }
    cd_path_stem(file_name, item.base_name,
                 sizeof item.base_name / sizeof item.base_name[0]);
    if (type == ITEM_TYPE_RAR) {
        collection_strip_part_suffix(item.base_name);
    }
    item_make_title(&item);
    if (!item_load_metadata(&item)) {
        game_item_free(&item);
        collection_error(error, error_cap, L"out of memory while reading %ls",
                         file_name);
        return false;
    }
    item_find_cover(&item);
    item_measure_size(&item);
    item.installed = item_is_installed(&item, install_dir, create_folders);

    if (!game_list_reserve(list, list->count + 1)) {
        game_item_free(&item);
        collection_error(error, error_cap, L"out of memory while scanning %ls",
                         folder);
        return false;
    }
    list->items[list->count] = item;
    list->count++;
    return true;
}

static bool collection_scan_pattern(GameList *out, const wchar_t *folder,
                                    const wchar_t *pattern_suffix,
                                    CollectionItemType type,
                                    const wchar_t *install_dir,
                                    bool create_folders, wchar_t *error,
                                    size_t error_cap)
{
    wchar_t pattern[CD_PATH_CHARS];
    WIN32_FIND_DATAW data;
    HANDLE find;
    BOOL more;
    DWORD last_error = ERROR_SUCCESS;

    if (!cd_path_join(pattern, sizeof pattern / sizeof pattern[0], folder,
                      pattern_suffix)) {
        collection_error(error, error_cap, L"path is too long: %ls",
                         folder);
        return false;
    }
    find = FindFirstFileW(pattern, &data);
    if (find == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) {
            return true;
        }
        collection_error(error, error_cap,
                         L"cannot read folder \"%ls\" (error %lu)", folder,
                         (unsigned long)GetLastError());
        return false;
    }
    more = TRUE;
    while (more) {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 &&
            !(type == ITEM_TYPE_RAR &&
              collection_is_secondary_volume(data.cFileName))) {
            if (!game_list_add(out, folder, data.cFileName, type,
                               install_dir, create_folders, error,
                               error_cap)) {
                FindClose(find);
                return false;
            }
        }
        more = FindNextFileW(find, &data);
        if (!more) {
            last_error = GetLastError();
        }
    }
    FindClose(find);
    if (last_error != ERROR_NO_MORE_FILES && last_error != ERROR_SUCCESS) {
        collection_error(error, error_cap,
                         L"cannot enumerate folder \"%ls\" (error %lu)",
                         folder, (unsigned long)last_error);
        return false;
    }
    return true;
}

static int game_item_compare(const void *left, const void *right)
{
    const GameItem *a = (const GameItem *)left;
    const GameItem *b = (const GameItem *)right;
    int result = _wcsicmp(a->title, b->title);

    if (result != 0) {
        return result;
    }
    return _wcsicmp(a->file_name, b->file_name);
}

bool collection_scan_folder(const Collection *collection,
                            const wchar_t *folder,
                            const wchar_t *install_dir,
                            bool create_folders,
                            GameList *out,
                            wchar_t *error, size_t error_cap)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof *out);
    if (error != NULL && error_cap > 0) {
        error[0] = L'\0';
    }
    if (collection == NULL || folder == NULL || folder[0] == L'\0') {
        collection_error(error, error_cap, L"no folder selected");
        return false;
    }
    if (!cd_path_dir_exists(folder)) {
        collection_error(error, error_cap, L"folder not found: %ls", folder);
        return false;
    }
    if (!collection_scan_pattern(out, folder, L"*.rar", ITEM_TYPE_RAR,
                                 install_dir, create_folders, error,
                                 error_cap) ||
        !collection_scan_pattern(out, folder, L"*.exe", ITEM_TYPE_EXE,
                                 install_dir, create_folders, error,
                                 error_cap)) {
        game_list_free(out);
        return false;
    }
    if (out->count > 1) {
        qsort(out->items, out->count, sizeof(GameItem), game_item_compare);
    }
    return true;
}


