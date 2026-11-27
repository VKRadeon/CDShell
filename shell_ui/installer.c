/*
 * installer.c - paths, program launching, shortcuts and uninstall.dat.
 *
 * This translation unit owns the pieces of the installation that are plain
 * Win32: the record file, the folder creation, the .lnk shortcuts and the
 * "Programs and Features" entry.  The .reg payloads live in installer_reg.c
 * (they need c_registry_module) and the uninstall flow in uninstall.c.
 */

#include "installer.h"

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <winreg.h>

#include <stdarg.h>

/* ---- diagnostics ------------------------------------------------------ */

void inst_error(wchar_t *error, size_t error_cap, const wchar_t *format, ...)
{
    va_list args;

    if (error == NULL || error_cap == 0) {
        return;
    }
    va_start(args, format);
    if (vswprintf(error, error_cap, format, args) < 0) {
        error[error_cap - 1] = L'\0';
    }
    va_end(args);
    error[error_cap - 1] = L'\0';
}

/* ---- paths and files -------------------------------------------------- */

static bool inst_directory_exists(const wchar_t *path)
{
    DWORD attributes;

    if (path == NULL || path[0] == L'\0') {
        return false;
    }
    attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return false;
    }
    return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool inst_file_exists(const wchar_t *path)
{
    DWORD attributes;

    if (path == NULL || path[0] == L'\0') {
        return false;
    }
    attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return false;
    }
    return (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool inst_ensure_directory(const wchar_t *path)
{
    wchar_t buffer[CD_PATH_CHARS];
    wchar_t *cursor;
    size_t length;

    if (path == NULL || path[0] == L'\0' || wcslen(path) >= CD_PATH_CHARS) {
        return false;
    }
    if (inst_directory_exists(path)) {
        return true;
    }
    (void)lstrcpynW(buffer, path, CD_PATH_CHARS);
    /* Ignore a trailing separator so CreateDirectoryW() sees the folder. */
    length = wcslen(buffer);
    while (length > 3 && (buffer[length - 1] == L'\\' ||
                          buffer[length - 1] == L'/')) {
        buffer[--length] = L'\0';
    }
    /*
     * Create every component in turn.  The loop starts after the colon of a
     * drive letter ("C:\" always exists); for a UNC path the first component
     * is the server name, which cannot be created and is skipped when it
     * already answers.
     */
    for (cursor = buffer + 2; *cursor != L'\0'; ++cursor) {
        if (*cursor != L'\\' && *cursor != L'/') {
            continue;
        }
        *cursor = L'\0';
        if (!inst_directory_exists(buffer)) {
            (void)CreateDirectoryW(buffer, NULL);
        }
        *cursor = L'\\';
    }
    if (!inst_directory_exists(buffer)) {
        (void)CreateDirectoryW(buffer, NULL);
    }
    return inst_directory_exists(buffer);
}

bool inst_remove_file(const wchar_t *path)
{
    DWORD attributes;

    if (path == NULL || path[0] == L'\0') {
        return true;
    }
    attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return true;                 /* already gone */
    }
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return false;
    }
    if ((attributes & FILE_ATTRIBUTE_READONLY) != 0) {
        (void)SetFileAttributesW(path, attributes & ~FILE_ATTRIBUTE_READONLY);
    }
    if (!DeleteFileW(path)) {
        return !inst_file_exists(path);
    }
    return true;
}

/* File-system safe variant of a display name (shortcut and key names). */
void inst_sanitize_name(const wchar_t *name, wchar_t *dst, size_t cap)
{
    static const wchar_t forbidden[] = L"\\/:*?\"<>|";
    size_t used = 0;
    size_t i;

    if (dst == NULL || cap == 0) {
        return;
    }
    dst[0] = L'\0';
    if (name == NULL) {
        return;
    }
    for (i = 0; name[i] != L'\0' && used + 1 < cap; i++) {
        wchar_t ch = name[i];

        if (ch < 32 || wcschr(forbidden, ch) != NULL) {
            ch = L'_';
        }
        dst[used++] = ch;
    }
    while (used > 0 && (dst[used - 1] == L' ' || dst[used - 1] == L'.')) {
        used--;
    }
    dst[used] = L'\0';
}

/*
 * Name of the "Programs and Features" subkey.  The display name is sanitized
 * because a key name cannot contain backslashes, and a record that lost its
 * AppName= must still map to one stable key.
 */
void inst_arp_key_name(const wchar_t *app_name, wchar_t *dst, size_t cap)
{
    if (dst == NULL || cap == 0) {
        return;
    }
    inst_sanitize_name(app_name, dst, cap);
    if (dst[0] == L'\0') {
        cd_string_copy(dst, cap, L"CD Shell Game");
    }
}

/* Replaces every %CD% of `text` with `base_dir` (the install target). */
bool inst_expand_cd(const wchar_t *text, const wchar_t *base_dir,
                    wchar_t *dst, size_t cap)
{
    size_t used = 0;
    size_t i = 0;

    if (dst == NULL || cap == 0) {
        return false;
    }
    dst[0] = L'\0';
    if (text == NULL || text[0] == L'\0') {
        return true;
    }
    if (base_dir == NULL) {
        base_dir = L"";
    }
    while (text[i] != L'\0') {
        if (text[i] == L'%' && _wcsnicmp(text + i, L"%CD%", 4) == 0) {
            size_t length = wcslen(base_dir);

            if (used + length + 1 >= cap) {
                dst[cap - 1] = L'\0';
                return false;
            }
            memcpy(dst + used, base_dir, length * sizeof(wchar_t));
            used += length;
            i += 4;
            continue;
        }
        if (used + 2 > cap) {
            dst[cap - 1] = L'\0';
            return false;
        }
        dst[used++] = text[i++];
    }
    dst[used] = L'\0';
    return true;
}

