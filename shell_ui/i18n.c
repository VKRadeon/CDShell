/*
 * i18n.c - Russian and English UI text tables.
 */

#include "i18n.h"

#include "common.h"

static const wchar_t *const g_ru[TXT_COUNT] = {
    [TXT_INSTALL] = L"Установить",
    [TXT_RUN] = L"Запустить",
    [TXT_INSTALL_N] = L"Установить (%llu)",
    [TXT_MUSIC_STOP] = L"Остановить музыку",
    [TXT_MUSIC_PLAY] = L"Включить музыку",
    [TXT_MUSIC_MISSING] = L"Музыка не найдена",
    [TXT_MUSIC_ERROR] = L"Не удалось запустить музыку",
    [TXT_CREATE_FOLDERS] = L"Создавать папки автоматически",
    [TXT_INSTALL_PATH] = L"Папка установки:",
    [TXT_SELECT_FOLDER] = L"Выберите папку установки",
    [TXT_GAME_COLUMN] = L"Игра / Программа",
    [TXT_TYPE_COLUMN] = L"Тип",
    [TXT_SIZE_COLUMN] = L"Размер",
    [TXT_STATUS_COLUMN] = L"Статус",
    [TXT_TYPE_RAR] = L"RAR",
    [TXT_TYPE_EXE] = L"EXE",
    [TXT_INSTALLED] = L"Установлено",
    [TXT_EMPTY] = L"—",
    [TXT_READY] = L"Готово к работе",
    [TXT_SELECT_ITEM] = L"Выберите игру или программу",
    [TXT_NO_COVER] = L"Нет обложки",
    [TXT_SCAN_ERROR] = L"Не удалось прочитать папку",
    [TXT_CONTENT_MISSING] = L"Папка Content не найдена рядом с программой",
    [TXT_SIM_INSTALL] = L"Установка: %ls (%d%%)",
    [TXT_SIM_RUN] = L"Запуск: %ls (%d%%)",
    [TXT_SIM_DONE] = L"Готово",
    [TXT_FOUND] = L"Найдено",
    [TXT_SELECTED] = L"Выбрано",
    [TXT_FREE_ON] = L"Свободно на",
    [TXT_UNKNOWN] = L"неизвестно",
    [TXT_INFO_TYPE] = L"Тип:",
    [TXT_INFO_SIZE] = L"Размер:",
    [TXT_INFO_STATUS] = L"Статус:",
    [TXT_INFO_TARGET] = L"Папка установки:",
    [TXT_INFO_COVER] = L"Обложка:",
    [TXT_INFO_ARGS] = L"Параметры:",
    [TXT_INFO_WORKDIR] = L"Рабочая папка:",
    [TXT_INFO_RUN_AFTER] = L"После распаковки:",
    [TXT_INFO_RUN_AFTER_REG] = L"После распаковки (реестр):",
    [TXT_INFO_SHORTCUTS] = L"Ярлыки:",
    [TXT_MB] = L"МБ",
    [TXT_GB] = L"ГБ",
    [TXT_KB] = L"КБ",
    [TXT_BYTES] = L"Б",
    [TXT_THEME] = L"Тема",
    [TXT_CANCEL] = L"Отмена",
    [TXT_CANCELLED] = L"Установка отменена",
    [TXT_SELECT_INSTALL_FOLDER] = L"Выберите папку для установки «%ls»",
    [TXT_WORK_INSTALL] = L"Установка…",
    [TXT_WORK_RUN] = L"Запуск…",
    [TXT_WORK_STARTED] = L"Запущено",
    [TXT_WORK_FAILED] = L"Ошибка",
    [TXT_WORK_SKIPPED] = L"Отменено",
    [TXT_INSTALL_ERROR] = L"Не удалось начать установку",
    [TXT_UNINSTALL_TITLE] = L"Удаление программы",
    [TXT_UNINSTALL_CONFIRM] = L"Удалить «%ls» с этого компьютера?",
    [TXT_UNINSTALL_DONE] = L"Программа удалена",
    [TXT_UNINSTALL_FAILED] = L"Не удалось удалить программу",
    [TXT_VOLUME_TITLE] = L"Смена диска",
    [TXT_VOLUME_TEXT] =
        L"Для продолжения распаковки нужен том:\n%ls\n\n"
        L"Вставьте диск и нажмите «Да» — поиск повторится.\n"
        L"«Нет» — указать папку с этим томом, «Отмена» — прервать установку.",
    [TXT_VOLUME_MISSING] =
        L"Том не найден. Вставьте диск с этим томом и повторите поиск."
};

