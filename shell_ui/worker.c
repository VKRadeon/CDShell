/*
 * worker.c - one background thread that installs/lauches the checked rows.
 */

#include "worker.h"

#include "archive_engine.h"
#include "i18n.h"
#include "installer.h"
#include "path_util.h"

#define WORKER_MAX_ROOT_REG 8
/* <BaseName>.reg + RegFile + RunAfter + the .reg files of the archive root. */
#define WORKER_MAX_APPLIED_REG (WORKER_MAX_ROOT_REG + 4)

typedef struct WorkerJob {
    int row;
    CollectionItemType type;
    wchar_t title[CD_NAME_CHARS];
    wchar_t base_name[CD_NAME_CHARS];
    wchar_t file_path[CD_PATH_CHARS];
    wchar_t folder[CD_PATH_CHARS];
    wchar_t target[CD_PATH_CHARS];
    wchar_t reg_path[CD_PATH_CHARS];
    wchar_t reg_file[512];
    wchar_t args[512];
    wchar_t work_dir[512];
    wchar_t run_after[512];
    wchar_t run_after_par[512];
    wchar_t run_after_dir[512];
    bool run_after_is_reg;
    wchar_t publisher[CD_NAME_CHARS];
    uint64_t size_bytes;
    GameShortcut *shortcuts;
    size_t shortcut_count;
} WorkerJob;

typedef struct WorkerContext {
    WorkerJob *jobs;
    size_t count;
    wchar_t exe_dir[CD_PATH_CHARS];
} WorkerContext;

typedef struct WorkerEventNode {
    struct WorkerEventNode *next;
    WorkerEvent event;
} WorkerEventNode;

typedef struct WorkerState {
    HANDLE thread;
    HANDLE stop;
    HWND notify;
    bool lock_ready;
    bool active;
    CRITICAL_SECTION lock;
    WorkerEventNode *head;
    WorkerEventNode *tail;
} WorkerState;

static WorkerState g_worker;

/* ---- event queue ------------------------------------------------------ */

static void worker_lock_ready(void)
{
    if (!g_worker.lock_ready) {
        InitializeCriticalSection(&g_worker.lock);
        g_worker.lock_ready = true;
    }
}

static void worker_post(const WorkerEvent *event)
{
    WorkerEventNode *node;

    node = (WorkerEventNode *)malloc(sizeof *node);
    if (node == NULL) {
        return;
    }
    node->next = NULL;
    node->event = *event;
    EnterCriticalSection(&g_worker.lock);
    if (g_worker.tail != NULL) {
        g_worker.tail->next = node;
    } else {
        g_worker.head = node;
    }
    g_worker.tail = node;
    LeaveCriticalSection(&g_worker.lock);
    if (g_worker.notify != NULL) {
        (void)PostMessageW(g_worker.notify, WM_APP_WORKER, 0, 0);
    }
}

static void worker_post_state(int row, WorkerItemState state,
                              const wchar_t *text)
{
    WorkerEvent event;

    memset(&event, 0, sizeof event);
    event.kind = WORKER_EVENT_ITEM;
    event.row = row;
    event.state = state;
    cd_string_copy(event.text, sizeof event.text / sizeof event.text[0],
                   text != NULL ? text : L"");
    worker_post(&event);
}

static void worker_post_progress(int row, int percent)
{
    WorkerEvent event;

    memset(&event, 0, sizeof event);
    event.kind = WORKER_EVENT_PROGRESS;
    event.row = row;
    event.percent = percent;
    worker_post(&event);
}

static void worker_post_finished(bool cancelled, const wchar_t *message)
{
    WorkerEvent event;

    memset(&event, 0, sizeof event);
    event.kind = WORKER_EVENT_FINISHED;
    event.row = -1;
    event.cancelled = cancelled;
    cd_string_copy(event.text, sizeof event.text / sizeof event.text[0],
                   message != NULL ? message : L"");
    worker_post(&event);
}

static bool worker_cancelled(void)
{
    if (g_worker.stop == NULL) {
        return false;
    }
    return WaitForSingleObject(g_worker.stop, 0) == WAIT_OBJECT_0;
}

/* ---- queue snapshot --------------------------------------------------- */

/* strdup that reports a missing source as an empty string; NULL on OOM. */
static wchar_t *worker_dup(const wchar_t *text)
{
    return cd_wcsdup(text != NULL ? text : L"");
}