/*
 * Working directory of a program of the installation: WrkDir wins, otherwise
 * the folder of the executable, otherwise the installation folder itself.
 */
void inst_work_dir(wchar_t *dst, size_t cap, const wchar_t *install_dir,
                   const wchar_t *relative_exe, const wchar_t *relative_dir)
{
    wchar_t joined[CD_PATH_CHARS];
    wchar_t *cut;

    if (dst == NULL || cap == 0) {
        return;
    }
    dst[0] = L'\0';
    if (relative_dir != NULL && relative_dir[0] != L'\0') {
        (void)cd_path_join(dst, cap, install_dir, relative_dir);
        return;
    }
    if (relative_exe == NULL || relative_exe[0] == L'\0' ||
        !cd_path_join(joined, sizeof joined / sizeof joined[0], install_dir,
                      relative_exe)) {
        if (install_dir != NULL) {
            cd_string_copy(dst, cap, install_dir);
        }
        return;
    }
    cut = wcsrchr(joined, L'\\');
    if (cut != NULL && cut != joined) {
        *cut = L'\0';
    }
    cd_string_copy(dst, cap, joined);
}

bool inst_self_path(wchar_t *dst, size_t cap)
{
    DWORD length;

    if (dst == NULL || cap == 0) {
        return false;
    }
    dst[0] = L'\0';
    length = GetModuleFileNameW(NULL, dst, (DWORD)cap);
    if (length == 0 || length >= (DWORD)cap) {
        dst[0] = L'\0';
        return false;
    }
    return true;
}

/* ---- uninstall.dat ---------------------------------------------------- */