static const wchar_t *const g_en[TXT_COUNT] = {
    [TXT_INSTALL] = L"Install",
    [TXT_RUN] = L"Run",
    [TXT_INSTALL_N] = L"Install (%llu)",
    [TXT_MUSIC_STOP] = L"Stop music",
    [TXT_MUSIC_PLAY] = L"Play music",
    [TXT_MUSIC_MISSING] = L"No music found",
    [TXT_MUSIC_ERROR] = L"Could not start the music",
    [TXT_CREATE_FOLDERS] = L"Create folders automatically",
    [TXT_INSTALL_PATH] = L"Install folder:",
    [TXT_SELECT_FOLDER] = L"Select the installation folder",
    [TXT_GAME_COLUMN] = L"Game / Program",
    [TXT_TYPE_COLUMN] = L"Type",
    [TXT_SIZE_COLUMN] = L"Size",
    [TXT_STATUS_COLUMN] = L"Status",
    [TXT_TYPE_RAR] = L"RAR",
    [TXT_TYPE_EXE] = L"EXE",
    [TXT_INSTALLED] = L"Installed",
    [TXT_EMPTY] = L"—",
    [TXT_READY] = L"Ready",
    [TXT_SELECT_ITEM] = L"Select a game or program",
    [TXT_NO_COVER] = L"No cover",
    [TXT_SCAN_ERROR] = L"Could not read the folder",
    [TXT_CONTENT_MISSING] = L"The Content folder was not found next to the program",
    [TXT_SIM_INSTALL] = L"Installing: %ls (%d%%)",
    [TXT_SIM_RUN] = L"Running: %ls (%d%%)",
    [TXT_SIM_DONE] = L"Done",
    [TXT_FOUND] = L"Found",
    [TXT_SELECTED] = L"Selected",
    [TXT_FREE_ON] = L"Free on",
    [TXT_UNKNOWN] = L"unknown",
    [TXT_INFO_TYPE] = L"Type:",
    [TXT_INFO_SIZE] = L"Size:",
    [TXT_INFO_STATUS] = L"Status:",
    [TXT_INFO_TARGET] = L"Target folder:",
    [TXT_INFO_COVER] = L"Cover:",
    [TXT_INFO_ARGS] = L"Arguments:",
    [TXT_INFO_WORKDIR] = L"Working folder:",
    [TXT_INFO_RUN_AFTER] = L"After extraction:",
    [TXT_INFO_RUN_AFTER_REG] = L"After extraction (registry):",
    [TXT_INFO_SHORTCUTS] = L"Shortcuts:",
    [TXT_MB] = L"MB",
    [TXT_GB] = L"GB",
    [TXT_KB] = L"KB",
    [TXT_BYTES] = L"B",
    [TXT_THEME] = L"Theme",
    [TXT_CANCEL] = L"Cancel",
    [TXT_CANCELLED] = L"Installation cancelled",
    [TXT_SELECT_INSTALL_FOLDER] = L"Select installation folder for \"%ls\"",
    [TXT_WORK_INSTALL] = L"Installing…",
    [TXT_WORK_RUN] = L"Running…",
    [TXT_WORK_STARTED] = L"Started",
    [TXT_WORK_FAILED] = L"Failed",
    [TXT_WORK_SKIPPED] = L"Cancelled",
    [TXT_INSTALL_ERROR] = L"Could not start the installation",
    [TXT_UNINSTALL_TITLE] = L"Uninstall",
    [TXT_UNINSTALL_CONFIRM] = L"Remove \"%ls\" from this computer?",
    [TXT_UNINSTALL_DONE] = L"The program was removed",
    [TXT_UNINSTALL_FAILED] = L"Could not remove the program",
    [TXT_VOLUME_TITLE] = L"Insert the disk",
    [TXT_VOLUME_TEXT] =
        L"The archive needs the following volume:\n%ls\n\n"
        L"Insert the disk and press Yes to retry the search.\n"
        L"No lets you pick the folder holding the volume, Cancel aborts the "
        L"installation.",
    [TXT_VOLUME_MISSING] =
        L"The volume was not found. Insert the disk with it and retry."
};