static void worker_job_free(WorkerJob *job)
{
    size_t i;

    if (job == NULL) {
        return;
    }
    for (i = 0; i < job->shortcut_count; i++) {
        free(job->shortcuts[i].name);
        free(job->shortcuts[i].exefile);
        free(job->shortcuts[i].icon);
        free(job->shortcuts[i].args);
        free(job->shortcuts[i].wrkdir);
    }
    free(job->shortcuts);
    job->shortcuts = NULL;
    job->shortcut_count = 0;
}

static bool worker_copy_shortcuts(WorkerJob *job, const GameItem *item)
{
    size_t i;

    if (item->shortcut_count == 0) {
        return true;
    }
    job->shortcuts = (GameShortcut *)calloc(item->shortcut_count,
                                             sizeof(GameShortcut));
    if (job->shortcuts == NULL) {
        return false;
    }
    for (i = 0; i < item->shortcut_count; i++) {
        const GameShortcut *source = &item->shortcuts[i];
        GameShortcut *copy = &job->shortcuts[i];

        job->shortcut_count = i + 1;
        copy->name = worker_dup(source->name);
        copy->exefile = worker_dup(source->exefile);
        copy->icon = worker_dup(source->icon);
        copy->args = worker_dup(source->args);
        copy->wrkdir = worker_dup(source->wrkdir);
        copy->desktop = source->desktop;
        copy->start_menu = source->start_menu;
        if (copy->name == NULL || copy->exefile == NULL ||
            copy->icon == NULL || copy->args == NULL ||
            copy->wrkdir == NULL) {
            return false;
        }
    }
    return true;
}

static bool worker_copy_job(WorkerJob *job, const GameItem *item, size_t row,
                            const wchar_t *install_dir, bool create_folders,
                            const wchar_t *publisher)
{
    memset(job, 0, sizeof *job);
    job->row = (int)row;
    job->type = item->type;
    job->size_bytes = item->size_bytes;
    job->run_after_is_reg = item->run_after_is_reg;
    /* [System] Publisher= wins; an empty value inherits [Shell] Publisher=. */
    cd_string_copy(job->publisher, CD_NAME_CHARS,
                   item->publisher[0] != L'\0'
                       ? item->publisher
                       : (publisher != NULL ? publisher : L""));
    cd_string_copy(job->title, CD_NAME_CHARS, item->title);
    cd_string_copy(job->base_name, CD_NAME_CHARS, item->base_name);
    cd_string_copy(job->file_path, CD_PATH_CHARS, item->file_path);
    cd_string_copy(job->folder, CD_PATH_CHARS, item->folder);
    cd_string_copy(job->reg_path, CD_PATH_CHARS, item->reg_path);
    cd_string_copy(job->reg_file,
                   sizeof job->reg_file / sizeof job->reg_file[0],
                   item->reg_file);
    cd_string_copy(job->args, sizeof job->args / sizeof job->args[0],
                   item->args);
    cd_string_copy(job->work_dir,
                   sizeof job->work_dir / sizeof job->work_dir[0],
                   item->work_dir);
    cd_string_copy(job->run_after,
                   sizeof job->run_after / sizeof job->run_after[0],
                   item->run_after);
    cd_string_copy(job->run_after_par,
                   sizeof job->run_after_par / sizeof job->run_after_par[0],
                   item->run_after_par);
    cd_string_copy(job->run_after_dir,
                   sizeof job->run_after_dir / sizeof job->run_after_dir[0],
                   item->run_after_dir);
    collection_item_target_dir(item, install_dir, create_folders, job->target,
                               CD_PATH_CHARS);
    if (job->target[0] == L'\0') {
        return false;
    }
    return worker_copy_shortcuts(job, item);
}

/* ---- archive extraction ---------------------------------------------- */

typedef struct WorkerCtx {
    WorkerJob *job;
    InstManifest *manifest;
    int last_percent;
    size_t reg_count;
    wchar_t regs[WORKER_MAX_ROOT_REG][CD_PATH_CHARS];
} WorkerCtx;

static bool worker_on_progress(uint64_t bytes_done, uint64_t bytes_total,
                               const wchar_t *current_rel_path,
                               void *user_data)
{
    WorkerCtx *ctx = (WorkerCtx *)user_data;
    int percent;

    (void)current_rel_path;
    if (worker_cancelled()) {
        return false;
    }
    if (bytes_total == 0) {
        return true;
    }
    percent = (int)((double)bytes_done * 90.0 / (double)bytes_total);
    if (percent < 0) {
        percent = 0;
    } else if (percent > 90) {
        percent = 90;
    }
    if (percent != ctx->last_percent) {
        ctx->last_percent = percent;
        worker_post_progress(ctx->job->row, percent);
    }
    return true;
}