static void inst_path_list_free(InstPathList *list)
{
    size_t i;

    if (list == NULL) {
        return;
    }
    for (i = 0; i < list->count; i++) {
        free(list->items[i]);
    }
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

static bool inst_path_list_add(InstPathList *list, const wchar_t *path)
{
    wchar_t *copy;
    wchar_t **grown;

    if (list == NULL || path == NULL || path[0] == L'\0') {
        return false;
    }
    if (list->count == list->capacity) {
        size_t capacity = (list->capacity == 0) ? 16 : list->capacity * 2;

        grown = (wchar_t **)realloc(list->items, capacity * sizeof *grown);
        if (grown == NULL) {
            return false;
        }
        list->items = grown;
        list->capacity = capacity;
    }
    copy = cd_wcsdup(path);
    if (copy == NULL) {
        return false;
    }
    list->items[list->count++] = copy;
    return true;
}

void inst_manifest_init(InstManifest *manifest)
{
    if (manifest == NULL) {
        return;
    }
    ZeroMemory(manifest, sizeof *manifest);
    cd_string_copy(manifest->language, sizeof manifest->language /
                                        sizeof manifest->language[0], L"ru");
}

void inst_manifest_free(InstManifest *manifest)
{
    if (manifest == NULL) {
        return;
    }
    inst_path_list_free(&manifest->files);
    inst_path_list_free(&manifest->dirs);
    inst_path_list_free(&manifest->shortcuts);
    inst_path_list_free(&manifest->reg_files);
}

bool inst_manifest_add_file(InstManifest *manifest, const wchar_t *path)
{
    return manifest != NULL && inst_path_list_add(&manifest->files, path);
}

bool inst_manifest_add_dir(InstManifest *manifest, const wchar_t *path)
{
    return manifest != NULL && inst_path_list_add(&manifest->dirs, path);
}

bool inst_manifest_add_shortcut(InstManifest *manifest, const wchar_t *path)
{
    return manifest != NULL && inst_path_list_add(&manifest->shortcuts, path);
}

bool inst_manifest_add_reg_file(InstManifest *manifest, const wchar_t *path)
{
    return manifest != NULL && inst_path_list_add(&manifest->reg_files, path);
}

/*
 * uninstall.dat is UTF-8 with a BOM and \r\n line endings.  The writer builds
 * the whole text in memory and converts it in one call, so a path is never cut
 * in the middle of a multi-byte sequence.
 */
typedef struct InstWriter {
    wchar_t *data;
    size_t length;
    size_t capacity;
    bool failed;
} InstWriter;

static bool inst_writer_reserve(InstWriter *writer, size_t extra)
{
    size_t needed;
    size_t capacity;
    wchar_t *grown;

    if (writer->failed) {
        return false;
    }
    needed = writer->length + extra + 1;
    if (needed <= writer->capacity) {
        return true;
    }
    capacity = (writer->capacity == 0) ? 1024 : writer->capacity;
    while (capacity < needed) {
        capacity *= 2;
    }
    grown = (wchar_t *)realloc(writer->data, capacity * sizeof *grown);
    if (grown == NULL) {
        writer->failed = true;
        return false;
    }
    writer->data = grown;
    writer->capacity = capacity;
    return true;
}

static void inst_writer_append(InstWriter *writer, const wchar_t *text)
{
    size_t length = wcslen(text);

    if (writer->failed || !inst_writer_reserve(writer, length)) {
        return;
    }
    memcpy(writer->data + writer->length, text, length * sizeof(wchar_t));
    writer->length += length;
    writer->data[writer->length] = L'\0';
}

static void inst_write_line(InstWriter *writer, const wchar_t *text)
{
    inst_writer_append(writer, text);
    inst_writer_append(writer, L"\r\n");
}

static void inst_write_key(InstWriter *writer, const wchar_t *key,
                           const wchar_t *value)
{
    wchar_t line[CD_PATH_CHARS * 2];

    if (writer->failed) {
        return;
    }
    if (swprintf(line, sizeof line / sizeof line[0], L"%ls=%ls", key,
                 (value != NULL) ? value : L"") < 0) {
        writer->failed = true;
        return;
    }
    inst_write_line(writer, line);
}

static void inst_write_paths(InstWriter *writer, const wchar_t *key,
                             const InstPathList *list)
{
    size_t i;

    for (i = 0; i < list->count; i++) {
        inst_write_key(writer, key, list->items[i]);
    }
}

bool inst_manifest_write(const InstManifest *manifest, const wchar_t *path,
                         wchar_t *error, size_t error_cap)
{
    static const char bom[3] = {(char)0xEF, (char)0xBB, (char)0xBF};
    InstWriter writer;
    char *payload = NULL;
    HANDLE file;
    DWORD written = 0;
    DWORD payload_size;
    int bytes = 0;
    bool ok = false;

    if (manifest == NULL || path == NULL || path[0] == L'\0') {
        inst_error(error, error_cap, L"uninstall.dat: не задан путь.");
        return false;
    }
    ZeroMemory(&writer, sizeof writer);
    inst_write_line(&writer, L"; CD Shell uninstall record");
    inst_write_line(&writer, L"[Record]");
    inst_write_key(&writer, L"Version", INST_VERSION);
    inst_write_key(&writer, L"AppName", manifest->app_name);
    inst_write_key(&writer, L"InstallDir", manifest->install_dir);
    inst_write_key(&writer, L"StartMenuDir", manifest->start_menu_dir);
    inst_write_key(&writer, L"ArpKey", manifest->arp_key);
    inst_write_key(&writer, L"Publisher", manifest->publisher);
    inst_write_key(&writer, L"Language", manifest->language);
    inst_write_key(&writer, L"NeedsAdmin", manifest->needs_admin ? L"1" : L"0");
    inst_write_paths(&writer, L"File", &manifest->files);
    inst_write_paths(&writer, L"Dir", &manifest->dirs);
    inst_write_paths(&writer, L"Shortcut", &manifest->shortcuts);
    inst_write_paths(&writer, L"RegUndo", &manifest->reg_files);
    if (!writer.failed) {
        bytes = WideCharToMultiByte(CP_UTF8, 0, writer.data, (int)writer.length,
                                    NULL, 0, NULL, NULL);
    }
    if (bytes > 0) {
        payload = (char *)malloc((size_t)bytes);
        if (payload != NULL &&
            WideCharToMultiByte(CP_UTF8, 0, writer.data, (int)writer.length,
                                payload, bytes, NULL, NULL) == bytes) {
            payload_size = (DWORD)bytes;
            file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, NULL);
            if (file != INVALID_HANDLE_VALUE) {
                ok = WriteFile(file, bom, (DWORD)sizeof bom, &written, NULL) &&
                     written == (DWORD)sizeof bom;
                if (ok &&
                    (!WriteFile(file, payload, payload_size, &written, NULL) ||
                     written != payload_size)) {
                    ok = false;
                }
                (void)CloseHandle(file);
            }
        }
    }
    free(payload);
    free(writer.data);
    if (!ok) {
        (void)inst_remove_file(path);
        inst_error(error, error_cap, L"Не удалось записать %ls.", path);
        return false;
    }
    return true;
}

/* Case-insensitive key lookup inside the [Record] section of uninstall.dat. */
#define INST_MAX_KEYS 16

typedef struct InstKeySet {
    const wchar_t *lines[INST_MAX_KEYS];
    size_t count;
} InstKeySet;

static void inst_keys_add(InstKeySet *set, const wchar_t *line)
{
    if (set->count < INST_MAX_KEYS) {
        set->lines[set->count++] = line;
    }
}

static const wchar_t *inst_keys_find(const InstKeySet *set,
                                     const wchar_t *name)
{
    size_t length = wcslen(name);
    size_t i;

    for (i = 0; i < set->count; i++) {
        const wchar_t *line = set->lines[i];

        if (_wcsnicmp(line, name, length) == 0 && line[length] == L'=') {
            return line + length + 1;
        }
    }
    return NULL;
}

/* Skips a BOM that survived decoding (UTF-16, or UTF-8 bytes read as ANSI). */
static wchar_t *inst_skip_bom(wchar_t *line)
{
    while (line[0] == (wchar_t)0xFEFF) {
        line++;
    }
    if ((unsigned short)line[0] == 0x00EF &&
        (unsigned short)line[1] == 0x00BB &&
        (unsigned short)line[2] == 0x00BF) {
        line += 3;
    }
    return line;
}