static UiLanguage g_language = UI_LANG_RU;

UiLanguage i18n_language_from_settings(ShellLanguage language)
{
    LANGID id;

    if (language == SHELL_LANG_RU) {
        return UI_LANG_RU;
    }
    if (language == SHELL_LANG_EN) {
        return UI_LANG_EN;
    }
    id = GetUserDefaultUILanguage();
    if ((id & 0xFFu) == 0x19u) {
        return UI_LANG_RU;
    }
    return UI_LANG_EN;
}

/*
 * Language recorded in uninstall.dat.  The uninstaller has no autorun.ini, so
 * an absent or unknown value means "follow the Windows UI language".
 */
UiLanguage i18n_language_from_code(const wchar_t *code)
{
    if (code != NULL) {
        if (_wcsicmp(code, L"ru") == 0) {
            return UI_LANG_RU;
        }
        if (_wcsicmp(code, L"en") == 0) {
            return UI_LANG_EN;
        }
    }
    return i18n_language_from_settings(SHELL_LANG_AUTO);
}

void i18n_set_language(UiLanguage language)
{
    g_language = language;
}

UiLanguage i18n_language(void)
{
    return g_language;
}

const wchar_t *i18n_text(UiTextId id)
{
    const wchar_t *text;

    if (id < 0 || id >= TXT_COUNT) {
        return L"";
    }
    text = (g_language == UI_LANG_EN) ? g_en[id] : g_ru[id];
    return text != NULL ? text : L"";
}

void i18n_format_size(uint64_t bytes, wchar_t *dst, size_t cap)
{
    if (dst == NULL || cap == 0) {
        return;
    }
    dst[0] = L'\0';
    if (bytes == 0) {
        (void)swprintf(dst, cap, L"%ls", i18n_text(TXT_EMPTY));
    } else if (bytes >= 1024ULL * 1024ULL * 1024ULL) {
        (void)swprintf(dst, cap, L"%.2f %ls",
                       (double)bytes / (1024.0 * 1024.0 * 1024.0),
                       i18n_text(TXT_GB));
    } else if (bytes >= 1024ULL * 1024ULL) {
        (void)swprintf(dst, cap, L"%.1f %ls",
                       (double)bytes / (1024.0 * 1024.0),
                       i18n_text(TXT_MB));
    } else if (bytes >= 1024ULL) {
        (void)swprintf(dst, cap, L"%.0f %ls",
                       (double)bytes / 1024.0, i18n_text(TXT_KB));
    } else {
        (void)swprintf(dst, cap, L"%llu %ls",
                       (unsigned long long)bytes, i18n_text(TXT_BYTES));
    }
    dst[cap - 1] = L'\0';
}

void i18n_format_mb(uint64_t bytes, wchar_t *dst, size_t cap)
{
    if (dst == NULL || cap == 0) {
        return;
    }
    (void)swprintf(dst, cap, L"%.1f %ls",
                   (double)bytes / (1024.0 * 1024.0),
                   i18n_text(TXT_MB));
    dst[cap - 1] = L'\0';
}

void i18n_format_gb(uint64_t bytes, wchar_t *dst, size_t cap)
{
    if (dst == NULL || cap == 0) {
        return;
    }
    (void)swprintf(dst, cap, L"%.1f %ls",
                   (double)bytes / (1024.0 * 1024.0 * 1024.0),
                   i18n_text(TXT_GB));
    dst[cap - 1] = L'\0';
}