/* Records every created item and remembers the .reg files at the root. */
static void worker_on_item(const wchar_t *rel_path, bool is_dir,
                           void *user_data)
{
    WorkerCtx *ctx = (WorkerCtx *)user_data;
    wchar_t full[CD_PATH_CHARS];
    const wchar_t *dot;

    if (rel_path == NULL || rel_path[0] == L'\0') {
        return;
    }
    if (!cd_path_join(full, CD_PATH_CHARS, ctx->job->target, rel_path)) {
        return;
    }
    if (is_dir) {
        (void)inst_manifest_add_dir(ctx->manifest, full);
        return;
    }
    (void)inst_manifest_add_file(ctx->manifest, full);
    dot = wcsrchr(rel_path, L'.');
    if (dot != NULL && cd_string_equal_i(dot, L".reg") &&
        wcschr(rel_path, L'\\') == NULL && ctx->reg_count < WORKER_MAX_ROOT_REG) {
        cd_string_copy(ctx->regs[ctx->reg_count], CD_PATH_CHARS, full);
        ctx->reg_count++;
    }
}

/*
 * Applies one .reg file with %CD% = the installation folder, keeps a copy
 * under <target>\.cdshell so the uninstaller can undo it and asks for
 * elevation when the file touches HKLM/HKCR.
 */
static bool worker_apply_reg(WorkerJob *job, InstManifest *manifest,
                             const wchar_t *reg_path, wchar_t *error,
                             size_t error_cap)
{
    wchar_t payload_dir[CD_PATH_CHARS];
    wchar_t payload[CD_PATH_CHARS];
    wchar_t leaf[CD_NAME_CHARS + 32];
    wchar_t file[CD_NAME_CHARS];
    InstRegOutcome outcome;

    if (reg_path == NULL || reg_path[0] == L'\0' ||
        !inst_file_exists(reg_path)) {
        return true;
    }
    if (!cd_path_join3(payload_dir, CD_PATH_CHARS, job->target, L".cdshell",
                       NULL) ||
        !inst_ensure_directory(payload_dir)) {
        inst_error(error, error_cap, L"Не удалось создать %ls.", payload_dir);
        return false;
    }
    cd_path_filename(reg_path, file, CD_NAME_CHARS);
    if (swprintf(leaf, sizeof leaf / sizeof leaf[0], L"%lu_%ls",
                 (unsigned long)manifest->reg_files.count, file) < 0) {
        inst_error(error, error_cap, L"%ls", reg_path);
        return false;
    }
    if (!cd_path_join(payload, CD_PATH_CHARS, payload_dir, leaf)) {
        return false;
    }
    (void)inst_remove_file(payload);
    if (!CopyFileW(reg_path, payload, FALSE)) {
        inst_error(error, error_cap, L"Не удалось скопировать %ls.", reg_path);
        return false;
    }
    (void)inst_manifest_add_reg_file(manifest, payload);

    outcome = inst_registry_apply(reg_path, job->target, false, error,
                                  error_cap);
    if (outcome == INST_REG_NEEDS_ADMIN) {
        manifest->needs_admin = true;
        outcome = inst_registry_apply_elevated(reg_path, job->target, error,
                                               error_cap);
        if (outcome == INST_REG_NEEDS_ADMIN) {
            outcome = INST_REG_APPLIED;      /* the UAC prompt was declined */
        }
    }
    return outcome != INST_REG_FAILED;
}

/* ---- shortcuts and [System] ------------------------------------------ */

/* Expands %CD% and makes `text` absolute against base_dir. */
static bool worker_resolve_path(const wchar_t *text, const wchar_t *base_dir,
                                wchar_t *dst, size_t cap)
{
    wchar_t expanded[CD_PATH_CHARS];

    if (text == NULL || text[0] == L'\0') {
        cd_string_copy(dst, cap, L"");
        return true;
    }
    if (!inst_expand_cd(text, base_dir, expanded, CD_PATH_CHARS)) {
        cd_string_copy(dst, cap, L"");
        return false;
    }
    if (cd_path_is_absolute(expanded)) {
        cd_string_copy(dst, cap, expanded);
        return true;
    }
    return cd_path_join(dst, cap, base_dir, expanded);
}

/*
 * Resolves a [System] register value.  %CD% (and a relative path) points at the
 * installation folder first - that is where the file unpacked from the archive
 * lives - and at the folder with the .rar second, so a .reg shipped next to the
 * game .ini keeps working as well.
 */