/* Removes the line ending and padding spaces left by hand-edited records. */
static void inst_strip_eol(wchar_t *line)
{
    size_t length = wcslen(line);

    while (length > 0 && (line[length - 1] == L'\n' ||
                          line[length - 1] == L'\r' ||
                          line[length - 1] == L' ' ||
                          line[length - 1] == L'\t')) {
        line[--length] = L'\0';
    }
}

/* Reads the whole record; NULL when the file is missing or larger than 16 MB. */
static unsigned char *inst_read_bytes(const wchar_t *path, size_t *size)
{
    HANDLE handle;
    LARGE_INTEGER length;
    unsigned char *buffer;
    size_t expected;
    size_t total = 0;
    DWORD read = 0;

    *size = 0;
    handle = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ |
                         FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    if (!GetFileSizeEx(handle, &length) || length.QuadPart < 0 ||
        (unsigned long long)length.QuadPart > (16ull * 1024ull * 1024ull)) {
        (void)CloseHandle(handle);
        return NULL;
    }
    expected = (size_t)length.QuadPart;
    buffer = (unsigned char *)malloc(expected + 1);
    if (buffer == NULL) {
        (void)CloseHandle(handle);
        return NULL;
    }
    while (total < expected) {
        DWORD chunk = (DWORD)(expected - total);

        if (!ReadFile(handle, buffer + total, chunk, &read, NULL) ||
            read == 0) {
            break;
        }
        total += read;
    }
    (void)CloseHandle(handle);
    buffer[total] = 0;
    *size = total;
    return buffer;
}

/* UTF-8 (strict) or, when that fails, the ANSI code page of the machine. */
static wchar_t *inst_decode_ansi(const unsigned char *data, size_t size)
{
    UINT codepage = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    wchar_t *text;
    int chars;

    chars = MultiByteToWideChar(codepage, flags, (const char *)data,
                                (int)size, NULL, 0);
    if (chars <= 0) {
        codepage = CP_ACP;
        flags = 0;
        chars = MultiByteToWideChar(codepage, flags, (const char *)data,
                                    (int)size, NULL, 0);
    }
    if (chars <= 0) {
        return NULL;
    }
    text = (wchar_t *)malloc(((size_t)chars + 1) * sizeof *text);
    if (text == NULL) {
        return NULL;
    }
    if (MultiByteToWideChar(codepage, flags, (const char *)data, (int)size,
                            text, chars) != chars) {
        free(text);
        return NULL;
    }
    text[chars] = L'\0';
    return text;
}

/*
 * Decodes uninstall.dat to UTF-16.  The BOM decides: this build writes UTF-8,
 * older shells wrote UTF-16, and a record without a BOM is taken as UTF-8 (or
 * ANSI when the bytes are not valid UTF-8).
 */
static wchar_t *inst_decode_text(const unsigned char *data, size_t size)
{
    wchar_t *text;
    size_t count;
    size_t i;

    if (size >= 2 && data[0] == 0xFF && data[1] == 0xFE) {
        count = (size - 2) / 2;
        text = (wchar_t *)malloc((count + 1) * sizeof *text);
        if (text == NULL) {
            return NULL;
        }
        memcpy(text, data + 2, count * sizeof *text);
        text[count] = L'\0';
        return text;
    }
    if (size >= 2 && data[0] == 0xFE && data[1] == 0xFF) {
        count = (size - 2) / 2;
        text = (wchar_t *)malloc((count + 1) * sizeof *text);
        if (text == NULL) {
            return NULL;
        }
        for (i = 0; i < count; i++) {
            text[i] = (wchar_t)(((unsigned)data[2 + 2 * i] << 8) |
                                (unsigned)data[3 + 2 * i]);
        }
        text[count] = L'\0';
        return text;
    }
    if (size >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) {
        return inst_decode_ansi(data + 3, size - 3);
    }
    return inst_decode_ansi(data, size);
}

/*
 * True when the parsed record carries no data at all, i.e. the decoded bytes
 * were probably not the record (a BOM in front of ANSI text, for example).
 */
static bool inst_manifest_is_empty(const InstManifest *manifest)
{
    return manifest->app_name[0] == L'\0' &&
           manifest->install_dir[0] == L'\0' &&
           manifest->start_menu_dir[0] == L'\0' &&
           manifest->arp_key[0] == L'\0' &&
           manifest->publisher[0] == L'\0' &&
           manifest->files.count == 0 && manifest->dirs.count == 0 &&
           manifest->shortcuts.count == 0 && manifest->reg_files.count == 0;
}

/*
 * Reads the keys of the [Record] section of `text`.  Lines are separated in
 * place, so the key set can point into the buffer and `text` must be writable.
 * The paths and the name are stored as they are; inst_manifest_read() adds the
 * fallbacks.
 */
