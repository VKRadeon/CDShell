/*
 * installer_reg.c - the .reg payloads of a game and the "apply-reg" mode.
 *
 * A CD that ships <Game>.reg next to its .ini expects the shell to merge that
 * file after the files are copied; games with "[System] RunAfter=*.reg" expect
 * the same for a file inside the archive.  Both go through the C11 registry
 * engine in c_registry_module/, which is linked into autorun.exe statically.
 *
 * The two-pass shape is the one of shell_integration/si_registry.c and of the
 * Python core: the unelevated process applies everything it may write
 * (HKCU/HKCR) and, when the file also touches HKLM/HKU/HKCC, autorun.exe is
 * restarted with "runas" and "--apply-reg <file> --apply-base <folder>" to
 * finish the job.  %CD% of the file therefore resolves to the installation
 * folder - the place the user actually installed to.
 *
 * win_reg_parse.h is included on purpose: undoing a .reg file needs the
 * operation list of the parsed plan (same approach as si_registry.c).
 */

#include "installer.h"

#include "win_reg_core.h"
#include "win_reg_parse.h"

#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

/* Reads a whole file into a malloc'ed buffer; NULL on failure. */
static unsigned char *inst_read_whole_file(const wchar_t *path, size_t *size)
{
    HANDLE handle;
    LARGE_INTEGER length;
    unsigned char *buffer;
    DWORD read = 0;
    size_t total = 0;

    *size = 0;
    handle = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    if (!GetFileSizeEx(handle, &length) || length.QuadPart < 0 ||
        length.QuadPart > (LONGLONG)(64u * 1024u * 1024u)) {
        (void)CloseHandle(handle);
        return NULL;
    }
    buffer = (unsigned char *)malloc((size_t)length.QuadPart + 1);
    if (buffer == NULL) {
        (void)CloseHandle(handle);
        return NULL;
    }
    while (total < (size_t)length.QuadPart) {
        DWORD chunk = (DWORD)((size_t)length.QuadPart - total);

        if (!ReadFile(handle, buffer + total, chunk, &read, NULL)) {
            free(buffer);
            (void)CloseHandle(handle);
            return NULL;
        }
        if (read == 0) {
            break;
        }
        total += read;
    }
    (void)CloseHandle(handle);
    buffer[total] = 0;
    *size = total;
    return buffer;
}

/* Human readable diagnostic of a failed engine call. */
static void inst_reg_message(const RegResult *result, const wchar_t *path,
                             wchar_t *error, size_t cap)
{
    if (result->message[0] != L'\0') {
        if (result->line_number > 0) {
            inst_error(error, cap, L"%ls (строка %u): %ls", path,
                       result->line_number, result->message);
        } else {
            inst_error(error, cap, L"%ls: %ls", path, result->message);
        }
        return;
    }
    inst_error(error, cap, L"%ls: %ls", path, reg_status_name(result->status));
}

InstRegOutcome inst_registry_apply(const wchar_t *path,
                                   const wchar_t *base_dir, bool admin_only,
                                   wchar_t *error, size_t error_cap)
{
    unsigned char *data;
    size_t size = 0;
    RegOptions options;
    RegResult result;
    RegPlan *plan = NULL;
    RegStatus status;
    RegPart part;
    InstRegOutcome outcome = INST_REG_FAILED;

    if (error != NULL && error_cap > 0) {
        error[0] = L'\0';
    }
    if (path == NULL || path[0] == L'\0') {
        inst_error(error, error_cap, L"Реестр: не задан .reg файл.");
        return INST_REG_FAILED;
    }
    data = inst_read_whole_file(path, &size);
    if (data == NULL || size == 0) {
        free(data);
        inst_error(error, error_cap, L"Не удалось прочитать %ls.", path);
        return INST_REG_FAILED;
    }
    reg_options_init(&options);
    options.base_dir =
        (base_dir != NULL && base_dir[0] != L'\0') ? base_dir : NULL;
    options.expand_env = TRUE;
    options.lenient = TRUE;
    reg_result_init(&result);
    status = reg_plan_parse(data, size, &options, &plan, &result);
    if (status != REG_OK || plan == NULL) {
        inst_reg_message(&result, path, error, error_cap);
        reg_plan_free(plan);
        free(data);
        return INST_REG_FAILED;
    }

    /*
     * A file that mixes HKCU and HKLM is applied in the two passes of the
     * Python core: the user part here and the machine part in an elevated copy
     * (the caller reacts to INST_REG_NEEDS_ADMIN).  An already elevated process
     * writes everything in one go.
     */
    if (admin_only) {
        part = REG_PART_ADMIN;
    } else if (reg_plan_needs_admin(plan) && !reg_is_admin()) {
        part = REG_PART_USER;
    } else {
        part = REG_PART_ALL;
    }
    reg_result_init(&result);
    status = reg_plan_apply_part(plan, part, &options, &result);
    if (status == REG_OK) {
        outcome = (part == REG_PART_USER) ? INST_REG_NEEDS_ADMIN
                                          : INST_REG_APPLIED;
    } else {
        inst_reg_message(&result, path, error, error_cap);
        outcome = INST_REG_FAILED;
    }
    reg_plan_free(plan);
    free(data);
    return outcome;
}