static bool worker_find_reg(const WorkerJob *job, const wchar_t *text,
                            wchar_t *dst, size_t cap)
{
    if (dst == NULL || cap == 0) {
        return false;
    }
    dst[0] = L'\0';
    if (text == NULL || text[0] == L'\0') {
        return false;
    }
    if (worker_resolve_path(text, job->target, dst, cap) &&
        dst[0] != L'\0' && inst_file_exists(dst)) {
        return true;
    }
    if (worker_resolve_path(text, job->folder, dst, cap) &&
        dst[0] != L'\0' && inst_file_exists(dst)) {
        return true;
    }
    dst[0] = L'\0';
    return false;
}

/*
 * Applies one .reg candidate once: <BaseName>.reg, [System] RunAfter= and
 * [System] RegFile= may name the same file, and merging it twice would keep
 * duplicate copies under <target>\.cdshell.
 */
static bool worker_apply_reg_once(WorkerJob *job, InstManifest *manifest,
                                  wchar_t (*applied)[CD_PATH_CHARS],
                                  size_t *applied_count, const wchar_t *path,
                                  wchar_t *error, size_t error_cap)
{
    size_t i;

    if (path == NULL || path[0] == L'\0') {
        return true;
    }
    for (i = 0; i < *applied_count; i++) {
        if (cd_string_equal_i(applied[i], path)) {
            return true;
        }
    }
    if (*applied_count < WORKER_MAX_APPLIED_REG) {
        cd_string_copy(applied[*applied_count], CD_PATH_CHARS, path);
        ++*applied_count;
    }
    return worker_apply_reg(job, manifest, path, error, error_cap);
}

static bool worker_create_link(const wchar_t *dir, const wchar_t *leaf,
                               const wchar_t *target, const wchar_t *params,
                               const wchar_t *icon, const wchar_t *work_dir,
                               InstManifest *manifest, wchar_t *error,
                               size_t error_cap)
{
    wchar_t link[CD_PATH_CHARS];

    if (!cd_path_join(link, CD_PATH_CHARS, dir, leaf)) {
        return true;
    }
    if (!inst_shortcut_create(link, target, params, icon, work_dir, error,
                              error_cap)) {
        return false;
    }
    (void)inst_manifest_add_shortcut(manifest, link);
    return true;
}

