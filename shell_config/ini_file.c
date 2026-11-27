/*
 * ini_file.c - UTF-8/UTF-16 INI reader with case-insensitive keys.
 */

#include "ini_file.h"
#include "path_util.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#define INI_MAX_BYTES (16u * 1024u * 1024u)
#define INI_SECTION_CHARS 128

static wchar_t *ini_decode_utf16(const unsigned char *data, size_t bytes,
                                 bool big_endian)
{
    size_t chars = bytes / 2;
    size_t i;
    wchar_t *out = (wchar_t *)malloc((chars + 1) * sizeof(wchar_t));

    if (out == NULL) {
        return NULL;
    }
    for (i = 0; i < chars; i++) {
        unsigned char lo = data[i * 2];
        unsigned char hi = data[i * 2 + 1];
        out[i] = big_endian
                     ? (wchar_t)(((unsigned)lo << 8) | hi)
                     : (wchar_t)(((unsigned)hi << 8) | lo);
    }
    out[chars] = L'\0';
    return out;
}

static wchar_t *ini_decode_codepage(const unsigned char *data, size_t bytes,
                                    UINT codepage, DWORD flags)
{
    int count;
    wchar_t *out;

    if (bytes == 0) {
        return cd_wcsdup(L"");
    }
    count = MultiByteToWideChar(codepage, flags, (LPCCH)data, (int)bytes,
                                NULL, 0);
    if (count <= 0) {
        return NULL;
    }
    out = (wchar_t *)malloc(((size_t)count + 1) * sizeof(wchar_t));
    if (out == NULL) {
        return NULL;
    }
    if (MultiByteToWideChar(codepage, flags, (LPCCH)data, (int)bytes,
                            out, count) != count) {
        free(out);
        return NULL;
    }
    out[count] = L'\0';
    return out;
}

static wchar_t *ini_decode_text(const unsigned char *data, size_t bytes)
{
    wchar_t *text;

    if (bytes >= 2 && data[0] == 0xFF && data[1] == 0xFE) {
        return ini_decode_utf16(data + 2, bytes - 2, false);
    }
    if (bytes >= 2 && data[0] == 0xFE && data[1] == 0xFF) {
        return ini_decode_utf16(data + 2, bytes - 2, true);
    }
    if (bytes >= 3 && data[0] == 0xEF && data[1] == 0xBB &&
        data[2] == 0xBF) {
        return ini_decode_codepage(data + 3, bytes - 3, CP_UTF8,
                                   MB_ERR_INVALID_CHARS);
    }
    text = ini_decode_codepage(data, bytes, CP_UTF8, MB_ERR_INVALID_CHARS);
    if (text != NULL) {
        return text;
    }
    return ini_decode_codepage(data, bytes, CP_ACP, 0);
}

static bool ini_add(IniFile *ini, const wchar_t *section, const wchar_t *key,
                    const wchar_t *value)
{
    IniEntry *entry;
    IniEntry *grown;
    size_t capacity;
    wchar_t *copy_section;
    wchar_t *copy_key;
    wchar_t *copy_value;

    if (ini->count >= 10000u) {
        return false;
    }
    if (ini->count == ini->capacity) {
        capacity = ini->capacity == 0 ? 32 : ini->capacity * 2;
        grown = (IniEntry *)realloc(ini->entries,
                                    capacity * sizeof(IniEntry));
        if (grown == NULL) {
            return false;
        }
        ini->entries = grown;
        ini->capacity = capacity;
    }
    copy_section = cd_wcsdup(section != NULL ? section : L"");
    copy_key = cd_wcsdup(key != NULL ? key : L"");
    copy_value = cd_wcsdup(value != NULL ? value : L"");
    if (copy_section == NULL || copy_key == NULL || copy_value == NULL) {
        free(copy_section);
        free(copy_key);
        free(copy_value);
        return false;
    }
    entry = &ini->entries[ini->count++];
    entry->section = copy_section;
    entry->key = copy_key;
    entry->value = copy_value;
    return true;
}

static void ini_parse(IniFile *ini, wchar_t *text)
{
    wchar_t section[INI_SECTION_CHARS];
    wchar_t *line = text;

    section[0] = L'\0';
    while (line != NULL && *line != L'\0') {
        wchar_t *next = wcschr(line, L'\n');
        size_t len;

        if (next != NULL) {
            *next = L'\0';
            next++;
        }
        len = wcslen(line);
        if (len > 0 && line[len - 1] == L'\r') {
            line[len - 1] = L'\0';
        }
        cd_string_trim(line);
        if (line[0] == L'\0' || line[0] == L';' || line[0] == L'#') {
            line = next;
            continue;
        }
        if (line[0] == L'[') {
            wchar_t *close = wcschr(line + 1, L']');
            if (close != NULL) {
                *close = L'\0';
                cd_string_trim(line + 1);
                cd_string_copy(section, sizeof section / sizeof section[0],
                               line + 1);
            }
        } else {
            wchar_t *equals = wcschr(line, L'=');
            if (equals != NULL) {
                wchar_t *key;
                wchar_t *value;

                *equals = L'\0';
                key = line;
                value = equals + 1;
                cd_string_trim(key);
                cd_string_trim(value);
                len = wcslen(value);
                if (len >= 2 &&
                    ((value[0] == L'"' && value[len - 1] == L'"') ||
                     (value[0] == L'\'' && value[len - 1] == L'\''))) {
                    value[len - 1] = L'\0';
                    value++;
                }
                if (key[0] != L'\0') {
                    (void)ini_add(ini, section, key, value);
                }
            }
        }
        line = next;
    }
}

