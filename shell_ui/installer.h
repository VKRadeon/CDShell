/*
 * installer.h - OS integration of an installation started by the CD Shell.
 *
 * The wizard modules in shell_integration/ install one package described by a
 * manifest; the shell installs the games of a CD and needs the same footprint,
 * derived from the [System]/[Icons] keys of the game .ini:
 *
 *   uninstall.dat   the list of files, folders, shortcuts and .reg files,
 *                   written into the installation folder and read back by the
 *                   generated uninstaller;
 *   unins000.exe    a copy of autorun.exe, so "autorun.exe --uninstall" and
 *                   the generated image run the same code;
 *   ARP entry       HKCU\...\Uninstall\<AppName> for "Programs and Features";
 *   shortcuts       <Desktop>\<Name>.lnk and
 *                   <Start Menu>\Programs\<Title|BaseName>\<Name>.lnk;
 *   .reg payloads   applied through c_registry_module with %CD% pointing at the
 *                   installation folder, undone by the uninstaller.
 *
 * Every function reports failures through `error` (a buffer owned by the
 * caller) and never shows UI: the worker thread decides what is fatal.
 */

#ifndef CD_INSTALLER_H
#define CD_INSTALLER_H

#include "common.h"

#include "collection.h"

#define INST_UNINSTALLER_NAME L"unins000.exe"
#define INST_MANIFEST_NAME L"uninstall.dat"
#define INST_UNINSTALL_KEY \
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
#define INST_VERSION L"1.0"

/* Growable list of absolute paths stored in uninstall.dat. */
typedef struct InstPathList {
    wchar_t **items;
    size_t count;
    size_t capacity;
} InstPathList;

/* Contents of <install_dir>\uninstall.dat. */
typedef struct InstManifest {
    wchar_t app_name[CD_NAME_CHARS];
    wchar_t install_dir[CD_PATH_CHARS];
    wchar_t start_menu_dir[CD_PATH_CHARS];
    wchar_t arp_key[CD_NAME_CHARS];   /* "Programs and Features" subkey name */
    wchar_t language[16];          /* "ru" or "en", empty when unknown */
    wchar_t publisher[CD_NAME_CHARS]; /* "Publisher" of the ARP entry */
    bool needs_admin;
    InstPathList files;
    InstPathList dirs;
    InstPathList shortcuts;
    InstPathList reg_files;
} InstManifest;

/* ---- records ---------------------------------------------------------- */

void inst_manifest_init(InstManifest *manifest);
void inst_manifest_free(InstManifest *manifest);
bool inst_manifest_add_file(InstManifest *manifest, const wchar_t *path);
bool inst_manifest_add_dir(InstManifest *manifest, const wchar_t *path);
bool inst_manifest_add_shortcut(InstManifest *manifest, const wchar_t *path);
bool inst_manifest_add_reg_file(InstManifest *manifest, const wchar_t *path);
bool inst_manifest_write(const InstManifest *manifest, const wchar_t *path,
                         wchar_t *error, size_t error_cap);
bool inst_manifest_read(InstManifest *manifest, const wchar_t *path,
                        wchar_t *error, size_t error_cap);
bool inst_manifest_remove(const wchar_t *path);

/* ---- paths and files -------------------------------------------------- */

void inst_error(wchar_t *error, size_t error_cap, const wchar_t *format, ...);
bool inst_ensure_directory(const wchar_t *path);
bool inst_file_exists(const wchar_t *path);
bool inst_remove_file(const wchar_t *path);
void inst_sanitize_name(const wchar_t *name, wchar_t *dst, size_t cap);
bool inst_expand_cd(const wchar_t *text, const wchar_t *base_dir,
                    wchar_t *dst, size_t cap);
void inst_work_dir(wchar_t *dst, size_t cap, const wchar_t *install_dir,
                   const wchar_t *relative_exe, const wchar_t *relative_dir);
bool inst_self_path(wchar_t *dst, size_t cap);

/* ---- shortcuts -------------------------------------------------------- */

bool inst_desktop_dir(wchar_t *dst, size_t cap);
bool inst_start_menu_programs_dir(wchar_t *dst, size_t cap);
bool inst_shortcut_create(const wchar_t *link_path, const wchar_t *target,
                          const wchar_t *arguments, const wchar_t *icon,
                          const wchar_t *work_dir, wchar_t *error,
                          size_t error_cap);
bool inst_shortcut_delete(const wchar_t *path);
/* <folder>\<label>.lnk -> <uninstaller> with the "--uninstall" argument. */
bool inst_create_uninstall_shortcut(const wchar_t *folder,
                                    const wchar_t *uninstaller,
                                    const wchar_t *label,
                                    wchar_t *link_path, size_t link_cap,
                                    wchar_t *error, size_t error_cap);

/* ---- processes -------------------------------------------------------- */

bool inst_launch_wait(const wchar_t *exe, const wchar_t *arguments,
                      const wchar_t *work_dir, wchar_t *error,
                      size_t error_cap);

/* ---- .reg payloads ---------------------------------------------------- */

typedef enum InstRegOutcome {
    INST_REG_APPLIED = 0,        /* values written by this process        */
    INST_REG_NEEDS_ADMIN = 1,    /* machine-wide values still pending     */
    INST_REG_FAILED = 2
} InstRegOutcome;

InstRegOutcome inst_registry_apply(const wchar_t *path,
                                   const wchar_t *base_dir, bool admin_only,
                                   wchar_t *error, size_t error_cap);
InstRegOutcome inst_registry_apply_elevated(const wchar_t *path,
                                            const wchar_t *base_dir,
                                            wchar_t *error,
                                            size_t error_cap);
void inst_registry_cleanup(const InstManifest *manifest);
int inst_apply_reg_mode(const wchar_t *reg_path, const wchar_t *base_dir);

/* ---- uninstaller ------------------------------------------------------ */

bool inst_copy_self(const wchar_t *destination, wchar_t *error,
                    size_t error_cap);
bool inst_uninstaller_path(const wchar_t *install_dir, wchar_t *dst,
                           size_t cap);
bool inst_write_uninstall_entry(const InstManifest *manifest,
                                const wchar_t *uninstaller,
                                const wchar_t *display_icon,
                                unsigned long long estimated_bytes,
                                wchar_t *error, size_t error_cap);
bool inst_remove_uninstall_entry(const wchar_t *app_name, wchar_t *error,
                                 size_t error_cap);
/* File-system safe ARP subkey name of `app_name` (never empty). */
void inst_arp_key_name(const wchar_t *app_name, wchar_t *dst, size_t cap);

typedef enum InstUninstallResult {
    INST_UNINSTALL_COMPLETED = 0,
    INST_UNINSTALL_CANCELLED = 1,
    INST_UNINSTALL_FAILED = 2
} InstUninstallResult;

InstUninstallResult inst_uninstall_run(const wchar_t *manifest_path,
                                       bool quiet, wchar_t *error,
                                       size_t error_cap);
/* Remembers what the helper of inst_uninstall_schedule_cleanup() must delete. */
void inst_uninstall_pending(const wchar_t *install_dir);
/* Starts the hidden, delayed helper that removes unins000.exe and the emptied
 * folders after this process has exited; call it as the very last step. */
bool inst_uninstall_schedule_cleanup(void);

#endif /* CD_INSTALLER_H */
