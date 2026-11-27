/*
 * path_util.h - small UTF-16 path and string helpers used by the shell.
 */

#ifndef CD_PATH_UTIL_H
#define CD_PATH_UTIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#define CD_PATH_CHARS 1024
#define CD_NAME_CHARS 256

void cd_path_exe_dir(wchar_t *dst, size_t cap);
void cd_path_exe_name(wchar_t *dst, size_t cap);

bool cd_path_is_absolute(const wchar_t *path);
bool cd_path_join(wchar_t *dst, size_t cap, const wchar_t *dir,
                  const wchar_t *leaf);
bool cd_path_join3(wchar_t *dst, size_t cap, const wchar_t *a,
                   const wchar_t *b, const wchar_t *c);
void cd_path_dirname(const wchar_t *path, wchar_t *dst, size_t cap);
void cd_path_filename(const wchar_t *path, wchar_t *dst, size_t cap);
void cd_path_stem(const wchar_t *filename, wchar_t *dst, size_t cap);
void cd_path_root(const wchar_t *path, wchar_t *dst, size_t cap);

bool cd_path_file_exists(const wchar_t *path);
bool cd_path_dir_exists(const wchar_t *path);
bool cd_path_file_size(const wchar_t *path, uint64_t *out_size);

bool cd_ends_with_i(const wchar_t *text, const wchar_t *suffix);
bool cd_starts_with_i(const wchar_t *text, const wchar_t *prefix);
bool cd_string_equal_i(const wchar_t *a, const wchar_t *b);

void cd_string_copy(wchar_t *dst, size_t cap, const wchar_t *src);
void cd_string_trim(wchar_t *text);
void cd_string_strip_trailing_slashes(wchar_t *text);
void cd_string_ensure_trailing_slash(wchar_t *text, size_t cap);
wchar_t *cd_wcsdup(const wchar_t *text);

bool cd_find_file(wchar_t *dst, size_t cap, const wchar_t *dir,
                  const wchar_t *const *names);

#endif /* CD_PATH_UTIL_H */