/* [Icons] of one game: desktop and Start Menu links, gated per icon. */
static bool worker_create_shortcuts(WorkerJob *job, InstManifest *manifest,
                                    wchar_t *error, size_t error_cap)
{
    wchar_t programs[CD_PATH_CHARS];
    wchar_t desktop[CD_PATH_CHARS];
    wchar_t app_dir[CD_PATH_CHARS];
    wchar_t app_name[CD_NAME_CHARS];
    bool want_desktop = false;
    bool want_start_menu = false;
    size_t i;

    if (job->shortcut_count == 0) {
        return true;
    }
    desktop[0] = L'\0';
    programs[0] = L'\0';
    app_dir[0] = L'\0';
    /* [System] Desktop= / StartMenu= with [Icons] DesktopN= / StartMenuN=. */
    for (i = 0; i < job->shortcut_count; i++) {
        const GameShortcut *shortcut = &job->shortcuts[i];

        if (shortcut->exefile == NULL || shortcut->exefile[0] == L'\0') {
            continue;
        }
        if (shortcut->desktop) {
            want_desktop = true;
        }
        if (shortcut->start_menu) {
            want_start_menu = true;
        }
    }
    if (!want_desktop && !want_start_menu) {
        return true;                 /* every link was switched off */
    }
    if (want_desktop && !inst_desktop_dir(desktop, CD_PATH_CHARS)) {
        inst_error(error, error_cap,
                   L"Не удалось найти папку рабочего стола.");
        return false;
    }
    if (want_start_menu) {
        if (!inst_start_menu_programs_dir(programs, CD_PATH_CHARS)) {
            inst_error(error, error_cap,
                       L"Не удалось найти папку меню «Пуск».");
            return false;
        }
        inst_sanitize_name(job->title[0] != L'\0' ? job->title
                                                  : job->base_name,
                           app_name, CD_NAME_CHARS);
        if (app_name[0] == L'\0') {
            cd_string_copy(app_name, CD_NAME_CHARS, L"CD Shell");
        }
        if (!cd_path_join(app_dir, CD_PATH_CHARS, programs, app_name)) {
            return false;
        }
        if (!inst_ensure_directory(app_dir)) {
            inst_error(error, error_cap, L"Не удалось создать %ls.", app_dir);
            return false;
        }
        cd_string_copy(manifest->start_menu_dir, CD_PATH_CHARS, app_dir);
        (void)inst_manifest_add_dir(manifest, app_dir);
    }

    for (i = 0; i < job->shortcut_count; i++) {
        const GameShortcut *shortcut = &job->shortcuts[i];
        wchar_t target[CD_PATH_CHARS];
        wchar_t params[CD_PATH_CHARS];
        wchar_t icon[CD_PATH_CHARS];
        wchar_t work_dir[CD_PATH_CHARS];
        wchar_t file_name[CD_NAME_CHARS];
        wchar_t label[CD_NAME_CHARS];
        wchar_t safe[CD_NAME_CHARS];
        wchar_t leaf[CD_NAME_CHARS + 8];

        if (shortcut->exefile == NULL || shortcut->exefile[0] == L'\0') {
            continue;
        }
        if (!worker_resolve_path(shortcut->exefile, job->target, target,
                                 CD_PATH_CHARS) ||
            target[0] == L'\0') {
            continue;
        }
        /*
         * SetArguments() takes the [Icons] ArgsN= string as it is: resolving it
         * as a path would prepend the installation folder and turn "-window"
         * into "<install_dir>\\-window".
         */
        if (!inst_expand_cd(shortcut->args, job->target, params,
                            sizeof params / sizeof params[0])) {
            params[0] = L'\0';
        }
        if (!worker_resolve_path(shortcut->icon, job->target, icon,
                                 CD_PATH_CHARS) ||
            icon[0] == L'\0') {
            cd_string_copy(icon, CD_PATH_CHARS, target);
        }
        if (!worker_resolve_path(shortcut->wrkdir, job->target, work_dir,
                                 CD_PATH_CHARS) ||
            work_dir[0] == L'\0') {
            inst_work_dir(work_dir, CD_PATH_CHARS, job->target,
                          shortcut->exefile, NULL);
        }
        cd_path_filename(target, file_name, CD_NAME_CHARS);
        cd_path_stem(file_name, label, CD_NAME_CHARS);
        if (shortcut->name != NULL && shortcut->name[0] != L'\0') {
            cd_string_copy(label, CD_NAME_CHARS, shortcut->name);
        }
        inst_sanitize_name(label, safe, CD_NAME_CHARS);
        if (safe[0] == L'\0' ||
            swprintf(leaf, sizeof leaf / sizeof leaf[0], L"%ls.lnk", safe) < 0) {
            continue;
        }
        if ((shortcut->desktop &&
             !worker_create_link(desktop, leaf, target, params, icon,
                                 work_dir, manifest, error, error_cap)) ||
            (shortcut->start_menu &&
             !worker_create_link(app_dir, leaf, target, params, icon,
                                 work_dir, manifest, error, error_cap))) {
            return false;
        }
    }

    /*
     * The Start Menu folder of the game also offers the removal of the game.
     * The link points at <install_dir>\unins000.exe, which is copied later in
     * worker_install_rar(); a link target need not exist when it is created.
     */
    if (want_start_menu && app_dir[0] != L'\0') {
        wchar_t uninstaller[CD_PATH_CHARS];
        wchar_t link[CD_PATH_CHARS];
        wchar_t note[CD_PATH_CHARS];

        note[0] = L'\0';
        if (inst_uninstaller_path(job->target, uninstaller, CD_PATH_CHARS) &&
            inst_create_uninstall_shortcut(app_dir, uninstaller,
                                           i18n_text(TXT_UNINSTALL_TITLE),
                                           link, CD_PATH_CHARS, note,
                                           sizeof note / sizeof note[0])) {
            (void)inst_manifest_add_shortcut(manifest, link);
        }
    }
    return true;
}

/* [System] RunAfter: an executable started after the extraction, if any. */
static bool worker_run_after(WorkerJob *job, wchar_t *error, size_t error_cap)
{
    wchar_t exe[CD_PATH_CHARS];
    wchar_t params[512];
    wchar_t work_dir[CD_PATH_CHARS];

    if (job->run_after[0] == L'\0' || job->run_after_is_reg) {
        return true;
    }
    if (!worker_resolve_path(job->run_after, job->target, exe, CD_PATH_CHARS) ||
        exe[0] == L'\0') {
        inst_error(error, error_cap, L"Не удалось определить %ls.",
                   job->run_after);
        return false;
    }
    if (!inst_expand_cd(job->run_after_par, job->target, params,
                        sizeof params / sizeof params[0])) {
        params[0] = L'\0';
    }
    if (!worker_resolve_path(job->run_after_dir, job->target, work_dir,
                             CD_PATH_CHARS) ||
        work_dir[0] == L'\0') {
        inst_work_dir(work_dir, CD_PATH_CHARS, job->target, job->run_after,
                      NULL);
    }
    return inst_launch_wait(exe, params, work_dir, error, error_cap);
}

