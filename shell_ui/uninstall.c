/*
 * uninstall.c - removal of an installation started by the CD Shell.
 *
 * The steps follow the record written at install time (uninstall.dat):
 * registry payloads first, then the shortcuts, the files, the folders, the
 * "Programs and Features" entry and finally the record itself.  The running
 * unins000.exe and the emptied folders cannot be removed by their own process,
 * so inst_uninstall_schedule_cleanup(), called by main.c after the last dialog,
 * starts a hidden cmd.exe that deletes them once this process has exited.
 *
 * Nothing here shows UI: main.c asks for the confirmation and reports the
 * result, this module only works with the file system and the registry.
 */

#include "installer.h"

#include <stdio.h>

/* Deletes every file of `dir` (recursively) and then the folder itself. */
static bool inst_remove_folder(const wchar_t *dir)
{
    wchar_t pattern[CD_PATH_CHARS];
    WIN32_FIND_DATAW data;
    HANDLE find;
    bool ok = true;

    if (dir == NULL || dir[0] == L'\0' ||
        !cd_path_join(pattern, sizeof pattern / sizeof pattern[0], dir, L"*")) {
        return false;
    }
    find = FindFirstFileW(pattern, &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            wchar_t child[CD_PATH_CHARS];

            if (wcscmp(data.cFileName, L".") == 0 ||
                wcscmp(data.cFileName, L"..") == 0) {
                continue;
            }
            if (!cd_path_join(child, sizeof child / sizeof child[0], dir,
                              data.cFileName)) {
                continue;
            }
            if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                (void)inst_remove_folder(child);
            } else {
                ok = inst_remove_file(child) && ok;
            }
        } while (FindNextFileW(find, &data) != 0);
        (void)FindClose(find);
    }
    if (!RemoveDirectoryW(dir)) {
        ok = false;
    }
    return ok;
}

InstUninstallResult inst_uninstall_run(const wchar_t *manifest_path,
                                       bool quiet, wchar_t *error,
                                       size_t error_cap)
{
    InstManifest manifest;
    wchar_t payload_dir[CD_PATH_CHARS];
    wchar_t first_failure[CD_PATH_CHARS];
    bool complete = true;
    size_t i;

    (void)quiet;                     /* the caller owns the dialogs */
    if (error != NULL && error_cap > 0) {
        error[0] = L'\0';
    }
    first_failure[0] = L'\0';
    if (!inst_manifest_read(&manifest, manifest_path, error, error_cap)) {
        return INST_UNINSTALL_FAILED;
    }

    /* 1. The registry values of the .reg payloads. */
    inst_registry_cleanup(&manifest);

    /* 2. Shortcuts (they live outside the installation folder). */
    for (i = 0; i < manifest.shortcuts.count; i++) {
        if (!inst_shortcut_delete(manifest.shortcuts.items[i]) &&
            first_failure[0] == L'\0') {
            cd_string_copy(first_failure, CD_PATH_CHARS,
                           manifest.shortcuts.items[i]);
            complete = false;
        }
    }

    /* 3. The files themselves. */
    for (i = 0; i < manifest.files.count; i++) {
        if (!inst_remove_file(manifest.files.items[i]) &&
            first_failure[0] == L'\0') {
            cd_string_copy(first_failure, CD_PATH_CHARS,
                           manifest.files.items[i]);
            complete = false;
        }
    }

    /* 4. The folders, recorded parent first, so walk the list backwards. */
    for (i = manifest.dirs.count; i > 0; --i) {
        (void)RemoveDirectoryW(manifest.dirs.items[i - 1]);
    }

    /* 5. The payload copies of the .reg files. */
    if (cd_path_join3(payload_dir, sizeof payload_dir / sizeof payload_dir[0],
                      manifest.install_dir, L".cdshell", NULL)) {
        (void)inst_remove_folder(payload_dir);
    }

    /* 6. The entry of "Programs and Features", in HKCU and HKLM alike. */
    (void)inst_remove_uninstall_entry(
        (manifest.arp_key[0] != L'\0') ? manifest.arp_key : manifest.app_name,
        NULL, 0);
    if (manifest.arp_key[0] != L'\0' &&
        wcscmp(manifest.arp_key, manifest.app_name) != 0) {
        /* An older record may have used the display name as the subkey. */
        (void)inst_remove_uninstall_entry(manifest.app_name, NULL, 0);
    }

    /*
     * 7. The record and the folder if it is empty now; the helper of
     *    inst_uninstall_schedule_cleanup() removes the running image and the
     *    remaining empty folders once this process is gone.
     */
    (void)inst_manifest_remove(manifest_path);
    (void)RemoveDirectoryW(manifest.install_dir);
    inst_uninstall_pending(manifest.install_dir);

    if (!complete) {
        inst_error(error, error_cap, L"Не удалось удалить %ls.", first_failure);
    }
    inst_manifest_free(&manifest);
    return INST_UNINSTALL_COMPLETED;
}

