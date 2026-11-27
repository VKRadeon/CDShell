/*
 * i18n.h - Russian/English strings for the shell UI.
 */

#ifndef CD_I18N_H
#define CD_I18N_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#include "collection.h"

typedef enum UiLanguage {
    UI_LANG_RU = 0,
    UI_LANG_EN = 1
} UiLanguage;

typedef enum UiTextId {
    TXT_INSTALL = 0,
    TXT_RUN,
    TXT_INSTALL_N,
    TXT_MUSIC_STOP,
    TXT_MUSIC_PLAY,
    TXT_MUSIC_MISSING,
    TXT_MUSIC_ERROR,
    TXT_CREATE_FOLDERS,
    TXT_INSTALL_PATH,
    TXT_SELECT_FOLDER,
    TXT_GAME_COLUMN,
    TXT_TYPE_COLUMN,
    TXT_SIZE_COLUMN,
    TXT_STATUS_COLUMN,
    TXT_TYPE_RAR,
    TXT_TYPE_EXE,
    TXT_INSTALLED,
    TXT_EMPTY,
    TXT_READY,
    TXT_SELECT_ITEM,
    TXT_NO_COVER,
    TXT_SCAN_ERROR,
    TXT_CONTENT_MISSING,
    TXT_SIM_INSTALL,
    TXT_SIM_RUN,
    TXT_SIM_DONE,
    TXT_FOUND,
    TXT_SELECTED,
    TXT_FREE_ON,
    TXT_UNKNOWN,
    TXT_INFO_TYPE,
    TXT_INFO_SIZE,
    TXT_INFO_STATUS,
    TXT_INFO_TARGET,
    TXT_INFO_COVER,
    TXT_INFO_ARGS,
    TXT_INFO_WORKDIR,
    TXT_INFO_RUN_AFTER,
    TXT_INFO_RUN_AFTER_REG,
    TXT_INFO_SHORTCUTS,
    TXT_MB,
    TXT_GB,
    TXT_KB,
    TXT_BYTES,
    TXT_THEME,
    TXT_CANCEL,
    TXT_CANCELLED,
    TXT_SELECT_INSTALL_FOLDER,
    TXT_WORK_INSTALL,
    TXT_WORK_RUN,
    TXT_WORK_STARTED,
    TXT_WORK_FAILED,
    TXT_WORK_SKIPPED,
    TXT_INSTALL_ERROR,
    TXT_UNINSTALL_TITLE,
    TXT_UNINSTALL_CONFIRM,
    TXT_UNINSTALL_DONE,
    TXT_UNINSTALL_FAILED,
    TXT_VOLUME_TITLE,
    TXT_VOLUME_TEXT,
    TXT_VOLUME_MISSING,
    TXT_COUNT
} UiTextId;

UiLanguage i18n_language_from_settings(ShellLanguage language);
/* "ru"/"en" (as stored in uninstall.dat); anything else follows Windows. */
UiLanguage i18n_language_from_code(const wchar_t *code);
void i18n_set_language(UiLanguage language);
UiLanguage i18n_language(void);
const wchar_t *i18n_text(UiTextId id);

void i18n_format_size(uint64_t bytes, wchar_t *dst, size_t cap);
void i18n_format_mb(uint64_t bytes, wchar_t *dst, size_t cap);
void i18n_format_gb(uint64_t bytes, wchar_t *dst, size_t cap);

#endif /* CD_I18N_H */