/*
 * Asked by archive_engine (on this thread) for a volume that is not where the
 * previous one was.  The prompt lives on the UI thread, so the path travels
 * through WM_APP_VOLUME and this call blocks until the user answers, points the
 * engine to the file or the queue is cancelled.
 */
static bool worker_volume_required(wchar_t *path, size_t path_len,
                                   void *user_data)
{
    (void)user_data;
    if (path == NULL || path_len == 0 || g_worker.notify == NULL) {
        return false;
    }
    return SendMessageW(g_worker.notify, WM_APP_VOLUME, (WPARAM)path,
                        (LPARAM)path_len) != 0;
}

/* ---- one queue entry -------------------------------------------------- */

static bool worker_install_rar(WorkerJob *job, const wchar_t *exe_dir,
                               wchar_t *error, size_t error_cap)
{
    InstManifest manifest;
    WorkerCtx ctx;
    ArchiveResult result;
    wchar_t external[CD_PATH_CHARS];
    wchar_t resolved[CD_PATH_CHARS];
    wchar_t applied[WORKER_MAX_APPLIED_REG][CD_PATH_CHARS];
    wchar_t leaf[CD_NAME_CHARS + 8];
    wchar_t uninstaller[CD_PATH_CHARS];
    wchar_t manifest_path[CD_PATH_CHARS];
    size_t applied_count = 0;
    bool ok;
    size_t i;

    inst_manifest_init(&manifest);
    cd_string_copy(manifest.app_name, CD_NAME_CHARS, job->title);
    /* The ARP subkey is fixed here: the uninstaller deletes exactly this one. */
    inst_arp_key_name(manifest.app_name, manifest.arp_key, CD_NAME_CHARS);
    cd_string_copy(manifest.install_dir, CD_PATH_CHARS, job->target);
    cd_string_copy(manifest.language,
                   sizeof manifest.language / sizeof manifest.language[0],
                   i18n_language() == UI_LANG_EN ? L"en" : L"ru");
    cd_string_copy(manifest.publisher,
                   sizeof manifest.publisher / sizeof manifest.publisher[0],
                   job->publisher);

    if (!inst_ensure_directory(job->target)) {
        inst_error(error, error_cap, L"Не удалось создать %ls.", job->target);
        inst_manifest_free(&manifest);
        return false;
    }
    (void)inst_manifest_add_dir(&manifest, job->target);

    memset(&ctx, 0, sizeof ctx);
    ctx.job = job;
    ctx.manifest = &manifest;
    ctx.last_percent = -1;
    result = archive_extract_all(job->file_path, exe_dir, job->target, 0,
                                 worker_on_progress, worker_on_item, &ctx,
                                 worker_volume_required, NULL, error,
                                 error_cap);
    if (result != ARCHIVE_OK) {
        if (error != NULL && error_cap > 0 && error[0] == L'\0') {
            inst_error(error, error_cap, L"Не удалось распаковать %ls.",
                       job->file_path);
        }
        inst_manifest_free(&manifest);
        return false;
    }
    worker_post_progress(job->row, 90);

    /*
     * Registry payloads, every file applied once:
     *   - <BaseName>.reg next to the game .ini;
     *   - [System] RegFile=<file> (usually a %CD% path of the unpacked game);
     *   - [System] RunAfter=<file>.reg, next to the .ini or in the game folder;
     *   - every .reg at the root of the archive.
     */
    ok = true;
    if (swprintf(leaf, sizeof leaf / sizeof leaf[0], L"%ls.reg",
                 job->base_name) > 0 &&
        cd_path_join(external, CD_PATH_CHARS, job->folder, leaf)) {
        ok = worker_apply_reg_once(job, &manifest, applied, &applied_count,
                                   external, error, error_cap);
    }
    if (ok && worker_find_reg(job, job->reg_file, resolved, CD_PATH_CHARS)) {
        ok = worker_apply_reg_once(job, &manifest, applied, &applied_count,
                                   resolved, error, error_cap);
    }
    if (ok && job->run_after_is_reg) {
        if (!worker_find_reg(job, job->run_after, resolved, CD_PATH_CHARS)) {
            cd_string_copy(resolved, CD_PATH_CHARS, job->reg_path);
        }
        ok = worker_apply_reg_once(job, &manifest, applied, &applied_count,
                                   resolved, error, error_cap);
    }
    for (i = 0; ok && i < ctx.reg_count; i++) {
        ok = worker_apply_reg_once(job, &manifest, applied, &applied_count,
                                   ctx.regs[i], error, error_cap);
    }
    if (!ok) {
        inst_manifest_free(&manifest);
        return false;
    }
    worker_post_progress(job->row, 94);

    if (!worker_run_after(job, error, error_cap)) {
        inst_manifest_free(&manifest);
        return false;
    }
    worker_post_progress(job->row, 97);
    if (!worker_create_shortcuts(job, &manifest, error, error_cap)) {
        inst_manifest_free(&manifest);
        return false;
    }

    ok = inst_uninstaller_path(job->target, uninstaller, CD_PATH_CHARS) &&
         cd_path_join(manifest_path, CD_PATH_CHARS, job->target,
                      INST_MANIFEST_NAME) &&
         inst_copy_self(uninstaller, error, error_cap) &&
         inst_manifest_write(&manifest, manifest_path, error, error_cap) &&
         inst_write_uninstall_entry(&manifest, uninstaller, uninstaller,
                                    job->size_bytes, error, error_cap);
    inst_manifest_free(&manifest);
    if (!ok) {
        return false;
    }
    worker_post_progress(job->row, 100);
    return true;
}