static bool inst_manifest_parse(InstManifest *manifest, wchar_t *text)
{
    wchar_t app_name[CD_NAME_CHARS];
    wchar_t install_dir[CD_PATH_CHARS];
    wchar_t start_menu_dir[CD_PATH_CHARS];
    wchar_t arp_key[CD_NAME_CHARS];
    wchar_t language[sizeof manifest->language / sizeof manifest->language[0]];
    wchar_t publisher[CD_NAME_CHARS];
    const wchar_t *value;
    InstKeySet keys;
    wchar_t *cursor = text;
    bool needs_admin = false;
    bool in_section = true;
    bool ok = true;

    app_name[0] = L'\0';
    install_dir[0] = L'\0';
    start_menu_dir[0] = L'\0';
    arp_key[0] = L'\0';
    language[0] = L'\0';
    publisher[0] = L'\0';
    ZeroMemory(&keys, sizeof keys);

    for (;;) {
        wchar_t *line;
        wchar_t *end;

        if (cursor == NULL || cursor[0] == L'\0') {
            break;
        }
        line = cursor;
        end = wcschr(line, L'\n');
        if (end != NULL) {
            *end = L'\0';
        }
        cursor = (end != NULL) ? end + 1 : NULL;
        line = inst_skip_bom(line);
        inst_strip_eol(line);
        while (line[0] == L' ' || line[0] == L'\t') {
            line++;
        }
        if (line[0] == L'\0' || line[0] == L';' || line[0] == L'#') {
            continue;
        }
        if (line[0] == L'[') {
            in_section = (_wcsicmp(line, L"[Record]") == 0);
            continue;
        }
        if (!in_section) {
            continue;
        }
        if (_wcsnicmp(line, L"File=", 5) == 0) {
            ok = inst_manifest_add_file(manifest, line + 5) && ok;
        } else if (_wcsnicmp(line, L"Dir=", 4) == 0) {
            ok = inst_manifest_add_dir(manifest, line + 4) && ok;
        } else if (_wcsnicmp(line, L"Shortcut=", 9) == 0) {
            ok = inst_manifest_add_shortcut(manifest, line + 9) && ok;
        } else if (_wcsnicmp(line, L"RegUndo=", 8) == 0) {
            ok = inst_manifest_add_reg_file(manifest, line + 8) && ok;
        } else if (_wcsnicmp(line, L"Reg=", 4) == 0) {
            /* Records of an earlier build name the undo payloads "Reg". */
            ok = inst_manifest_add_reg_file(manifest, line + 4) && ok;
        } else {
            inst_keys_add(&keys, line);
        }
    }
    if (!ok) {
        return false;
    }

    value = inst_keys_find(&keys, L"AppName");
    if (value == NULL || value[0] == L'\0') {
        /* Older records may carry the display name as "Name". */
        value = inst_keys_find(&keys, L"Name");
    }
    if (value != NULL) {
        cd_string_copy(app_name, sizeof app_name / sizeof app_name[0], value);
    }
    value = inst_keys_find(&keys, L"InstallDir");
    if (value != NULL) {
        cd_string_copy(install_dir, sizeof install_dir / sizeof install_dir[0],
                       value);
    }
    value = inst_keys_find(&keys, L"StartMenuDir");
    if (value != NULL) {
        cd_string_copy(start_menu_dir,
                       sizeof start_menu_dir / sizeof start_menu_dir[0], value);
    }
    value = inst_keys_find(&keys, L"ArpKey");
    if (value != NULL) {
        inst_sanitize_name(value, arp_key, sizeof arp_key / sizeof arp_key[0]);
    }
    value = inst_keys_find(&keys, L"Language");
    if (value != NULL) {
        cd_string_copy(language, sizeof language / sizeof language[0], value);
    }
    value = inst_keys_find(&keys, L"Publisher");
    if (value != NULL) {
        cd_string_copy(publisher, sizeof publisher / sizeof publisher[0], value);
    }
    value = inst_keys_find(&keys, L"NeedsAdmin");
    needs_admin = (value != NULL && value[0] == L'1');

    cd_string_copy(manifest->app_name, CD_NAME_CHARS, app_name);
    cd_string_copy(manifest->install_dir, CD_PATH_CHARS, install_dir);
    cd_string_copy(manifest->start_menu_dir, CD_PATH_CHARS, start_menu_dir);
    cd_string_copy(manifest->arp_key, CD_NAME_CHARS, arp_key);
    cd_string_copy(manifest->publisher,
                   sizeof manifest->publisher / sizeof manifest->publisher[0],
                   publisher);
    /* Empty Language= is kept empty: the caller falls back to Windows. */
    cd_string_copy(manifest->language,
                   sizeof manifest->language / sizeof manifest->language[0],
                   language);
    manifest->needs_admin = needs_admin;
    return true;
}

