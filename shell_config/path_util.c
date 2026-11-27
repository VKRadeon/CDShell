/*
 * path_util.c - UTF-16 path and string helpers.
 */

#include "path_util.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>

#include <stdlib.h>
#include <wchar.h>
#include <wctype.h>

static bool cd_is_sep(wchar_t ch)
{
    return ch == L'\\' || ch == L'/';
}

bool cd_path_is_absolute(const wchar_t *path)
{
    if (path == NULL || path[0] == L'\0') {
        return false;
    }
    if (path[0] == L'\\' && path[1] == L'\\') {
        return true;
    }
    if (((path[0] >= L'A' && path[0] <= L'Z') ||
         (path[0] >= L'a' && path[0] <= L'z')) &&
        path[1] == L':') {
        return true;
    }
    return false;
}

void cd_string_copy(wchar_t *dst, size_t cap, const wchar_t *src)
{
    size_t i = 0;

    if (dst == NULL || cap == 0) {
        return;
    }
    if (src != NULL) {
        while (src[i] != L'\0' && i + 1 < cap) {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = L'\0';
}

void cd_path_exe_dir(wchar_t *dst, size_t cap)
{
    DWORD len;
    size_t i;

    if (dst == NULL || cap == 0) {
        return;
    }
    dst[0] = L'\0';
    len = GetModuleFileNameW(NULL, dst, (DWORD)cap);
    if (len == 0 || (size_t)len >= cap) {
        dst[0] = L'\0';
        return;
    }
    i = (size_t)len;
    while (i > 0 && !cd_is_sep(dst[i - 1])) {
        i--;
    }
    if (i == 0) {
        dst[0] = L'\0';
        return;
    }
    dst[i] = L'\0';
    if (i > 1 && i + 1 < cap && !cd_is_sep(dst[i - 1])) {
        dst[i] = L'\\';
        dst[i + 1] = L'\0';
    }
}

void cd_path_exe_name(wchar_t *dst, size_t cap)
{
    wchar_t path[CD_PATH_CHARS];

    if (dst == NULL || cap == 0) {
        return;
    }
    dst[0] = L'\0';
    if (GetModuleFileNameW(NULL, path,
                           (DWORD)(sizeof path / sizeof path[0])) == 0) {
        return;
    }
    cd_path_filename(path, dst, cap);
}

bool cd_path_join(wchar_t *dst, size_t cap, const wchar_t *dir,
                  const wchar_t *leaf)
{
    size_t pos = 0;

    if (dst == NULL || cap == 0) {
        return false;
    }
    dst[0] = L'\0';

    if (leaf != NULL && cd_path_is_absolute(leaf)) {
        cd_string_copy(dst, cap, leaf);
        return dst[0] != L'\0';
    }

    if (dir != NULL) {
        while (dir[pos] != L'\0' && pos + 1 < cap) {
            dst[pos] = dir[pos];
            pos++;
        }
        if (dir[pos] != L'\0') {
            dst[0] = L'\0';
            return false;
        }
        while (pos > 0 && cd_is_sep(dst[pos - 1])) {
            if (pos == 3 && dst[1] == L':') {
                break;
            }
            pos--;
        }
    }

    if (leaf != NULL && leaf[0] != L'\0') {
        const wchar_t *p = leaf;

        while (cd_is_sep(*p)) {
            p++;
        }
        if (pos > 0) {
            if (pos + 1 >= cap) {
                dst[0] = L'\0';
                return false;
            }
            dst[pos++] = L'\\';
        }
        while (*p != L'\0') {
            if (pos + 1 >= cap) {
                dst[0] = L'\0';
                return false;
            }
            dst[pos++] = *p++;
        }
    }
    dst[pos] = L'\0';
    return true;
}

bool cd_path_join3(wchar_t *dst, size_t cap, const wchar_t *a,
                   const wchar_t *b, const wchar_t *c)
{
    wchar_t tmp[CD_PATH_CHARS];

    if (!cd_path_join(tmp, sizeof tmp / sizeof tmp[0], a, b)) {
        if (dst != NULL && cap > 0) {
            dst[0] = L'\0';
        }
        return false;
    }
    return cd_path_join(dst, cap, tmp, c);
}

void cd_path_dirname(const wchar_t *path, wchar_t *dst, size_t cap)
{
    size_t len;
    size_t i;

    if (dst == NULL || cap == 0) {
        return;
    }
    dst[0] = L'\0';
    if (path == NULL) {
        return;
    }
    len = wcslen(path);
    i = len;
    while (i > 0 && !cd_is_sep(path[i - 1])) {
        i--;
    }
    if (i == 0) {
        return;
    }
    if (i > cap - 1) {
        i = cap - 1;
    }
    memcpy(dst, path, i * sizeof(wchar_t));
    dst[i] = L'\0';
}

void cd_path_filename(const wchar_t *path, wchar_t *dst, size_t cap)
{
    size_t len;
    size_t i;

    if (dst == NULL || cap == 0) {
        return;
    }
    dst[0] = L'\0';
    if (path == NULL) {
        return;
    }
    len = wcslen(path);
    i = len;
    while (i > 0 && !cd_is_sep(path[i - 1])) {
        i--;
    }
    cd_string_copy(dst, cap, path + i);
}

void cd_path_stem(const wchar_t *filename, wchar_t *dst, size_t cap)
{
    size_t len;
    size_t i;

    if (dst == NULL || cap == 0) {
        return;
    }
    cd_path_filename(filename, dst, cap);
    len = wcslen(dst);
    i = len;
    while (i > 0 && dst[i - 1] != L'.') {
        i--;
    }
    if (i > 1 && i <= len) {
        dst[i - 1] = L'\0';
    }
}

void cd_path_root(const wchar_t *path, wchar_t *dst, size_t cap)
{
    size_t i;
    size_t slashes = 0;

    if (dst == NULL || cap == 0) {
        return;
    }
    dst[0] = L'\0';
    if (path == NULL) {
        return;
    }
    if (path[0] == L'\\' && path[1] == L'\\') {
        for (i = 2; path[i] != L'\0'; i++) {
            if (cd_is_sep(path[i])) {
                slashes++;
                if (slashes == 2) {
                    size_t n = i + 1;
                    if (n >= cap) {
                        n = cap - 1;
                    }
                    memcpy(dst, path, n * sizeof(wchar_t));
                    dst[n] = L'\0';
                    return;
                }
            }
        }
        cd_string_copy(dst, cap, path);
        return;
    }
    if (((path[0] >= L'A' && path[0] <= L'Z') ||
         (path[0] >= L'a' && path[0] <= L'z')) &&
        path[1] == L':') {
        if (path[2] != L'\0' && cd_is_sep(path[2])) {
            cd_string_copy(dst, cap, L"C:\\");
            dst[0] = path[0];
        }
    }
}

bool cd_path_file_exists(const wchar_t *path)
{
    DWORD attrs;

    if (path == NULL || path[0] == L'\0') {
        return false;
    }
    attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES &&
           (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool cd_path_dir_exists(const wchar_t *path)
{
    DWORD attrs;

    if (path == NULL || path[0] == L'\0') {
        return false;
    }
    attrs = GetFileAttributesW(path);
    return attrs != INVALID_FILE_ATTRIBUTES &&
           (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool cd_path_file_size(const wchar_t *path, uint64_t *out_size)
{
    WIN32_FILE_ATTRIBUTE_DATA data;

    if (out_size != NULL) {
        *out_size = 0;
    }
    if (path == NULL || path[0] == L'\0' || out_size == NULL) {
        return false;
    }
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &data)) {
        return false;
    }
    if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return false;
    }
    *out_size = ((uint64_t)data.nFileSizeHigh << 32) | data.nFileSizeLow;
    return true;
}

bool cd_ends_with_i(const wchar_t *text, const wchar_t *suffix)
{
    size_t text_len;
    size_t suffix_len;

    if (text == NULL || suffix == NULL) {
        return false;
    }
    text_len = wcslen(text);
    suffix_len = wcslen(suffix);
    if (suffix_len > text_len) {
        return false;
    }
    return _wcsicmp(text + (text_len - suffix_len), suffix) == 0;
}

bool cd_starts_with_i(const wchar_t *text, const wchar_t *prefix)
{
    if (text == NULL || prefix == NULL) {
        return false;
    }
    return _wcsnicmp(text, prefix, wcslen(prefix)) == 0;
}

bool cd_string_equal_i(const wchar_t *a, const wchar_t *b)
{
    if (a == NULL || b == NULL) {
        return a == b;
    }
    return _wcsicmp(a, b) == 0;
}

void cd_string_trim(wchar_t *text)
{
    size_t start = 0;
    size_t len;
    size_t i;

    if (text == NULL) {
        return;
    }
    while (text[start] != L'\0' &&
           (text[start] == L' ' || text[start] == L'\t' ||
            text[start] == L'\r' || text[start] == L'\n')) {
        start++;
    }
    len = wcslen(text);
    while (len > start &&
           (text[len - 1] == L' ' || text[len - 1] == L'\t' ||
            text[len - 1] == L'\r' || text[len - 1] == L'\n')) {
        len--;
    }
    if (start > 0) {
        for (i = 0; i + start < len; i++) {
            text[i] = text[start + i];
        }
        text[i] = L'\0';
    } else {
        text[len] = L'\0';
    }
}

void cd_string_strip_trailing_slashes(wchar_t *text)
{
    size_t len;

    if (text == NULL) {
        return;
    }
    len = wcslen(text);
    while (len > 3 && cd_is_sep(text[len - 1])) {
        text[--len] = L'\0';
    }
    if (len == 3 && text[1] == L':' && cd_is_sep(text[2])) {
        text[3] = L'\0';
    }
}

void cd_string_ensure_trailing_slash(wchar_t *text, size_t cap)
{
    size_t len;

    if (text == NULL || cap == 0) {
        return;
    }
    len = wcslen(text);
    if (len == 0 || len + 1 >= cap) {
        return;
    }
    if (text[len - 1] != L'\\' && text[len - 1] != L'/') {
        text[len] = L'\\';
        text[len + 1] = L'\0';
    }
}

wchar_t *cd_wcsdup(const wchar_t *text)
{
    size_t len;
    wchar_t *copy;

    if (text == NULL) {
        return NULL;
    }
    len = wcslen(text) + 1;
    copy = (wchar_t *)malloc(len * sizeof(wchar_t));
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, text, len * sizeof(wchar_t));
    return copy;
}

bool cd_find_file(wchar_t *dst, size_t cap, const wchar_t *dir,
                  const wchar_t *const *names)
{
    size_t i;
    wchar_t path[CD_PATH_CHARS];

    if (dst == NULL || cap == 0) {
        return false;
    }
    dst[0] = L'\0';
    if (names == NULL) {
        return false;
    }
    for (i = 0; names[i] != NULL; i++) {
        if (!cd_path_join(path, sizeof path / sizeof path[0], dir, names[i])) {
            continue;
        }
        if (cd_path_file_exists(path)) {
            cd_string_copy(dst, cap, path);
            return true;
        }
    }
    return false;
}