/* A plain .exe row: the program starts straight from the CD. */
static bool worker_run_exe(WorkerJob *job, wchar_t *error, size_t error_cap)
{
    wchar_t params[512];
    wchar_t work_dir[CD_PATH_CHARS];

    if (!inst_expand_cd(job->args, job->folder, params,
                        sizeof params / sizeof params[0])) {
        params[0] = L'\0';
    }
    if (!worker_resolve_path(job->work_dir, job->folder, work_dir,
                             CD_PATH_CHARS) ||
        work_dir[0] == L'\0') {
        cd_string_copy(work_dir, CD_PATH_CHARS, job->folder);
    }
    return inst_launch_wait(job->file_path, params, work_dir, error,
                            error_cap);
}

/* ---- worker thread ---------------------------------------------------- */

static DWORD WINAPI worker_thread_proc(LPVOID param)
{
    WorkerContext *ctx = (WorkerContext *)param;
    wchar_t error[CD_PATH_CHARS];
    wchar_t line[CD_PATH_CHARS + CD_NAME_CHARS];
    wchar_t failure[CD_PATH_CHARS + CD_NAME_CHARS];
    bool cancelled = false;
    size_t i;

    failure[0] = L'\0';
    for (i = 0; i < ctx->count; i++) {
        WorkerJob *job = &ctx->jobs[i];
        bool is_rar = job->type == ITEM_TYPE_RAR;
        bool ok;

        if (worker_cancelled()) {
            cancelled = true;
            break;
        }
        worker_post_state(job->row, WORKER_ITEM_RUNNING,
                          i18n_text(is_rar ? TXT_WORK_INSTALL : TXT_WORK_RUN));
        worker_post_progress(job->row, 0);
        error[0] = L'\0';
        ok = is_rar ? worker_install_rar(job, ctx->exe_dir, error,
                                         sizeof error / sizeof error[0])
                    : worker_run_exe(job, error,
                                     sizeof error / sizeof error[0]);
        if (ok) {
            worker_post_state(job->row, WORKER_ITEM_DONE,
                              i18n_text(is_rar ? TXT_INSTALLED
                                               : TXT_WORK_STARTED));
            continue;
        }
        if (worker_cancelled()) {
            cancelled = true;
            worker_post_state(job->row, WORKER_ITEM_SKIPPED,
                              i18n_text(TXT_WORK_SKIPPED));
            break;
        }
        worker_post_state(job->row, WORKER_ITEM_FAILED,
                          i18n_text(TXT_WORK_FAILED));
        if (failure[0] == L'\0' &&
            swprintf(line, sizeof line / sizeof line[0], L"%ls: %ls",
                     job->title, error[0] != L'\0'
                                     ? error
                                     : i18n_text(TXT_WORK_FAILED)) > 0) {
            cd_string_copy(failure, sizeof failure / sizeof failure[0], line);
        }
    }
    archive_release_embedded_dlls();
    worker_post_finished(cancelled, failure);
    for (i = 0; i < ctx->count; i++) {
        worker_job_free(&ctx->jobs[i]);
    }
    free(ctx->jobs);
    free(ctx);
    return 0;
}