/*
 * The running unins000.exe cannot delete itself, and a process that keeps its
 * working directory inside the installation folder keeps that folder busy, so
 * the last step runs in a detached, windowless cmd.exe whose working directory
 * is %TEMP%.  After a two second pause (ping, the only sleep cmd.exe offers) it
 * runs:
 *
 *   del /f /q "<install_dir>\unins000.exe"
 *   for /f "delims=" %d in ('dir /ad /b /s "<install_dir>" 2^>nul ^| sort /r')
 *       do rd "%d" 2>nul
 *   rd "<install_dir>" 2>nul
 *
 * `sort /r` visits the deepest folder first and rd without /s only removes an
 * empty folder, so data the user added is kept.  CREATE_NO_WINDOW keeps the
 * console from flashing and SW_HIDE hides the window of the child.
 */

/* What inst_uninstall_pending() hands over to the helper. */
static wchar_t g_cleanup_exe[CD_PATH_CHARS];
static wchar_t g_cleanup_dir[CD_PATH_CHARS];

void inst_uninstall_pending(const wchar_t *install_dir)
{
    g_cleanup_exe[0] = L'\0';
    g_cleanup_dir[0] = L'\0';
    if (install_dir == NULL || install_dir[0] == L'\0') {
        return;
    }
    cd_string_copy(g_cleanup_dir, CD_PATH_CHARS, install_dir);
    cd_string_strip_trailing_slashes(g_cleanup_dir);
    if (!inst_uninstaller_path(g_cleanup_dir, g_cleanup_exe,
                               sizeof g_cleanup_exe /
                                   sizeof g_cleanup_exe[0])) {
        g_cleanup_exe[0] = L'\0';
    }
}

bool inst_uninstall_schedule_cleanup(void)
{
    wchar_t comspec[CD_PATH_CHARS];
    wchar_t temp_dir[CD_PATH_CHARS];
    wchar_t command[CD_PATH_CHARS * 3];
    STARTUPINFOW startup;
    PROCESS_INFORMATION process;
    DWORD temp_length;
    int used;

    if (g_cleanup_exe[0] == L'\0' && g_cleanup_dir[0] == L'\0') {
        return true;                 /* nothing was left behind */
    }
    if (GetEnvironmentVariableW(L"COMSPEC", comspec,
                                (DWORD)(sizeof comspec /
                                        sizeof comspec[0])) == 0) {
        cd_string_copy(comspec, sizeof comspec / sizeof comspec[0],
                       L"cmd.exe");
    }
    temp_length = GetTempPathW((DWORD)(sizeof temp_dir / sizeof temp_dir[0]),
                               temp_dir);
    if (temp_length == 0 ||
        temp_length >= (DWORD)(sizeof temp_dir / sizeof temp_dir[0])) {
        temp_dir[0] = L'\0';
    }
    if (g_cleanup_exe[0] != L'\0' && g_cleanup_dir[0] != L'\0') {
        used = swprintf(command, sizeof command / sizeof command[0],
                        L"/d /c ping 127.0.0.1 -n 3 >nul & del /f /q \"%ls\" & "
                        L"(for /f \"delims=\" %%d in ('dir /ad /b /s \"%ls\" "
                        L"2^>nul ^| sort /r') do rd \"%%d\" 2>nul) & "
                        L"rd \"%ls\" 2>nul",
                        g_cleanup_exe, g_cleanup_dir, g_cleanup_dir);
    } else if (g_cleanup_exe[0] != L'\0') {
        used = swprintf(command, sizeof command / sizeof command[0],
                        L"/d /c ping 127.0.0.1 -n 3 >nul & del /f /q \"%ls\"",
                        g_cleanup_exe);
    } else {
        used = swprintf(command, sizeof command / sizeof command[0],
                        L"/d /c ping 127.0.0.1 -n 3 >nul & "
                        L"(for /f \"delims=\" %%d in ('dir /ad /b /s \"%ls\" "
                        L"2^>nul ^| sort /r') do rd \"%%d\" 2>nul) & "
                        L"rd \"%ls\" 2>nul",
                        g_cleanup_dir, g_cleanup_dir);
    }
    if (used < 0) {
        g_cleanup_exe[0] = L'\0';
        g_cleanup_dir[0] = L'\0';
        return false;
    }
    ZeroMemory(&startup, sizeof startup);
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    ZeroMemory(&process, sizeof process);
    if (!CreateProcessW(comspec, command, NULL, NULL, FALSE, CREATE_NO_WINDOW,
                        NULL, (temp_dir[0] != L'\0') ? temp_dir : NULL,
                        &startup, &process)) {
        g_cleanup_exe[0] = L'\0';
        g_cleanup_dir[0] = L'\0';
        return false;
    }
    (void)CloseHandle(process.hThread);
    (void)CloseHandle(process.hProcess);
    /* A second call must not start a second helper. */
    g_cleanup_exe[0] = L'\0';
    g_cleanup_dir[0] = L'\0';
    return true;
}

