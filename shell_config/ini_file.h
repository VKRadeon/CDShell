/*
 * ini_file.h - small UTF-16/text INI reader.
 */

#ifndef CD_INI_FILE_H
#define CD_INI_FILE_H

#include <stdbool.h>
#include <stddef.h>
#include <wchar.h>

typedef struct IniEntry {
    wchar_t *section;
    wchar_t *key;
    wchar_t *value;
} IniEntry;

typedef struct IniFile {
    IniEntry *entries;
    size_t count;
    size_t capacity;
} IniFile;

bool ini_file_load(IniFile *ini, const wchar_t *path);
void ini_file_free(IniFile *ini);

const wchar_t *ini_get(const IniFile *ini, const wchar_t *section,
                       const wchar_t *key);
bool ini_has_key(const IniFile *ini, const wchar_t *section,
                 const wchar_t *key);
int ini_get_int(const IniFile *ini, const wchar_t *section,
                const wchar_t *key, int fallback);
double ini_get_double(const IniFile *ini, const wchar_t *section,
                      const wchar_t *key, double fallback);
bool ini_get_bool(const IniFile *ini, const wchar_t *section,
                  const wchar_t *key, bool fallback);

#endif /* CD_INI_FILE_H */