/* ---- public API ------------------------------------------------------- */

bool worker_start(HWND notify, const GameItem *items, size_t items_count,
                  const size_t *queue, size_t queue_count,
                  const wchar_t *install_dir, bool create_folders,
                  const wchar_t *publisher)
{
    WorkerContext *ctx;
    size_t i;
    size_t copied = 0;

    if (g_worker.active || g_worker.thread != NULL || items == NULL ||
        queue == NULL || queue_count == 0) {
        return false;
    }
    worker_lock_ready();
    ctx = (WorkerContext *)calloc(1, sizeof *ctx);
    if (ctx == NULL) {
        return false;
    }
    ctx->jobs = (WorkerJob *)calloc(queue_count, sizeof(WorkerJob));
    if (ctx->jobs == NULL) {
        free(ctx);
        return false;
    }
    for (i = 0; i < queue_count; i++) {
        if (queue[i] >= items_count ||
            !worker_copy_job(&ctx->jobs[i], &items[queue[i]], queue[i],
                             install_dir, create_folders, publisher)) {
            break;
        }
        copied++;
    }
    if (copied != queue_count) {
        for (i = 0; i < copied; i++) {
            worker_job_free(&ctx->jobs[i]);
        }
        free(ctx->jobs);
        free(ctx);
        return false;
    }
    ctx->count = queue_count;
    cd_path_exe_dir(ctx->exe_dir, CD_PATH_CHARS);
    g_worker.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (g_worker.stop == NULL) {
        for (i = 0; i < ctx->count; i++) {
            worker_job_free(&ctx->jobs[i]);
        }
        free(ctx->jobs);
        free(ctx);
        return false;
    }
    g_worker.notify = notify;
    g_worker.active = true;
    g_worker.thread = CreateThread(NULL, 0, worker_thread_proc, ctx, 0, NULL);
    if (g_worker.thread == NULL) {
        (void)CloseHandle(g_worker.stop);
        g_worker.stop = NULL;
        g_worker.notify = NULL;
        g_worker.active = false;
        for (i = 0; i < ctx->count; i++) {
            worker_job_free(&ctx->jobs[i]);
        }
        free(ctx->jobs);
        free(ctx);
        return false;
    }
    return true;
}

bool worker_active(void)
{
    return g_worker.active;
}

void worker_cancel(void)
{
    if (g_worker.stop != NULL) {
        (void)SetEvent(g_worker.stop);
    }
}

bool worker_next_event(WorkerEvent *event)
{
    WorkerEventNode *node;

    if (event == NULL || !g_worker.lock_ready) {
        return false;
    }
    node = NULL;
    EnterCriticalSection(&g_worker.lock);
    if (g_worker.head != NULL) {
        node = g_worker.head;
        g_worker.head = node->next;
        if (g_worker.head == NULL) {
            g_worker.tail = NULL;
        }
    }
    LeaveCriticalSection(&g_worker.lock);
    if (node == NULL) {
        return false;
    }
    *event = node->event;
    free(node);
    return true;
}

void worker_shutdown(void)
{
    WorkerEventNode *node;
    bool exited = true;

    if (g_worker.thread != NULL) {
        (void)SetEvent(g_worker.stop);
        g_worker.notify = NULL;
        /*
         * A volume prompt keeps the worker inside SendMessageW until the UI
         * thread answers it; the bounded wait makes closing the window while
         * the prompt is up safe (the process exits right after WM_DESTROY).
         * A thread that is still running keeps its handles: closing them under
         * it would make worker_cancelled() wait on a dead handle.
         */
        exited = WaitForSingleObject(g_worker.thread, 15000) == WAIT_OBJECT_0;
        if (exited) {
            (void)CloseHandle(g_worker.thread);
            g_worker.thread = NULL;
        }
    }
    if (g_worker.stop != NULL && exited) {
        (void)CloseHandle(g_worker.stop);
        g_worker.stop = NULL;
    }
    g_worker.notify = NULL;
    g_worker.active = false;
    if (!g_worker.lock_ready) {
        return;
    }
    EnterCriticalSection(&g_worker.lock);
    while (g_worker.head != NULL) {
        node = g_worker.head;
        g_worker.head = node->next;
        free(node);
    }
    g_worker.tail = NULL;
    LeaveCriticalSection(&g_worker.lock);
}