bool inst_manifest_read(InstManifest *manifest, const wchar_t *path,
                        wchar_t *error, size_t error_cap)
{
    unsigned char *bytes;
    size_t size = 0;
    size_t skip = 0;
    wchar_t *text;
    bool ok = true;

    if (manifest == NULL || path == NULL || path[0] == L'\0') {
        inst_error(error, error_cap, L"uninstall.dat: не задан путь.");
        return false;
    }
    inst_manifest_init(manifest);
    bytes = inst_read_bytes(path, &size);
    if (bytes == NULL) {
        inst_error(error, error_cap, L"Файл %ls не найден.", path);
        return false;
    }
    text = inst_decode_text(bytes, size);
    if (text != NULL) {
        ok = inst_manifest_parse(manifest, text);
        free(text);
    }
    if (ok && inst_manifest_is_empty(manifest)) {
        /*
         * Records of an earlier build start with a UTF-16 BOM in front of ANSI
         * text: decoded as UTF-16 they are garbage.  Retry after the marker.
         */
        if (size >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) {
            skip = 2;
        } else if (size >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB &&
                   bytes[2] == 0xBF) {
            skip = 3;
        }
        if (skip != 0) {
            inst_manifest_free(manifest);
            inst_manifest_init(manifest);
            text = inst_decode_ansi(bytes + skip, size - skip);
            if (text != NULL) {
                ok = inst_manifest_parse(manifest, text);
                free(text);
            }
        }
    }
    free(bytes);
    if (!ok) {
        inst_manifest_free(manifest);
        inst_error(error, error_cap, L"Не удалось прочитать %ls.", path);
        return false;
    }

    if (manifest->install_dir[0] == L'\0') {
        /*
         * A record copied without InstallDir= still knows where it lives:
         * the folder that holds it.
         */
        cd_path_dirname(path, manifest->install_dir, CD_PATH_CHARS);
    }
    /* The trailing separator would hide the last component from the fallbacks. */
    cd_string_strip_trailing_slashes(manifest->install_dir);
    if (manifest->app_name[0] == L'\0') {
        /*
         * Last resort: uninstall.dat lives inside the folder of the program, so
         * an install without AppName= still shows a usable name.
         */
        cd_path_filename(manifest->install_dir, manifest->app_name,
                         sizeof manifest->app_name /
                             sizeof manifest->app_name[0]);
    }
    if (manifest->app_name[0] == L'\0') {
        wchar_t folder[CD_PATH_CHARS];

        cd_path_dirname(path, folder, sizeof folder / sizeof folder[0]);
        cd_string_strip_trailing_slashes(folder);
        cd_path_filename(folder, manifest->app_name,
                         sizeof manifest->app_name /
                             sizeof manifest->app_name[0]);
    }
    if (manifest->arp_key[0] == L'\0') {
        inst_arp_key_name(manifest->app_name, manifest->arp_key,
                          sizeof manifest->arp_key / sizeof manifest->arp_key[0]);
    }
    return true;
}

bool inst_manifest_remove(const wchar_t *path)
{
    return inst_remove_file(path);
}

/* ---- shortcuts -------------------------------------------------------- */

static bool inst_shell_folder(int csidl, wchar_t *dst, size_t cap)
{
    wchar_t buffer[MAX_PATH];

    if (dst == NULL || cap == 0) {
        return false;
    }
    dst[0] = L'\0';
    if (SHGetFolderPathW(NULL, csidl, NULL, SHGFP_TYPE_CURRENT, buffer) != S_OK) {
        return false;
    }
    cd_string_copy(dst, cap, buffer);
    return dst[0] != L'\0';
}

bool inst_desktop_dir(wchar_t *dst, size_t cap)
{
    return inst_shell_folder(CSIDL_DESKTOPDIRECTORY, dst, cap);
}

bool inst_start_menu_programs_dir(wchar_t *dst, size_t cap)
{
    return inst_shell_folder(CSIDL_PROGRAMS, dst, cap);
}

bool inst_shortcut_create(const wchar_t *link_path, const wchar_t *target,
                          const wchar_t *arguments, const wchar_t *icon,
                          const wchar_t *work_dir, wchar_t *error,
                          size_t error_cap)
{
    IShellLinkW *link = NULL;
    IPersistFile *file = NULL;
    HRESULT hr;
    bool com_initialized = false;
    bool ok = false;
    wchar_t folder[CD_PATH_CHARS];
    wchar_t *cut;

    if (link_path == NULL || link_path[0] == L'\0' || target == NULL ||
        target[0] == L'\0') {
        inst_error(error, error_cap, L"Ярлык: не задан путь или цель.");
        return false;
    }
    /* The target folder may be missing (a fresh profile has none). */
    cd_string_copy(folder, CD_PATH_CHARS, link_path);
    cut = wcsrchr(folder, L'\\');
    if (cut != NULL && cut != folder) {
        *cut = L'\0';
        (void)inst_ensure_directory(folder);
    }

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (SUCCEEDED(hr)) {
        com_initialized = true;
    } else if (hr != RPC_E_CHANGED_MODE) {
        inst_error(error, error_cap, L"Ярлык %ls: COM не доступен (0x%08lX).",
                   link_path, (unsigned long)hr);
        return false;
    }

    hr = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IShellLinkW, (void **)&link);
    if (FAILED(hr) || link == NULL) {
        inst_error(error, error_cap,
                   L"Ярлык %ls: IShellLink недоступен (0x%08lX).", link_path,
                   (unsigned long)hr);
        goto done;
    }
    (void)link->lpVtbl->SetPath(link, target);
    (void)link->lpVtbl->SetArguments(
        link, (arguments != NULL) ? arguments : L"");
    if (work_dir != NULL && work_dir[0] != L'\0') {
        (void)link->lpVtbl->SetWorkingDirectory(link, work_dir);
    }
    (void)link->lpVtbl->SetIconLocation(
        link, (icon != NULL && icon[0] != L'\0') ? icon : target, 0);

    hr = link->lpVtbl->QueryInterface(link, &IID_IPersistFile, (void **)&file);
    if (FAILED(hr) || file == NULL) {
        inst_error(error, error_cap,
                   L"Ярлык %ls: IPersistFile недоступен (0x%08lX).", link_path,
                   (unsigned long)hr);
        goto done;
    }
    hr = file->lpVtbl->Save(file, link_path, TRUE);
    if (FAILED(hr)) {
        inst_error(error, error_cap,
                   L"Не удалось сохранить ярлык %ls (0x%08lX).", link_path,
                   (unsigned long)hr);
        goto done;
    }
    ok = true;

