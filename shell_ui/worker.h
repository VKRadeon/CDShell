/*
 * worker.h - the install/launch queue of the shell.
 *
 * One worker thread walks the rows the user checked (or the single selected
 * row) in list order.  Archives are unpacked with archive_engine, the
 * [System]/[Icons] keys become registry values, shortcuts, an uninstall
 * record and a "Programs and Features" entry (installer.h); plain .exe rows
 * are started through ShellExecuteExW.  The thread never touches a window: it
 * appends WorkerEvent records and posts WM_APP_WORKER so the UI thread can
 * drain them with worker_next_event().
 */

#ifndef CD_WORKER_H
#define CD_WORKER_H

#include "common.h"

#include "collection.h"

/* Posted to the notification window after every queued event. */
#define WM_APP_WORKER (WM_APP + 2)

/*
 * Sent with SendMessageW to the notification window when a multi-volume archive
 * needs the disk with the next volume.  wParam is a writable wchar_t buffer
 * holding the path the engine is looking for, lParam is its capacity in
 * characters (including the terminator).  The window overwrites the path with
 * the volume the user inserted and returns non-zero when the file is readable
 * again; zero aborts the extraction with ARCHIVE_ERR_MISSING_VOLUME.
 */
#define WM_APP_VOLUME (WM_APP + 3)

typedef enum WorkerItemState {
    WORKER_ITEM_WAITING = 0,        /* not started yet                  */
    WORKER_ITEM_RUNNING = 1,        /* installing / launching            */
    WORKER_ITEM_DONE = 2,           /* installed / started               */
    WORKER_ITEM_FAILED = 3,         /* the step reported an error        */
    WORKER_ITEM_SKIPPED = 4         /* cancelled before it finished      */
} WorkerItemState;

typedef enum WorkerEventKind {
    WORKER_EVENT_ITEM = 0,          /* status column of one row          */
    WORKER_EVENT_PROGRESS = 1,      /* percent of the active row         */
    WORKER_EVENT_FINISHED = 2       /* the queue is over                 */
} WorkerEventKind;

typedef struct WorkerEvent {
    WorkerEventKind kind;
    int row;                        /* index in the GameList / list view  */
    int percent;                    /* 0..100 for WORKER_EVENT_PROGRESS   */
    WorkerItemState state;          /* for WORKER_EVENT_ITEM               */
    bool cancelled;                 /* for WORKER_EVENT_FINISHED           */
    wchar_t text[CD_NAME_CHARS * 2];/* caption or error message            */
} WorkerEvent;

/*
 * Starts the queue.  `items` is the current GameList (the jobs are copied, so
 * the caller may refresh the list afterwards), `queue` holds the row indices
 * to process.  `publisher` is the [Shell] Publisher= of autorun.ini; a game
 * .ini may override it with [System] Publisher=.  Returns false when a thread
 * is already running or the jobs cannot be allocated.
 */
bool worker_start(HWND notify, const GameItem *items, size_t items_count,
                  const size_t *queue, size_t queue_count,
                  const wchar_t *install_dir, bool create_folders,
                  const wchar_t *publisher);

bool worker_active(void);
void worker_cancel(void);

/* Pops one queued event; false when the queue of events is empty. */
bool worker_next_event(WorkerEvent *event);

/*
 * Cancels the queue, waits for the thread and frees its state.  Safe to call
 * when no queue is running; the window must call it before it frees the
 * GameList it started the worker with.
 */
void worker_shutdown(void);

#endif /* CD_WORKER_H */
