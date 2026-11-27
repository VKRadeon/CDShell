/*
 * main.c - autorun.exe entry point: settings, splash, music and the shell UI.
 *
 * The same image is also the generated uninstaller (unins000.exe) and the
 * elevated helper of a .reg payload, so two modes run before the shell window
 * is created:
 *
 *   autorun.exe --apply-reg <file> [--apply-base <dir>]
 *   autorun.exe --uninstall [--quiet] [--manifest <path>]
 */

#include "common.h"

#include "collection.h"
#include "i18n.h"
#include "installer.h"
#include "main_wnd.h"
#include "media.h"
#include "path_util.h"

#include <objbase.h>
#include <shellapi.h>

static const wchar_t *arg_value(wchar_t **args, int count, const wchar_t *name)
{
    int i;

    for (i = 0; i + 1 < count; i++) {
        if (cd_string_equal_i(args[i], name)) {
            return args[i + 1];
        }
    }
    return NULL;
}

static bool arg_flag(wchar_t **args, int count, const wchar_t *name)
{
    int i;

    for (i = 0; i < count; i++) {
        if (cd_string_equal_i(args[i], name)) {
            return true;
        }
    }
    return false;
}

/* --uninstall: optional confirmation, removal and a result dialog. */
static int run_uninstall(const wchar_t *manifest_path, bool quiet)
{
    InstManifest manifest;
    wchar_t error[CD_PATH_CHARS];
    wchar_t question[CD_PATH_CHARS + CD_NAME_CHARS];
    wchar_t title[CD_NAME_CHARS];
    size_t error_cap = sizeof error / sizeof error[0];

    /*
     * unins000.exe has no autorun.ini next to it, so until uninstall.dat is
     * read the UI follows the Windows language.
     */
    i18n_set_language(i18n_language_from_code(NULL));
    error[0] = L'\0';
    if (!inst_manifest_read(&manifest, manifest_path, error, error_cap)) {
        if (!quiet) {
            MessageBoxW(NULL,
                        error[0] != L'\0' ? error
                                          : i18n_text(TXT_UNINSTALL_FAILED),
                        i18n_text(TXT_UNINSTALL_TITLE),
                        MB_OK | MB_ICONERROR);
        }
        return 1;
    }
    /* Language= of the record ("ru"/"en"), Windows when it is absent. */
    i18n_set_language(i18n_language_from_code(manifest.language));
    /*
     * inst_manifest_read() already names a record without AppName= after its
     * folder; this covers a record whose InstallDir= points at a volume root.
     */
    if (manifest.app_name[0] == L'\0' && manifest_path != NULL &&
        manifest_path[0] != L'\0') {
        wchar_t folder[CD_PATH_CHARS];

        cd_path_dirname(manifest_path, folder, sizeof folder / sizeof folder[0]);
        cd_string_strip_trailing_slashes(folder);
        cd_path_filename(folder, manifest.app_name,
                         sizeof manifest.app_name / sizeof manifest.app_name[0]);
    }
    /* The dialog title is the application name from the record. */
    cd_string_copy(title, sizeof title / sizeof title[0],
                   manifest.app_name[0] != L'\0'
                       ? manifest.app_name
                       : i18n_text(TXT_UNINSTALL_TITLE));
    if (!quiet) {
        (void)swprintf(question, sizeof question / sizeof question[0],
                       i18n_text(TXT_UNINSTALL_CONFIRM), manifest.app_name);
        question[sizeof question / sizeof question[0] - 1] = L'\0';
        if (MessageBoxW(NULL, question, title,
                        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
            inst_manifest_free(&manifest);
            return 1;
        }
    }
    inst_manifest_free(&manifest);

    if (inst_uninstall_run(manifest_path, quiet, error, error_cap) !=
        INST_UNINSTALL_COMPLETED) {
        if (!quiet) {
            MessageBoxW(NULL,
                        error[0] != L'\0' ? error
                                          : i18n_text(TXT_UNINSTALL_FAILED),
                        title, MB_OK | MB_ICONERROR);
        }
        return 1;
    }
    if (!quiet) {
        MessageBoxW(NULL, i18n_text(TXT_UNINSTALL_DONE), title,
                    MB_OK | MB_ICONINFORMATION);
    }
    return 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command_line,
                    int show_command)
{
    ShellSettings settings;
    wchar_t exe_dir[CD_PATH_CHARS];
    wchar_t exe_name[CD_NAME_CHARS];
    HRESULT com_result;
    int result;

    (void)previous;
    (void)show_command;

    cd_path_exe_dir(exe_dir, sizeof exe_dir / sizeof exe_dir[0]);
    cd_path_exe_name(exe_name, sizeof exe_name / sizeof exe_name[0]);

    /* Helpers started by the shell itself never open the shell window. */
    {
        int argc = 0;
        wchar_t **args = CommandLineToArgvW(
            command_line != NULL ? command_line : L"", &argc);

        if (args != NULL) {
            const wchar_t *reg_path = arg_value(args, argc, L"--apply-reg");
            const wchar_t *base_dir;

            if (reg_path != NULL) {
                base_dir = arg_value(args, argc, L"--apply-base");
                result = inst_apply_reg_mode(reg_path, base_dir);
                LocalFree(args);
                return result;
            }
            if (arg_flag(args, argc, L"--uninstall")) {
                wchar_t manifest[CD_PATH_CHARS];
                const wchar_t *custom =
                    arg_value(args, argc, L"--manifest");

                if (custom != NULL) {
                    cd_string_copy(manifest,
                                   sizeof manifest / sizeof manifest[0],
                                   custom);
                } else if (!cd_path_join(manifest,
                                         sizeof manifest / sizeof manifest[0],
                                         exe_dir, INST_MANIFEST_NAME)) {
                    manifest[0] = L'\0';
                }
                result = run_uninstall(manifest,
                                       arg_flag(args, argc, L"--quiet"));
                /*
                 * The last step: a hidden cmd.exe removes this image and the
                 * emptied folders after the process (and its dialogs) are gone.
                 */
                (void)inst_uninstall_schedule_cleanup();
                LocalFree(args);
                return result;
            }
            LocalFree(args);
        }
    }

    shell_settings_defaults(&settings);
    (void)shell_settings_load(&settings, exe_dir, exe_name);

    (void)media_init(instance);
    (void)media_splash_show(instance, exe_dir, exe_name, 1500);

    com_result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED |
                                         COINIT_DISABLE_OLE1DDE);
    (void)media_music_open(exe_dir, settings.play_music);
    result = main_wnd_run(instance, &settings);
    media_shutdown();
    if (SUCCEEDED(com_result)) {
        CoUninitialize();
    }
    return result;
}