done:
    if (file != NULL) {
        file->lpVtbl->Release(file);
    }
    if (link != NULL) {
        link->lpVtbl->Release(link);
    }
    if (com_initialized) {
        CoUninitialize();
    }
    return ok;
}

bool inst_shortcut_delete(const wchar_t *path)
{
    return inst_remove_file(path);
}

/*
 * The "Uninstall" link of an installation: <folder>\<label>.lnk points at
 * <install_dir>\unins000.exe with the "--uninstall" argument.  The link text is
 * sanitized like a file name and the icon is the uninstaller itself.
 */
bool inst_create_uninstall_shortcut(const wchar_t *folder,
                                    const wchar_t *uninstaller,
                                    const wchar_t *label,
                                    wchar_t *link_path, size_t link_cap,
                                    wchar_t *error, size_t error_cap)
{
    wchar_t safe[CD_NAME_CHARS];
    wchar_t leaf[CD_NAME_CHARS + 8];

    if (link_path != NULL && link_cap > 0) {
        link_path[0] = L'\0';
    }
    if (folder == NULL || folder[0] == L'\0' || uninstaller == NULL ||
        uninstaller[0] == L'\0' || link_path == NULL || link_cap == 0) {
        inst_error(error, error_cap, L"Ярлык удаления: не задан путь.");
        return false;
    }
    inst_sanitize_name(label, safe, sizeof safe / sizeof safe[0]);
    if (safe[0] == L'\0') {
        cd_string_copy(safe, sizeof safe / sizeof safe[0], L"Uninstall");
    }
    if (swprintf(leaf, sizeof leaf / sizeof leaf[0], L"%ls.lnk", safe) < 0 ||
        !cd_path_join(link_path, link_cap, folder, leaf)) {
        inst_error(error, error_cap, L"Ярлык удаления: слишком длинный путь.");
        return false;
    }
    return inst_shortcut_create(link_path, uninstaller, L"--uninstall",
                                uninstaller, folder, error, error_cap);
}

/* ---- processes -------------------------------------------------------- */

bool inst_launch_wait(const wchar_t *exe, const wchar_t *arguments,
                      const wchar_t *work_dir, wchar_t *error,
                      size_t error_cap)
{
    SHELLEXECUTEINFOW info;
    DWORD wait_result;

    if (exe == NULL || exe[0] == L'\0') {
        inst_error(error, error_cap, L"Программа: не задан файл.");
        return false;
    }
    ZeroMemory(&info, sizeof info);
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"open";
    info.lpFile = exe;
    info.lpParameters =
        (arguments != NULL && arguments[0] != L'\0') ? arguments : NULL;
    info.lpDirectory =
        (work_dir != NULL && work_dir[0] != L'\0') ? work_dir : NULL;
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info)) {
        inst_error(error, error_cap, L"Не удалось запустить %ls (код %lu).",
                   exe, (unsigned long)GetLastError());
        return false;
    }
    if (info.hProcess == NULL) {
        return true;                 /* nothing to wait for (already done) */
    }
    wait_result = WaitForSingleObject(info.hProcess, INFINITE);
    (void)CloseHandle(info.hProcess);
    if (wait_result == WAIT_FAILED) {
        inst_error(error, error_cap, L"Ожидание %ls прервано (код %lu).", exe,
                   (unsigned long)GetLastError());
        return false;
    }
    return true;
}

/* ---- "Programs and Features" entry ------------------------------------ */

static bool inst_reg_set_string(HKEY key, const wchar_t *name,
                                const wchar_t *value)
{
    DWORD bytes = (DWORD)((wcslen(value) + 1) * sizeof(wchar_t));

    return RegSetValueExW(key, name, 0, REG_SZ, (const BYTE *)value, bytes) ==
           ERROR_SUCCESS;
}

static bool inst_reg_set_dword(HKEY key, const wchar_t *name, DWORD value)
{
    return RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE *)&value,
                          (DWORD)sizeof value) == ERROR_SUCCESS;
}

/* HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\<AppName> */
static void inst_uninstall_subkey(const wchar_t *name, wchar_t *dst,
                                  size_t cap)
{
    wchar_t safe[CD_NAME_CHARS];

    inst_arp_key_name(name, safe, sizeof safe / sizeof safe[0]);
    (void)swprintf(dst, cap, L"%ls%ls", INST_UNINSTALL_KEY, safe);
}