InstRegOutcome inst_registry_apply_elevated(const wchar_t *path,
                                            const wchar_t *base_dir,
                                            wchar_t *error,
                                            size_t error_cap)
{
    wchar_t self[CD_PATH_CHARS];
    wchar_t parameters[CD_PATH_CHARS * 2 + 64];
    RegResult result;
    RegStatus status;
    DWORD exit_code = 0;

    if (error != NULL && error_cap > 0) {
        error[0] = L'\0';
    }
    if (path == NULL || path[0] == L'\0') {
        inst_error(error, error_cap, L"Реестр: не задан .reg файл.");
        return INST_REG_FAILED;
    }
    if (!inst_self_path(self, sizeof self / sizeof self[0])) {
        inst_error(error, error_cap, L"Реестр: не удалось определить программу.");
        return INST_REG_FAILED;
    }
    if (swprintf(parameters, sizeof parameters / sizeof parameters[0],
                 L"--apply-reg \"%ls\" --apply-base \"%ls\"", path,
                 (base_dir != NULL) ? base_dir : L"") < 0) {
        inst_error(error, error_cap, L"Реестр: слишком длинная команда для %ls.",
                   path);
        return INST_REG_FAILED;
    }
    reg_result_init(&result);
    status = reg_run_elevated_and_wait(self, parameters, &exit_code, &result);
    if (status != REG_OK) {
        if (result.win32_error == ERROR_CANCELLED) {
            /* The user closed the UAC prompt: only the user part is applied. */
            inst_error(error, error_cap,
                       L"Запись %ls в HKLM отменена пользователем.", path);
            return INST_REG_NEEDS_ADMIN;
        }
        if (result.message[0] != L'\0') {
            inst_error(error, error_cap, L"%ls: %ls", path, result.message);
        } else {
            inst_error(error, error_cap, L"%ls: %ls", path,
                       reg_status_name(status));
        }
        return INST_REG_FAILED;
    }
    if (exit_code != 0) {
        inst_error(error, error_cap,
                   L"Администратор не смог применить %ls (код %lu).", path,
                   (unsigned long)exit_code);
        return INST_REG_FAILED;
    }
    return INST_REG_APPLIED;
}

/* Deletes the values set by `plan` and then the keys it created. */
static void inst_reg_undo_plan(const RegPlan *plan)
{
    size_t i;

    for (i = plan->op_count; i > 0; --i) {
        const RegOperation *op = &plan->ops[i - 1];
        HKEY key = NULL;

        if (op->kind != REG_OP_SET_VALUE) {
            continue;
        }
        if (RegOpenKeyExW(wrc_root_handle(op->root), op->path, 0, KEY_SET_VALUE,
                          &key) != ERROR_SUCCESS) {
            continue;                /* the key is gone; nothing to undo */
        }
        (void)RegDeleteValueW(key, op->name);
        (void)RegCloseKey(key);
    }
    /*
     * Reverse file order puts child keys before their parents in practice; a
     * key that is still in use is simply left behind (best effort).
     */
    for (i = plan->op_count; i > 0; --i) {
        const RegOperation *op = &plan->ops[i - 1];

        if (op->kind != REG_OP_CREATE_KEY) {
            continue;
        }
        (void)RegDeleteKeyW(wrc_root_handle(op->root), op->path);
    }
}

void inst_registry_cleanup(const InstManifest *manifest)
{
    size_t i;

    if (manifest == NULL) {
        return;
    }
    for (i = manifest->reg_files.count; i > 0; --i) {
        const wchar_t *path = manifest->reg_files.items[i - 1];
        RegOptions options;
        RegResult result;
        RegPlan *plan = NULL;
        unsigned char *data;
        size_t size = 0;

        data = inst_read_whole_file(path, &size);
        if (data == NULL || size == 0) {
            free(data);
            continue;                /* payload copy is gone */
        }
        reg_options_init(&options);
        options.base_dir = (manifest->install_dir[0] != L'\0')
                               ? manifest->install_dir
                               : NULL;
        options.expand_env = TRUE;
        options.lenient = TRUE;
        reg_result_init(&result);
        if (reg_plan_parse(data, size, &options, &plan, &result) != REG_OK ||
            plan == NULL) {
            reg_plan_free(plan);
            free(data);
            continue;
        }
        inst_reg_undo_plan(plan);
        reg_plan_free(plan);
        free(data);
    }
}

int inst_apply_reg_mode(const wchar_t *reg_path, const wchar_t *base_dir)
{
    wchar_t message[CD_PATH_CHARS * 2];
    InstRegOutcome outcome;

    outcome = inst_registry_apply(reg_path, base_dir, true, message,
                                  sizeof message / sizeof message[0]);
    return (outcome == INST_REG_APPLIED) ? 0 : 1;
}