bool ini_file_load(IniFile *ini, const wchar_t *path)
{
    HANDLE file;
    LARGE_INTEGER size;
    unsigned char *data;
    DWORD total = 0;
    DWORD offset = 0;
    wchar_t *text;
    bool ok = false;

    if (ini == NULL) {
        return false;
    }
    ini->entries = NULL;
    ini->count = 0;
    ini->capacity = 0;
    if (path == NULL || path[0] == L'\0') {
        return false;
    }
    file = CreateFileW(path, GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 ||
        size.QuadPart > (LONGLONG)INI_MAX_BYTES) {
        CloseHandle(file);
        return false;
    }
    total = (DWORD)size.QuadPart;
    data = (unsigned char *)malloc((size_t)total + 2);
    if (data == NULL) {
        CloseHandle(file);
        return false;
    }
    while (offset < total) {
        DWORD got = 0;
        DWORD chunk = total - offset;

        if (!ReadFile(file, data + offset, chunk, &got, NULL) || got == 0) {
            break;
        }
        offset += got;
    }
    CloseHandle(file);
    if (offset != total) {
        free(data);
        return false;
    }
    data[total] = 0;
    data[total + 1] = 0;
    text = ini_decode_text(data, (size_t)total);
    free(data);
    if (text == NULL) {
        return false;
    }
    ini_parse(ini, text);
    free(text);
    ok = true;
    return ok;
}

void ini_file_free(IniFile *ini)
{
    size_t i;

    if (ini == NULL) {
        return;
    }
    for (i = 0; i < ini->count; i++) {
        free(ini->entries[i].section);
        free(ini->entries[i].key);
        free(ini->entries[i].value);
    }
    free(ini->entries);
    ini->entries = NULL;
    ini->count = 0;
    ini->capacity = 0;
}

const wchar_t *ini_get(const IniFile *ini, const wchar_t *section,
                       const wchar_t *key)
{
    size_t i;

    if (ini == NULL || key == NULL) {
        return NULL;
    }
    for (i = ini->count; i > 0; i--) {
        const IniEntry *entry = &ini->entries[i - 1];
        if (cd_string_equal_i(entry->section, section != NULL ? section : L"") &&
            cd_string_equal_i(entry->key, key)) {
            return entry->value;
        }
    }
    return NULL;
}

bool ini_has_key(const IniFile *ini, const wchar_t *section,
                 const wchar_t *key)
{
    return ini_get(ini, section, key) != NULL;
}

int ini_get_int(const IniFile *ini, const wchar_t *section,
                const wchar_t *key, int fallback)
{
    const wchar_t *text = ini_get(ini, section, key);
    wchar_t *end = NULL;
    long value;

    if (text == NULL || text[0] == L'\0') {
        return fallback;
    }
    value = wcstol(text, &end, 10);
    if (end == text) {
        return fallback;
    }
    return (int)value;
}

double ini_get_double(const IniFile *ini, const wchar_t *section,
                      const wchar_t *key, double fallback)
{
    const wchar_t *text = ini_get(ini, section, key);
    wchar_t *end = NULL;
    double value;

    if (text == NULL || text[0] == L'\0') {
        return fallback;
    }
    value = wcstod(text, &end);
    if (end == text || !isfinite(value)) {
        return fallback;
    }
    return value;
}

bool ini_get_bool(const IniFile *ini, const wchar_t *section,
                  const wchar_t *key, bool fallback)
{
    const wchar_t *text = ini_get(ini, section, key);

    if (text == NULL || text[0] == L'\0') {
        return fallback;
    }
    if (_wcsicmp(text, L"1") == 0 || _wcsicmp(text, L"true") == 0 ||
        _wcsicmp(text, L"yes") == 0 || _wcsicmp(text, L"on") == 0 ||
        _wcsicmp(text, L"да") == 0) {
        return true;
    }
    if (_wcsicmp(text, L"0") == 0 || _wcsicmp(text, L"false") == 0 ||
        _wcsicmp(text, L"no") == 0 || _wcsicmp(text, L"off") == 0 ||
        _wcsicmp(text, L"нет") == 0) {
        return false;
    }
    return fallback;
}