bool inst_write_uninstall_entry(const InstManifest *manifest,
                                const wchar_t *uninstaller,
                                const wchar_t *display_icon,
                                unsigned long long estimated_bytes,
                                wchar_t *error, size_t error_cap)
{
    wchar_t subkey[CD_PATH_CHARS];
    wchar_t uninstall_cmd[CD_PATH_CHARS * 2];
    wchar_t quiet_cmd[CD_PATH_CHARS * 2];
    HKEY key = NULL;
    LONG status;
    DWORD size_kib;

    if (manifest == NULL || uninstaller == NULL || uninstaller[0] == L'\0' ||
        manifest->install_dir[0] == L'\0') {
        inst_error(error, error_cap,
                   L"Список программ: не задан путь установки.");
        return false;
    }
    /*
     * The record keeps the exact subkey name, so a display name that was
     * sanitized differently by an older build still matches.
     */
    inst_uninstall_subkey((manifest->arp_key[0] != L'\0') ? manifest->arp_key
                                                          : manifest->app_name,
                          subkey, sizeof subkey / sizeof subkey[0]);
    if (swprintf(uninstall_cmd, sizeof uninstall_cmd / sizeof uninstall_cmd[0],
                 L"\"%ls\" --uninstall", uninstaller) < 0 ||
        swprintf(quiet_cmd, sizeof quiet_cmd / sizeof quiet_cmd[0],
                 L"\"%ls\" --uninstall --quiet", uninstaller) < 0) {
        inst_error(error, error_cap, L"Список программ: слишком длинный путь.");
        return false;
    }
    status = RegCreateKeyExW(HKEY_CURRENT_USER, subkey, 0, NULL,
                             REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &key,
                             NULL);
    if (status != ERROR_SUCCESS) {
        inst_error(error, error_cap,
                   L"Не удалось открыть раздел списка программ (код %ld).",
                   (long)status);
        return false;
    }
    size_kib = (estimated_bytes / 1024ull > 0xFFFFFFFFull)
                   ? 0xFFFFFFFFu
                   : (DWORD)(estimated_bytes / 1024ull);

    (void)inst_reg_set_string(
        key, L"DisplayName",
        (manifest->app_name[0] != L'\0') ? manifest->app_name
                                         : manifest->install_dir);
    (void)inst_reg_set_string(key, L"DisplayVersion", INST_VERSION);
    (void)inst_reg_set_string(
        key, L"DisplayIcon",
        (display_icon != NULL && display_icon[0] != L'\0') ? display_icon
                                                           : uninstaller);
    (void)inst_reg_set_string(key, L"InstallLocation", manifest->install_dir);
    /* [Shell] Publisher= / [System] Publisher=; blank when not configured. */
    (void)inst_reg_set_string(key, L"Publisher", manifest->publisher);
    (void)inst_reg_set_string(key, L"UninstallString", uninstall_cmd);
    (void)inst_reg_set_string(key, L"QuietUninstallString", quiet_cmd);
    (void)inst_reg_set_string(key, L"Language",
                              (manifest->language[0] != L'\0')
                                  ? manifest->language
                                  : L"ru");
    (void)inst_reg_set_dword(key, L"NoModify", 1);
    (void)inst_reg_set_dword(key, L"NoRepair", 1);
    (void)inst_reg_set_dword(key, L"EstimatedSize", size_kib);
    (void)RegCloseKey(key);
    return true;
}

bool inst_remove_uninstall_entry(const wchar_t *app_name, wchar_t *error,
                                 size_t error_cap)
{
    wchar_t subkey[CD_PATH_CHARS];
    LONG user_status;
    LONG machine_status;

    inst_uninstall_subkey(app_name, subkey, sizeof subkey / sizeof subkey[0]);
    /*
     * The entry is written for the current user, but an elevated install may
     * have used the machine hive: remove it from both, a missing key is fine.
     */
    user_status = RegDeleteKeyW(HKEY_CURRENT_USER, subkey);
    machine_status = RegDeleteKeyW(HKEY_LOCAL_MACHINE, subkey);
    if (user_status != ERROR_SUCCESS && user_status != ERROR_FILE_NOT_FOUND &&
        user_status != ERROR_PATH_NOT_FOUND) {
        inst_error(error, error_cap,
                   L"Не удалось удалить запись списка программ (код %ld).",
                   (long)user_status);
        return false;
    }
    if (machine_status != ERROR_SUCCESS &&
        machine_status != ERROR_FILE_NOT_FOUND &&
        machine_status != ERROR_PATH_NOT_FOUND) {
        inst_error(error, error_cap,
                   L"Не удалось удалить запись списка программ (код %ld).",
                   (long)machine_status);
        return false;
    }
    return true;
}

/* ---- uninstaller file ------------------------------------------------- */

bool inst_uninstaller_path(const wchar_t *install_dir, wchar_t *dst,
                           size_t cap)
{
    if (install_dir == NULL || install_dir[0] == L'\0') {
        return false;
    }
    return cd_path_join(dst, cap, install_dir, INST_UNINSTALLER_NAME);
}

bool inst_copy_self(const wchar_t *destination, wchar_t *error,
                    size_t error_cap)
{
    wchar_t self[CD_PATH_CHARS];

    if (destination == NULL || destination[0] == L'\0') {
        inst_error(error, error_cap, L"unins000.exe: не задан путь.");
        return false;
    }
    if (!inst_self_path(self, sizeof self / sizeof self[0])) {
        inst_error(error, error_cap, L"Не удалось определить файл программы.");
        return false;
    }
    if (cd_string_equal_i(self, destination)) {
        return true;                 /* already running as unins000.exe */
    }
    (void)inst_remove_file(destination);
    if (!CopyFileW(self, destination, FALSE)) {
        inst_error(error, error_cap, L"Не удалось создать %ls (код %lu).",
                   destination, (unsigned long)GetLastError());
        return false;
    }
    return true;
}






