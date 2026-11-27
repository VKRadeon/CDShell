/*
 * main_wnd.c - three pane CD Shell window with the install/launch queue.
 */

#include "main_wnd.h"

#include "i18n.h"
#include "media.h"
#include "path_util.h"
#include "resource.h"
#include "ui_image.h"
#include "worker.h"

#include <dwmapi.h>
#include <uxtheme.h>

#define IDC_PATH_LABEL 1001
#define IDC_PATH_EDIT 1002
#define IDC_BROWSE 1003
#define IDC_CREATE 1004
#define IDC_ACTION 1005
#define IDC_MUSIC 1006
#define IDC_TREE 1010
#define IDC_LIST 1011
#define IDC_PROGRESS 1020
#define IDC_ACTION_LABEL 1021
#define IDC_STATUS 1022

#define IDT_MUSIC 2
#define WM_APP_SCAN (WM_APP + 1)

#define SHELL_CLASS L"CDShellMainWnd"
#define TREE_ROOT_TEXT L"Content"

/* Dark theme palette (light theme uses the system colours). */
#define UI_DARK_BG RGB(30, 30, 30)
#define UI_DARK_FIELD RGB(37, 37, 38)
#define UI_DARK_TEXT RGB(230, 230, 230)
#define UI_DARK_COVER RGB(25, 25, 25)
#define UI_LIGHT_COVER RGB(247, 248, 250)
#define UI_DARK_ROW_EVEN RGB(37, 37, 38)
#define UI_DARK_ROW_ODD RGB(42, 42, 45)
#define UI_DARK_ROW_SELECTED RGB(62, 68, 78)
#define UI_DARK_ROW_SELECTED_TEXT RGB(255, 255, 255)
#define UI_DARK_BORDER RGB(60, 60, 62)

/* Layout geometry shared by the layout code and the splitter dragging. */
#define UI_MARGIN 12
#define UI_SPLIT_W 6
#define UI_TREE_MIN 120
#define UI_TREE_MAX_PERCENT 45

typedef struct ShellUi {
    HINSTANCE instance;
    HWND hwnd;
    HWND path_edit;
    HWND browse;
    HWND create_check;
    HWND action;
    HWND music;
    HWND tree;
    HWND list;
    HWND progress;
    HWND action_label;
    HWND status;

    HFONT font_ui;
    HFONT font_bold;

    HBRUSH brush_window;
    HBRUSH brush_panel;
    HBRUSH brush_edit;
    bool dark;

    ShellSettings settings;
    Collection collection;
    GameList games;
    wchar_t folder[CD_PATH_CHARS];

    HTREEITEM root_item;
    UiImage cover;
    bool cover_loaded;
    int selected;
    bool updating_list;
    bool ignore_tree_change;

    size_t *queue;
    size_t queue_count;
    size_t queue_pos;
    int active_row;
    int progress_value;
    bool simulating;

    RECT right_rect;
    RECT split_rect;
    int tree_w;
    int action_w;
    int music_w;
    bool drag_split;
} ShellUi;

static ShellUi g;

static void ui_apply_theme(void);
static void ui_layout(void);
static void ui_refresh_texts(void);
static void ui_refresh_rows(void);
static void ui_update_action(void);
static void ui_update_status(void);
static void ui_update_cover(void);
static void ui_apply_path(void);
static void ui_load_folder(const wchar_t *folder);
static void ui_start_action(void);
static void ui_cancel_action(void);
static void ui_worker_events(void);
static void ui_focus_row(int index);
static void ui_focus_first_row(void);
static void ui_fit_list_columns(void);
static void ui_paint_splitter(HDC dc);
static LRESULT ui_list_custom_draw(NMLVCUSTOMDRAW *draw);
static void ui_toggle_check_row(int index);
static bool ui_pick_install_folder(const wchar_t *game_title);
static bool ui_browse_folder(const wchar_t *title, const wchar_t *initial,
                             wchar_t *dst);
static LRESULT ui_volume_required(wchar_t *path, size_t cap);
static LRESULT CALLBACK shell_proc(HWND hwnd, UINT message, WPARAM wparam,
                                   LPARAM lparam);
static int CALLBACK browse_proc(HWND hwnd, UINT message, LPARAM lparam,
                                LPARAM data);

static HFONT ui_make_font(int points, int weight)
{
    HDC dc = GetDC(NULL);
    int height = -12;
    HFONT font;

    if (dc != NULL) {
        height = -MulDiv(points, GetDeviceCaps(dc, LOGPIXELSY), 72);
        ReleaseDC(NULL, dc);
    }
    font = CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    return font;
}

static void ui_set_font(HWND control, HFONT font)
{
    if (control != NULL && font != NULL) {
        SendMessageW(control, WM_SETFONT, (WPARAM)font, TRUE);
    }
}

/* Scales a design-time pixel value with the window font DPI. */
static int ui_dpi_scale(int value)
{
    HDC dc = GetDC(NULL);
    int dpi = 96;

    if (dc != NULL) {
        dpi = GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(NULL, dc);
    }
    if (dpi <= 0) {
        dpi = 96;
    }
    return MulDiv(value, dpi, 96);
}

/* Width of one string in the UI font; used to size buttons and columns. */
static int ui_measure_text(HWND reference, const wchar_t *text)
{
    HDC dc;
    SIZE size;
    HGDIOBJ previous;
    int width = 0;

    if (text == NULL || text[0] == L'\0') {
        return 0;
    }
    dc = GetDC(reference);
    if (dc == NULL) {
        return 0;
    }
    previous = g.font_ui != NULL ? SelectObject(dc, g.font_ui) : NULL;
    if (GetTextExtentPoint32W(dc, text, (int)wcslen(text), &size)) {
        width = (int)size.cx;
    }
    if (previous != NULL) {
        SelectObject(dc, previous);
    }
    ReleaseDC(reference, dc);
    return width;
}

/* Button width from its current caption plus a DPI aware side padding. */
static int ui_measure_button(HWND button, int min_width)
{
    wchar_t text[256];
    int width;

    if (button == NULL) {
        return min_width;
    }
    text[0] = L'\0';
    GetWindowTextW(button, text, sizeof text / sizeof text[0]);
    width = ui_measure_text(button, text) + ui_dpi_scale(30);
    if (width < min_width) {
        width = min_width;
    }
    return width;
}

static COLORREF ui_window_color(void)
{
    return g.dark ? UI_DARK_BG : GetSysColor(COLOR_WINDOW);
}

static COLORREF ui_text_color(void)
{
    return g.dark ? UI_DARK_TEXT : GetSysColor(COLOR_WINDOWTEXT);
}

static COLORREF ui_field_color(void)
{
    return g.dark ? UI_DARK_FIELD : GetSysColor(COLOR_WINDOW);
}

static COLORREF ui_cover_color(void)
{
    return g.dark ? UI_DARK_COVER : UI_LIGHT_COVER;
}

static void ui_delete_brushes(void)
{
    if (g.brush_window != NULL) {
        DeleteObject(g.brush_window);
        g.brush_window = NULL;
    }
    if (g.brush_panel != NULL) {
        DeleteObject(g.brush_panel);
        g.brush_panel = NULL;
    }
    if (g.brush_edit != NULL) {
        DeleteObject(g.brush_edit);
        g.brush_edit = NULL;
    }
}

/*
 * Lets Windows 10/11 draw the common controls with its own dark theme so the
 * header, the scroll bars and the selection highlight stop being bright white.
 */
static void ui_apply_native_theme(void)
{
    const wchar_t *explorer = g.dark ? L"DarkMode_Explorer" : L"";
    const wchar_t *cfd = g.dark ? L"DarkMode_CFD" : L"";
    HWND header;

    if (g.list != NULL) {
        (void)SetWindowTheme(g.list, explorer, NULL);
        header = ListView_GetHeader(g.list);
        if (header != NULL) {
            (void)SetWindowTheme(header, explorer, NULL);
        }
    }
    if (g.tree != NULL) {
        (void)SetWindowTheme(g.tree, explorer, NULL);
    }
    if (g.path_edit != NULL) {
        (void)SetWindowTheme(g.path_edit, cfd, NULL);
    }
    if (g.progress != NULL) {
        (void)SetWindowTheme(g.progress, explorer, NULL);
    }
    if (g.browse != NULL) {
        (void)SetWindowTheme(g.browse, explorer, NULL);
    }
    if (g.action != NULL) {
        (void)SetWindowTheme(g.action, explorer, NULL);
    }
    if (g.music != NULL) {
        (void)SetWindowTheme(g.music, explorer, NULL);
    }
    if (g.create_check != NULL) {
        (void)SetWindowTheme(g.create_check, explorer, NULL);
    }
}

/* Recreates the theme brushes and pushes the palette into the controls. */
static void ui_apply_theme(void)
{
    BOOL dark = g.dark ? TRUE : FALSE;
    COLORREF field = ui_field_color();
    COLORREF text = ui_text_color();

    ui_delete_brushes();
    g.brush_window = CreateSolidBrush(ui_window_color());
    g.brush_panel = CreateSolidBrush(ui_window_color());
    g.brush_edit = CreateSolidBrush(field);
    ui_apply_native_theme();

    if (g.hwnd != NULL) {
        (void)DwmSetWindowAttribute(g.hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark,
                                    (DWORD)sizeof dark);
    }
    if (g.tree != NULL) {
        TreeView_SetBkColor(g.tree, field);
        TreeView_SetTextColor(g.tree, text);
        TreeView_SetLineColor(g.tree, g.dark ? RGB(72, 72, 74)
                                             : GetSysColor(COLOR_3DSHADOW));
    }
    if (g.list != NULL) {
        ListView_SetBkColor(g.list, field);
        ListView_SetTextColor(g.list, text);
        ListView_SetTextBkColor(g.list, field);
    }
    if (g.progress != NULL) {
        (void)SendMessageW(g.progress, PBM_SETBKCOLOR, 0, (LPARAM)field);
        (void)SendMessageW(g.progress, PBM_SETBARCOLOR, 0,
                           (LPARAM)(g.dark ? RGB(0, 122, 204)
                                           : GetSysColor(COLOR_HIGHLIGHT)));
    }
    if (g.hwnd != NULL) {
        RedrawWindow(g.hwnd, NULL, NULL,
                     RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN |
                         RDW_UPDATENOW);
    }
}

static GameItem *ui_selected_item(void)
{
    if (g.selected < 0 || (size_t)g.selected >= g.games.count) {
        return NULL;
    }
    return &g.games.items[g.selected];
}

static size_t ui_checked_count(void)
{
    size_t i;
    size_t count = 0;

    if (g.list == NULL) {
        return 0;
    }
    for (i = 0; i < g.games.count; i++) {
        if (ListView_GetCheckState(g.list, (int)i) != 0) {
            count++;
        }
    }
    return count;
}

static uint64_t ui_checked_bytes(void)
{
    size_t i;
    uint64_t total = 0;

    if (g.list == NULL) {
        return 0;
    }
    for (i = 0; i < g.games.count; i++) {
        if (ListView_GetCheckState(g.list, (int)i) != 0) {
            total += g.games.items[i].size_bytes;
        }
    }
    return total;
}

/*
 * Batch installs (> 1 checked game) must unpack every archive into its own
 * folder, otherwise the games would mix inside one directory.  The checkbox
 * is therefore forced on and locked while more than one item is checked.
 */
static void ui_sync_folder_mode(void)
{
    size_t checked = ui_checked_count();
    bool lock = checked > 1;

    if (lock && !g.settings.create_folders_auto) {
        g.settings.create_folders_auto = true;
        if (g.create_check != NULL) {
            Button_SetCheck(g.create_check, BST_CHECKED);
        }
        game_list_refresh_installed(&g.games, g.settings.install_dir, true);
        ui_refresh_rows();
    }
    if (g.create_check != NULL) {
        EnableWindow(g.create_check,
                     (!lock && !g.simulating) ? TRUE : FALSE);
    }
}

static const wchar_t *ui_item_type_text(const GameItem *item)
{
    return item->type == ITEM_TYPE_RAR ? i18n_text(TXT_TYPE_RAR)
                                       : i18n_text(TXT_TYPE_EXE);
}

static const wchar_t *ui_item_status_text(const GameItem *item)
{
    if (item->type == ITEM_TYPE_RAR) {
        return item->installed ? i18n_text(TXT_INSTALLED)
                               : i18n_text(TXT_EMPTY);
    }
    return i18n_text(TXT_READY);
}

static void ui_free_queue(void)
{
    free(g.queue);
    g.queue = NULL;
    g.queue_count = 0;
    g.queue_pos = 0;
    g.active_row = -1;
}

static void ui_set_action_label(const wchar_t *text)
{
    SetWindowTextW(g.action_label, text != NULL ? text : L"");
}

static void ui_refresh_texts(void)
{
    HWND path_label = GetDlgItem(g.hwnd, IDC_PATH_LABEL);
    static const int column_ids[4] = {
        TXT_GAME_COLUMN, TXT_TYPE_COLUMN, TXT_SIZE_COLUMN, TXT_STATUS_COLUMN};
    int i;

    SetWindowTextW(path_label, i18n_text(TXT_INSTALL_PATH));
    SetWindowTextW(g.create_check, i18n_text(TXT_CREATE_FOLDERS));
    if (media_music_available()) {
        SetWindowTextW(g.music, media_music_is_playing()
                                   ? i18n_text(TXT_MUSIC_STOP)
                                   : i18n_text(TXT_MUSIC_PLAY));
        EnableWindow(g.music, TRUE);
    } else {
        SetWindowTextW(g.music, i18n_text(TXT_MUSIC_MISSING));
        EnableWindow(g.music, FALSE);
    }
    for (i = 0; i < 4; i++) {
        LVCOLUMNW column;

        memset(&column, 0, sizeof column);
        column.mask = LVCF_TEXT;
        column.pszText = (LPWSTR)i18n_text((UiTextId)column_ids[i]);
        (void)ListView_SetColumn(g.list, i, &column);
    }
    ui_update_action();
    ui_update_status();
}

static void ui_refresh_rows(void)
{
    size_t i;

    g.updating_list = true;
    for (i = 0; i < g.games.count; i++) {
        wchar_t size_text[64];

        i18n_format_size(g.games.items[i].size_bytes, size_text,
                         sizeof size_text / sizeof size_text[0]);
        ListView_SetItemText(g.list, (int)i, 1,
                             (LPWSTR)ui_item_type_text(&g.games.items[i]));
        ListView_SetItemText(g.list, (int)i, 2, size_text);
        ListView_SetItemText(g.list, (int)i, 3,
                             (LPWSTR)ui_item_status_text(&g.games.items[i]));
    }
    g.updating_list = false;
}

/* Re-measures the top panel buttons so their captions stay centred. */
static void ui_update_button_widths(void)
{
    int action_w = ui_measure_button(g.action, ui_dpi_scale(150));
    int music_w = ui_measure_button(g.music, ui_dpi_scale(130));

    if (action_w == g.action_w && music_w == g.music_w) {
        return;
    }
    g.action_w = action_w;
    g.music_w = music_w;
    ui_layout();
}

static void ui_update_action(void)
{
    size_t checked;
    wchar_t text[CD_NAME_CHARS + 64];
    size_t cap = sizeof text / sizeof text[0];
    bool enabled = true;

    ui_sync_folder_mode();
    if (g.simulating) {
        SetWindowTextW(g.action, i18n_text(TXT_CANCEL));
        EnableWindow(g.action, TRUE);
        ui_update_button_widths();
        return;
    }
    checked = ui_checked_count();
    if (checked > 1) {
        (void)swprintf(text, cap, i18n_text(TXT_INSTALL_N),
                       (unsigned long long)checked);
        text[cap - 1] = L'\0';
    } else {
        cd_string_copy(text, cap, i18n_text(TXT_INSTALL));
        if (checked == 0 && ui_selected_item() == NULL) {
            enabled = false;
        }
    }
    SetWindowTextW(g.action, text);
    EnableWindow(g.action, enabled);
    ui_update_button_widths();
}

static uint64_t ui_free_space(void)
{
    wchar_t root[CD_PATH_CHARS];
    ULARGE_INTEGER available;

    if (g.settings.install_dir[0] == L'\0') {
        return 0;
    }
    cd_path_root(g.settings.install_dir, root, sizeof root / sizeof root[0]);
    if (root[0] == L'\0' ||
        !GetDiskFreeSpaceExW(root, &available, NULL, NULL)) {
        return 0;
    }
    return (uint64_t)available.QuadPart;
}

static void ui_update_status(void)
{
    wchar_t text[CD_PATH_CHARS + 256];
    wchar_t free_text[64];
    wchar_t selected[192];
    size_t cap = sizeof text / sizeof text[0];
    size_t checked = ui_checked_count();
    uint64_t selected_bytes = ui_checked_bytes();
    uint64_t free_bytes = ui_free_space();

    if (free_bytes > 0) {
        i18n_format_size(free_bytes, free_text,
                         sizeof free_text / sizeof free_text[0]);
    } else {
        cd_string_copy(free_text, sizeof free_text / sizeof free_text[0],
                       i18n_text(TXT_UNKNOWN));
    }
    if (checked > 0) {
        wchar_t size_text[64];

        i18n_format_size(selected_bytes, size_text,
                         sizeof size_text / sizeof size_text[0]);
        (void)swprintf(selected, sizeof selected / sizeof selected[0],
                       L"%ls: %llu (%ls)", i18n_text(TXT_SELECTED),
                       (unsigned long long)checked, size_text);
    } else {
        (void)swprintf(selected, sizeof selected / sizeof selected[0],
                       L"%ls: 0", i18n_text(TXT_SELECTED));
    }
    selected[sizeof selected / sizeof selected[0] - 1] = L'\0';
    (void)swprintf(text, cap, L"%ls: %llu    %ls    %ls %ls: %ls",
                   i18n_text(TXT_FOUND), (unsigned long long)g.games.count,
                   selected, i18n_text(TXT_FREE_ON), g.settings.install_dir,
                   free_text);
    text[cap - 1] = L'\0';
    SetWindowTextW(g.status, text);
}

static void ui_update_cover(void)
{
    GameItem *item;
    wchar_t exe_dir[CD_PATH_CHARS];
    wchar_t exe_name[CD_NAME_CHARS];
    wchar_t splash[CD_PATH_CHARS];

    if (g.cover_loaded) {
        ui_image_free(&g.cover);
        g.cover_loaded = false;
    }
    item = ui_selected_item();
    if (item != NULL && item->cover_path[0] != L'\0') {
        ui_image_init(&g.cover);
        g.cover_loaded = ui_image_load(&g.cover, item->cover_path);
    }
    /*
     * Fallback chain: <BaseName>.jpg/.jpeg/.png/.bmp of the game itself, then
     * the picture of the collection - <ExeName>.png, Autorun.png,
     * <ExeName>.jpg, Autorun.jpg - and only then the "No cover" text that
     * ui_paint_right() draws.
     */
    if (!g.cover_loaded && item != NULL) {
        cd_path_exe_dir(exe_dir, sizeof exe_dir / sizeof exe_dir[0]);
        cd_path_exe_name(exe_name, sizeof exe_name / sizeof exe_name[0]);
        if (media_splash_path(exe_dir, exe_name, splash,
                              sizeof splash / sizeof splash[0])) {
            ui_image_init(&g.cover);
            g.cover_loaded = ui_image_load(&g.cover, splash);
        }
    }
    InvalidateRect(g.hwnd, &g.right_rect, TRUE);
    ui_update_action();
}

/*
 * Keeps the table columns fixed: the three right columns are sized from their
 * own headings and the first one takes the remaining inner width, so the list
 * never shows a horizontal scroll bar.
 */
static void ui_fit_list_columns(void)
{
    static const int column_ids[4] = {TXT_GAME_COLUMN, TXT_TYPE_COLUMN,
                                     TXT_SIZE_COLUMN, TXT_STATUS_COLUMN};
    static const int column_min[4] = {140, 60, 80, 110};
    RECT rc;
    int inner;
    int fixed = 0;
    int i;

    if (g.list == NULL) {
        return;
    }
    GetClientRect(g.list, &rc);
    inner = rc.right - rc.left;
    if (inner <= 0) {
        return;
    }
    for (i = 1; i < 4; i++) {
        int width = ui_measure_text(g.list,
                                    i18n_text((UiTextId)column_ids[i])) +
                    ui_dpi_scale(28);

        if (width < ui_dpi_scale(column_min[i])) {
            width = ui_dpi_scale(column_min[i]);
        }
        (void)ListView_SetColumnWidth(g.list, i, width);
        fixed += width;
    }
    inner -= fixed + 1;
    if (inner < ui_dpi_scale(column_min[0])) {
        inner = ui_dpi_scale(column_min[0]);
    }
    (void)ListView_SetColumnWidth(g.list, 0, inner);
}

/* Draws the thin grab strip that separates the tree from the game list. */
static void ui_paint_splitter(HDC dc)
{
    RECT rc = g.split_rect;
    RECT line;
    HBRUSH background;
    HBRUSH border;
    int line_w;

    if (rc.right <= rc.left || rc.bottom <= rc.top) {
        return;
    }
    background = CreateSolidBrush(ui_window_color());
    FillRect(dc, &rc, background);
    DeleteObject(background);

    line_w = ui_dpi_scale(2);
    if (line_w < 1) {
        line_w = 1;
    }
    line = rc;
    line.left = rc.left + (rc.right - rc.left - line_w) / 2;
    line.right = line.left + line_w;
    border = CreateSolidBrush(g.dark ? UI_DARK_BORDER
                                     : GetSysColor(COLOR_3DSHADOW));
    FillRect(dc, &line, border);
    DeleteObject(border);
}

/* Soft zebra striping for the dark theme (grid lines were removed). */
static LRESULT ui_list_custom_draw(NMLVCUSTOMDRAW *draw)
{
    if (!g.dark) {
        return CDRF_DODEFAULT;
    }
    switch (draw->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        return CDRF_NOTIFYITEMDRAW;
    case CDDS_ITEMPREPAINT:
        {
            if ((draw->nmcd.uItemState & CDIS_SELECTED) != 0) {
                draw->clrTextBk = UI_DARK_ROW_SELECTED;
                draw->clrText = UI_DARK_ROW_SELECTED_TEXT;
            } else {
                if (draw->nmcd.dwItemSpec % 2 == 0) {
                    draw->clrTextBk = UI_DARK_ROW_EVEN;
                } else {
                    draw->clrTextBk = UI_DARK_ROW_ODD;
                }
                draw->clrText = UI_DARK_TEXT;
            }
        }
        return CDRF_DODEFAULT;
    default:
        break;
    }
    return CDRF_DODEFAULT;
}

/* Startup: put the cursor on the first row so the keyboard works at once. */
static void ui_focus_first_row(void)
{
    if (g.list == NULL) {
        return;
    }
    if (g.games.count > 0) {
        g.selected = 0;
        ListView_SetItemState(g.list, 0, LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
        (void)SendMessageW(g.list, LVM_ENSUREVISIBLE, 0, FALSE);
        ui_update_cover();
    }
    SetFocus(g.list);
}


static void ui_layout(void)
{
    RECT rc;
    int margin = UI_MARGIN;
    int gap = 10;
    int top_h = 86;
    int bottom_h = 78;
    int button_gap = 8;
    int action_w;
    int music_w;
    int bx;
    int music_x;
    int label_w = 112;
    int browse_w;
    int path_x;
    int path_w;
    int avail;
    int tree_w;
    int tree_min;
    int tree_max;
    int split_w;
    int list_x;
    int list_w;
    int right_x;
    int right_w;
    int body_y;
    int body_h;

    if (g.hwnd == NULL) {
        return;
    }
    GetClientRect(g.hwnd, &rc);
    action_w = g.action_w;
    if (action_w <= 0) {
        action_w = ui_measure_button(g.action, ui_dpi_scale(150));
    }
    music_w = g.music_w;
    if (music_w <= 0) {
        music_w = ui_measure_button(g.music, ui_dpi_scale(130));
    }
    bx = rc.right - margin - action_w - button_gap - music_w;
    music_x = bx + action_w + button_gap;
    browse_w = ui_dpi_scale(34);
    path_x = margin + label_w;
    path_w = bx - gap - path_x - browse_w - 4;
    if (path_w < 80) {
        path_w = 80;
    }

    MoveWindow(GetDlgItem(g.hwnd, IDC_PATH_LABEL), margin, 16, label_w, 20,
               TRUE);
    MoveWindow(g.path_edit, path_x, 10, path_w, ui_dpi_scale(26), TRUE);
    MoveWindow(g.browse, path_x + path_w + 4, 10, browse_w, ui_dpi_scale(26),
               TRUE);
    MoveWindow(g.create_check, path_x, 46, bx - path_x - 4, 22, TRUE);
    MoveWindow(g.action, bx, 10, action_w, ui_dpi_scale(28), TRUE);
    MoveWindow(g.music, music_x, 10, music_w, ui_dpi_scale(28), TRUE);

    body_y = top_h;
    body_h = rc.bottom - bottom_h - top_h;
    if (body_h < 120) {
        body_h = 120;
    }
    avail = rc.right - margin * 2;
    tree_min = ui_dpi_scale(UI_TREE_MIN);
    tree_max = avail * UI_TREE_MAX_PERCENT / 100;
    if (tree_max < tree_min) {
        tree_max = tree_min;
    }
    if (g.tree_w <= 0) {
        g.tree_w = avail * 20 / 100;
    }
    if (g.tree_w < tree_min) {
        g.tree_w = tree_min;
    }
    if (g.tree_w > tree_max) {
        g.tree_w = tree_max;
    }
    tree_w = g.tree_w;
    split_w = ui_dpi_scale(UI_SPLIT_W);

    list_x = margin + tree_w + split_w;
    list_w = avail * 44 / 100;
    if (list_w < ui_dpi_scale(380)) {
        list_w = ui_dpi_scale(380);
    }
    right_x = list_x + list_w + gap;
    right_w = rc.right - margin - right_x;
    if (right_w < ui_dpi_scale(260)) {
        list_w -= ui_dpi_scale(260) - right_w;
        if (list_w < ui_dpi_scale(300)) {
            list_w = ui_dpi_scale(300);
        }
        right_x = list_x + list_w + gap;
        right_w = rc.right - margin - right_x;
    }
    if (list_w < 1) {
        list_w = 1;
    }
    if (right_w < 1) {
        right_w = 1;
    }

    MoveWindow(g.tree, margin, body_y, tree_w, body_h, TRUE);
    g.split_rect.left = margin + tree_w;
    g.split_rect.top = body_y;
    g.split_rect.right = g.split_rect.left + split_w;
    g.split_rect.bottom = body_y + body_h;
    MoveWindow(g.list, list_x, body_y, list_w, body_h, TRUE);
    g.right_rect.left = right_x;
    g.right_rect.top = body_y;
    g.right_rect.right = right_x + right_w;
    g.right_rect.bottom = body_y + body_h;

    MoveWindow(g.progress, margin, rc.bottom - bottom_h + 8,
               rc.right - margin * 2, 18, TRUE);
    MoveWindow(g.action_label, margin, rc.bottom - bottom_h + 34,
               (rc.right - margin * 2) / 2, 20, TRUE);
    MoveWindow(g.status, margin + (rc.right - margin * 2) / 2,
               rc.bottom - bottom_h + 34, (rc.right - margin * 2) / 2, 20,
               TRUE);

    ui_fit_list_columns();
    InvalidateRect(g.hwnd, &g.right_rect, TRUE);
    InvalidateRect(g.hwnd, &g.split_rect, TRUE);
}

static HTREEITEM ui_tree_add(HTREEITEM parent, CollectionFolder *folder)
{
    TVINSERTSTRUCTW insert;
    HTREEITEM item;
    CollectionFolder *child;

    memset(&insert, 0, sizeof insert);
    insert.hParent = parent;
    insert.hInsertAfter = TVI_LAST;
    insert.item.mask = TVIF_TEXT | TVIF_PARAM;
    insert.item.pszText = folder->name;
    insert.item.lParam = (LPARAM)folder;
    item = (HTREEITEM)SendMessageW(g.tree, TVM_INSERTITEMW, 0,
                                   (LPARAM)&insert);
    if (item == NULL) {
        return NULL;
    }
    for (child = folder->first_child; child != NULL;
         child = child->next_sibling) {
        (void)ui_tree_add(item, child);
    }
    return item;
}

static void ui_clear_list(void)
{
    g.updating_list = true;
    (void)ListView_DeleteAllItems(g.list);
    g.updating_list = false;
    g.selected = -1;
    if (g.cover_loaded) {
        ui_image_free(&g.cover);
        g.cover_loaded = false;
    }
    InvalidateRect(g.hwnd, &g.right_rect, TRUE);
}

static void ui_fill_list(void)
{
    size_t i;

    g.updating_list = true;
    (void)ListView_DeleteAllItems(g.list);
    for (i = 0; i < g.games.count; i++) {
        const GameItem *item = &g.games.items[i];
        wchar_t size_text[64];
        LVITEMW entry;

        memset(&entry, 0, sizeof entry);
        entry.mask = LVIF_TEXT | LVIF_PARAM;
        entry.iItem = (int)i;
        entry.pszText = (LPWSTR)item->title;
        entry.lParam = (LPARAM)i;
        if (ListView_InsertItem(g.list, &entry) < 0) {
            continue;
        }
        i18n_format_size(item->size_bytes, size_text,
                         sizeof size_text / sizeof size_text[0]);
        ListView_SetItemText(g.list, (int)i, 1,
                             (LPWSTR)ui_item_type_text(item));
        ListView_SetItemText(g.list, (int)i, 2, size_text);
        ListView_SetItemText(g.list, (int)i, 3,
                             (LPWSTR)ui_item_status_text(item));
        /* Nothing is checked by default: the user picks what to install. */
        ListView_SetCheckState(g.list, (int)i, FALSE);
    }
    g.updating_list = false;
    g.selected = -1;
    if (g.games.count > 0) {
        g.selected = 0;
        ListView_SetItemState(g.list, 0, LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
    }
    ui_update_cover();
    ui_update_action();
    ui_update_status();
    ui_fit_list_columns();
}

static void ui_focus_row(int index)
{
    if (index < 0 || (size_t)index >= g.games.count) {
        return;
    }
    ListView_SetItemState(g.list, index, LVIS_SELECTED | LVIS_FOCUSED,
                          LVIS_SELECTED | LVIS_FOCUSED);
    (void)SendMessageW(g.list, LVM_ENSUREVISIBLE, (WPARAM)index, FALSE);
}

/* Insert toggles the checkbox of the focused row and steps one row down. */
static void ui_toggle_check_row(int index)
{
    bool checked;

    if (index < 0 || (size_t)index >= g.games.count) {
        return;
    }
    checked = ListView_GetCheckState(g.list, index) != 0;
    ListView_SetCheckState(g.list, index, checked ? FALSE : TRUE);
    ui_focus_row(index + 1);
    ui_update_action();
    ui_update_status();
}

static void ui_load_folder(const wchar_t *folder)
{
    GameList fresh;
    wchar_t error[512];
    wchar_t text[640];

    if (folder == NULL || folder[0] == L'\0') {
        return;
    }
    error[0] = L'\0';
    memset(&fresh, 0, sizeof fresh);
    if (!collection_scan_folder(&g.collection, folder,
                                g.settings.install_dir,
                                g.settings.create_folders_auto, &fresh,
                                error, sizeof error / sizeof error[0])) {
        game_list_free(&g.games);
        ui_clear_list();
        (void)swprintf(text, sizeof text / sizeof text[0], L"%ls: %ls",
                       i18n_text(TXT_SCAN_ERROR),
                       error[0] != L'\0' ? error
                                         : i18n_text(TXT_CONTENT_MISSING));
        SetWindowTextW(g.status, text);
        ui_set_action_label(i18n_text(TXT_SELECT_ITEM));
        ui_update_action();
        return;
    }
    game_list_free(&g.games);
    g.games = fresh;
    cd_string_copy(g.folder, sizeof g.folder / sizeof g.folder[0], folder);
    ui_fill_list();
    ui_set_action_label(i18n_text(TXT_READY));
    ui_update_status();
}

/* Paints the right pane: the whole block is a backdrop for the cover art. */
static void ui_paint_right(HDC dc)
{
    RECT pane = g.right_rect;
    RECT inner;
    HBRUSH background;
    HBRUSH border;
    GameItem *item;
    int pad = 10;

    if (pane.right <= pane.left || pane.bottom <= pane.top) {
        return;
    }
    background = CreateSolidBrush(ui_cover_color());
    FillRect(dc, &pane, background);
    DeleteObject(background);
    /* Thin dark frame instead of the bright default container border. */
    border = CreateSolidBrush(g.dark ? UI_DARK_BORDER
                                     : GetSysColor(COLOR_3DSHADOW));
    (void)FrameRect(dc, &pane, border);
    DeleteObject(border);

    item = ui_selected_item();
    inner = pane;
    InflateRect(&inner, -pad, -pad);
    if (inner.right <= inner.left || inner.bottom <= inner.top) {
        return;
    }
    if (item != NULL && g.cover_loaded && g.cover.image != NULL &&
        g.cover.width > 0 && g.cover.height > 0) {
        int inner_w = inner.right - inner.left;
        int inner_h = inner.bottom - inner.top;
        double sx = (double)inner_w / (double)g.cover.width;
        double sy = (double)inner_h / (double)g.cover.height;
        double scale = sx < sy ? sx : sy;
        int draw_w = (int)((double)g.cover.width * scale);
        int draw_h = (int)((double)g.cover.height * scale);

        if (draw_w > 0 && draw_h > 0) {
            ui_image_draw(dc, &g.cover, inner.left + (inner_w - draw_w) / 2,
                          inner.top + (inner_h - draw_h) / 2, draw_w,
                          draw_h);
            return;
        }
    }
    SelectObject(dc, g.font_ui);
    SetTextColor(dc, g.dark ? RGB(120, 124, 130) : RGB(130, 134, 140));
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc,
              item != NULL ? i18n_text(TXT_NO_COVER)
                           : i18n_text(TXT_SELECT_ITEM),
              -1, &inner, DT_CENTER | DT_VCENTER | DT_WORDBREAK | DT_NOPREFIX);
}

static void ui_set_busy(bool busy)
{
    EnableWindow(g.tree, !busy);
    EnableWindow(g.list, !busy);
    EnableWindow(g.path_edit, !busy);
    EnableWindow(g.browse, !busy);
    EnableWindow(g.create_check, !busy);
}

static void ui_progress_label(int percent)
{
    wchar_t text[CD_NAME_CHARS + 128];
    const GameItem *item;

    if (!g.simulating || g.active_row < 0 ||
        (size_t)g.active_row >= g.games.count) {
        return;
    }
    item = &g.games.items[g.active_row];
    (void)swprintf(text, sizeof text / sizeof text[0],
                   i18n_text(item->type == ITEM_TYPE_RAR ? TXT_SIM_INSTALL
                                                       : TXT_SIM_RUN),
                   item->title, percent);
    ui_set_action_label(text);
}

static void ui_start_action(void)
{
    size_t checked;
    size_t i;
    size_t count = 0;
    size_t *queue;

    if (g.simulating) {
        ui_cancel_action();
        return;
    }
    ui_apply_path();
    checked = ui_checked_count();
    if (checked > 0) {
        count = checked;
    } else if (g.selected >= 0) {
        count = 1;
    }
    if (count == 0) {
        ui_set_action_label(i18n_text(TXT_SELECT_ITEM));
        return;
    }
    queue = (size_t *)malloc(count * sizeof(size_t));
    if (queue == NULL) {
        ui_set_action_label(i18n_text(TXT_SELECT_ITEM));
        return;
    }
    count = 0;
    if (checked > 0) {
        for (i = 0; i < g.games.count; i++) {
            if (ListView_GetCheckState(g.list, (int)i) != 0) {
                queue[count++] = i;
            }
        }
    } else {
        queue[count++] = (size_t)g.selected;
    }
    /* A single game with "create folders" switched off asks for its folder. */
    if (count == 1 && !g.settings.create_folders_auto &&
        !ui_pick_install_folder(g.games.items[queue[0]].title)) {
        free(queue);
        ui_set_action_label(i18n_text(TXT_READY));
        return;
    }
    ui_free_queue();
    g.queue = queue;
    g.queue_count = count;
    g.queue_pos = 0;
    g.active_row = -1;
    g.progress_value = 0;
    g.simulating = true;
    (void)SendMessageW(g.progress, PBM_SETPOS, 0, 0);
    ui_set_busy(true);
    ui_update_action();
    ui_set_action_label(i18n_text(TXT_READY));
    if (!worker_start(g.hwnd, g.games.items, g.games.count, queue, count,
                      g.settings.install_dir,
                      g.settings.create_folders_auto,
                      g.settings.publisher)) {
        g.simulating = false;
        ui_free_queue();
        ui_set_busy(false);
        ui_set_action_label(i18n_text(TXT_INSTALL_ERROR));
        ui_update_status();
        ui_update_action();
    }
}

static void ui_worker_finish(bool cancelled, const wchar_t *message)
{
    worker_shutdown();
    g.simulating = false;
    g.progress_value = cancelled ? 0 : 100;
    (void)SendMessageW(g.progress, PBM_SETPOS, (WPARAM)g.progress_value, 0);
    ui_free_queue();
    ui_set_busy(false);
    game_list_refresh_installed(&g.games, g.settings.install_dir,
                                g.settings.create_folders_auto);
    ui_refresh_rows();
    if (cancelled) {
        ui_set_action_label(i18n_text(TXT_CANCELLED));
    } else if (message != NULL && message[0] != L'\0') {
        ui_set_action_label(message);
    } else {
        ui_set_action_label(i18n_text(TXT_SIM_DONE));
    }
    ui_update_status();
    ui_update_action();
    InvalidateRect(g.hwnd, &g.right_rect, TRUE);
}

/* Stops the running queue: the action button doubles as Cancel. */
static void ui_cancel_action(void)
{
    if (!g.simulating) {
        return;
    }
    worker_cancel();
    ui_set_action_label(i18n_text(TXT_CANCELLED));
}

/* Drains the events posted by the worker; one call per WM_APP_WORKER. */
static void ui_worker_events(void)
{
    WorkerEvent event;

    while (worker_next_event(&event)) {
        if (event.kind == WORKER_EVENT_ITEM) {
            if (event.row >= 0 && (size_t)event.row < g.games.count) {
                ListView_SetItemText(g.list, event.row, 3,
                                     (LPWSTR)event.text);
                if (event.state == WORKER_ITEM_DONE &&
                    g.games.items[event.row].type == ITEM_TYPE_RAR) {
                    g.games.items[event.row].installed = true;
                }
            }
        } else if (event.kind == WORKER_EVENT_PROGRESS) {
            g.active_row = event.row;
            g.progress_value = event.percent;
            (void)SendMessageW(g.progress, PBM_SETPOS,
                               (WPARAM)g.progress_value, 0);
            ui_progress_label(g.progress_value);
        } else if (event.kind == WORKER_EVENT_FINISHED) {
            ui_worker_finish(event.cancelled, event.text);
        }
    }
}

static void ui_apply_path(void)
{
    wchar_t text[CD_PATH_CHARS];

    GetWindowTextW(g.path_edit, text, sizeof text / sizeof text[0]);
    cd_string_trim(text);
    cd_string_strip_trailing_slashes(text);
    if (text[0] == L'\0') {
        SetWindowTextW(g.path_edit, g.settings.install_dir);
        return;
    }
    cd_string_copy(g.settings.install_dir,
                   sizeof g.settings.install_dir /
                       sizeof g.settings.install_dir[0],
                   text);
    SetWindowTextW(g.path_edit, g.settings.install_dir);
    game_list_refresh_installed(&g.games, g.settings.install_dir,
                                g.settings.create_folders_auto);
    ui_refresh_rows();
    ui_update_status();
    ui_update_action();
    InvalidateRect(g.hwnd, &g.right_rect, TRUE);
}

static int CALLBACK browse_proc(HWND hwnd, UINT message, LPARAM lparam,
                                LPARAM data)
{
    (void)lparam;
    if (message == BFFM_INITIALIZED) {
        const wchar_t *initial = (const wchar_t *)(LONG_PTR)data;

        if (initial != NULL && initial[0] != L'\0') {
            (void)SendMessageW(hwnd, BFFM_SETSELECTIONW, TRUE,
                               (LPARAM)initial);
        }
    }
    return 0;
}

/* Shows the shell folder picker; dst must hold CD_PATH_CHARS characters. */
static bool ui_browse_folder(const wchar_t *title, const wchar_t *initial,
                             wchar_t *dst)
{
    BROWSEINFOW info;
    wchar_t display[CD_PATH_CHARS];
    LPITEMIDLIST item;
    bool chosen = false;

    memset(&info, 0, sizeof info);
    memset(display, 0, sizeof display);
    info.hwndOwner = g.hwnd;
    info.pszDisplayName = display;
    info.lpszTitle = (LPWSTR)title;
    info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_EDITBOX;
    info.lpfn = browse_proc;
    info.lParam = (LPARAM)initial;
    item = SHBrowseForFolderW(&info);
    if (item == NULL) {
        return false;
    }
    dst[0] = L'\0';
    if (SHGetPathFromIDListW(item, dst) && dst[0] != L'\0') {
        chosen = true;
    }
    CoTaskMemFree(item);
    if (!chosen) {
        dst[0] = L'\0';
    }
    return chosen;
}

static void ui_browse(void)
{
    wchar_t path[CD_PATH_CHARS];

    if (!ui_browse_folder(i18n_text(TXT_SELECT_FOLDER), g.settings.install_dir,
                          path)) {
        return;
    }
    SetWindowTextW(g.path_edit, path);
    ui_apply_path();
}

/*
 * Asks for the install folder of one game (used when "create folders" is
 * off).  Returns false when the user cancelled, which aborts the install.
 */
static bool ui_pick_install_folder(const wchar_t *game_title)
{
    wchar_t title[CD_NAME_CHARS + 128];
    wchar_t path[CD_PATH_CHARS];

    (void)swprintf(title, sizeof title / sizeof title[0],
                   i18n_text(TXT_SELECT_INSTALL_FOLDER),
                   game_title != NULL ? game_title : L"");
    title[sizeof title / sizeof title[0] - 1] = L'\0';
    if (!ui_browse_folder(title, g.settings.install_dir, path)) {
        return false;
    }
    cd_string_copy(g.settings.install_dir,
                   sizeof g.settings.install_dir /
                       sizeof g.settings.install_dir[0],
                   path);
    cd_string_strip_trailing_slashes(g.settings.install_dir);
    SetWindowTextW(g.path_edit, g.settings.install_dir);
    game_list_refresh_installed(&g.games, g.settings.install_dir,
                                g.settings.create_folders_auto);
    ui_refresh_rows();
    return true;
}

/*
 * Change-disk prompt of archive_engine (WM_APP_VOLUME).  It runs on the UI
 * thread while the worker inside SendMessageW waits for the answer: Yes retries
 * the search for the volume at `path`, No lets the user point at the folder that
 * holds it, Cancel aborts the extraction.  `path` is the buffer of the engine,
 * cap characters including the terminator.  Returns non-zero when the volume is
 * readable again.
 */
static LRESULT ui_volume_required(wchar_t *path, size_t cap)
{
    wchar_t message[CD_PATH_CHARS + CD_NAME_CHARS];
    wchar_t leaf[CD_NAME_CHARS];
    wchar_t start[CD_PATH_CHARS];
    wchar_t dir[CD_PATH_CHARS];
    wchar_t candidate[CD_PATH_CHARS];
    int answer;

    if (path == NULL || cap == 0) {
        return 0;
    }
    path[cap - 1] = L'\0';
    cd_path_filename(path, leaf, sizeof leaf / sizeof leaf[0]);
    for (;;) {
        (void)swprintf(message, sizeof message / sizeof message[0],
                       i18n_text(TXT_VOLUME_TEXT), path);
        message[sizeof message / sizeof message[0] - 1] = L'\0';
        answer = MessageBoxW(g.hwnd, message, i18n_text(TXT_VOLUME_TITLE),
                             MB_YESNOCANCEL | MB_ICONWARNING |
                                 MB_SETFOREGROUND | MB_TOPMOST);
        if (answer == IDYES && cd_path_file_exists(path)) {
            return 1;
        }
        if (answer == IDNO) {
            cd_path_dirname(path, start, sizeof start / sizeof start[0]);
            if (ui_browse_folder(i18n_text(TXT_VOLUME_TITLE), start, dir) &&
                cd_path_join(candidate, CD_PATH_CHARS, dir, leaf) &&
                cd_path_file_exists(candidate)) {
                cd_string_copy(path, cap, candidate);
                return 1;
            }
        } else if (answer != IDYES) {
            return 0;                       /* Cancel / the box was closed */
        }
        MessageBoxW(g.hwnd, i18n_text(TXT_VOLUME_MISSING),
                    i18n_text(TXT_VOLUME_TITLE),
                    MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
    }
}

static void ui_toggle_music(void)
{
    bool ok;

    if (!media_music_available()) {
        SetWindowTextW(g.status, i18n_text(TXT_MUSIC_MISSING));
        return;
    }
    ok = media_music_toggle();
    ui_refresh_texts();
    if (!ok) {
        SetWindowTextW(g.status, i18n_text(TXT_MUSIC_ERROR));
    }
}

static void ui_create_folders_changed(void)
{
    g.settings.create_folders_auto =
        Button_GetCheck(g.create_check) == BST_CHECKED;
    game_list_refresh_installed(&g.games, g.settings.install_dir,
                                g.settings.create_folders_auto);
    ui_refresh_rows();
    ui_update_status();
    ui_update_action();
    InvalidateRect(g.hwnd, &g.right_rect, TRUE);
}

static int ui_create_controls(HWND hwnd)
{
    static const wchar_t *const column_titles[4] = {L"Game", L"Type", L"Size",
                                                    L"Status"};
    int i;

    g.hwnd = hwnd;
    g.font_ui = ui_make_font(9, FW_NORMAL);
    g.font_bold = ui_make_font(9, FW_BOLD);
    if (g.font_ui == NULL || g.font_bold == NULL) {
        return -1;
    }

    CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
                    0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_PATH_LABEL,
                    g.instance, NULL);
    g.path_edit = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", g.settings.install_dir,
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP, 0, 0, 0, 0,
        hwnd, (HMENU)(INT_PTR)IDC_PATH_EDIT, g.instance, NULL);
    g.browse = CreateWindowExW(
        0, L"BUTTON", L"...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_BROWSE, g.instance, NULL);
    g.create_check = CreateWindowExW(
        0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
        0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_CREATE, g.instance, NULL);
    g.action = CreateWindowExW(
        0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
        0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_ACTION, g.instance, NULL);
    g.music = CreateWindowExW(
        0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_MUSIC, g.instance, NULL);
    g.tree = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES |
            TVS_LINESATROOT | TVS_SHOWSELALWAYS,
        0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_TREE, g.instance, NULL);
    g.list = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL |
            LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
        0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_LIST, g.instance, NULL);
    g.progress = CreateWindowExW(
        0, PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
        0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_PROGRESS, g.instance, NULL);
    g.action_label = CreateWindowExW(
        0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS,
        0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_ACTION_LABEL, g.instance, NULL);
    g.status = CreateWindowExW(
        0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_ENDELLIPSIS,
        0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_STATUS, g.instance, NULL);

    if (g.path_edit == NULL || g.browse == NULL || g.create_check == NULL ||
        g.action == NULL || g.music == NULL || g.tree == NULL ||
        g.list == NULL || g.progress == NULL || g.action_label == NULL ||
        g.status == NULL) {
        return -1;
    }

    ui_set_font(g.path_edit, g.font_ui);
    ui_set_font(g.browse, g.font_ui);
    ui_set_font(g.create_check, g.font_ui);
    ui_set_font(g.action, g.font_ui);
    ui_set_font(g.music, g.font_ui);
    ui_set_font(g.tree, g.font_ui);
    ui_set_font(g.list, g.font_ui);
    ui_set_font(GetDlgItem(hwnd, IDC_PATH_LABEL), g.font_ui);
    ui_set_font(g.action_label, g.font_bold);
    ui_set_font(g.status, g.font_ui);

    (void)ListView_SetExtendedListViewStyle(
        g.list, LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES | LVS_EX_DOUBLEBUFFER);
    for (i = 0; i < 4; i++) {
        LVCOLUMNW column;

        memset(&column, 0, sizeof column);
        column.mask = LVCF_TEXT | LVCF_WIDTH;
        column.pszText = (LPWSTR)column_titles[i];
        column.cx = 100;
        (void)ListView_InsertColumn(g.list, i, &column);
    }
    Button_SetCheck(g.create_check, g.settings.create_folders_auto ? BST_CHECKED
                                                                   : BST_UNCHECKED);
    if (g.collection.root != NULL) {
        g.root_item = ui_tree_add(TVI_ROOT, g.collection.root);
        if (g.root_item != NULL) {
            (void)TreeView_Expand(g.tree, g.root_item, TVE_EXPAND);
        }
    }
    if (!g.collection.content_exists) {
        SetWindowTextW(g.status, i18n_text(TXT_CONTENT_MISSING));
    }
    ui_apply_theme();
    ui_refresh_texts();
    return 0;
}

static LRESULT CALLBACK shell_proc(HWND hwnd, UINT message, WPARAM wparam,
                                   LPARAM lparam)
{
    switch (message) {
    case WM_CREATE:
        if (ui_create_controls(hwnd) != 0) {
            return -1;
        }
        return 0;

    case WM_SIZE:
        (void)wparam;
        (void)lparam;
        ui_layout();
        return 0;

    case WM_GETMINMAXINFO:
        {
            MINMAXINFO *info = (MINMAXINFO *)lparam;

            info->ptMinTrackSize.x = 1000;
            info->ptMinTrackSize.y = 640;
        }
        return 0;

    case WM_ERASEBKGND:
        {
            HDC dc = (HDC)wparam;
            RECT rc;

            GetClientRect(hwnd, &rc);
            FillRect(dc, &rc, g.brush_window != NULL
                                   ? g.brush_window
                                   : (HBRUSH)(COLOR_WINDOW + 1));
        }
        return 1;

    case WM_CTLCOLORSTATIC:
        {
            HDC dc = (HDC)wparam;

            if (g.brush_panel == NULL) {
                break;
            }
            SetTextColor(dc, ui_text_color());
            SetBkColor(dc, ui_window_color());
            return (LRESULT)g.brush_panel;
        }

    case WM_CTLCOLOREDIT:
        {
            HDC dc = (HDC)wparam;

            if (g.brush_edit == NULL) {
                break;
            }
            SetTextColor(dc, ui_text_color());
            SetBkColor(dc, ui_field_color());
            return (LRESULT)g.brush_edit;
        }

    case WM_CTLCOLORBTN:
        {
            HDC dc = (HDC)wparam;

            /*
             * The push buttons are painted by the native dark visual style;
             * only the check box needs the window brush behind its glyph.
             */
            if (g.brush_panel == NULL || (HWND)lparam != g.create_check) {
                break;
            }
            SetTextColor(dc, ui_text_color());
            SetBkColor(dc, ui_window_color());
            return (LRESULT)g.brush_panel;
        }

    case WM_SETCURSOR:
        if (LOWORD(lparam) == HTCLIENT) {
            POINT pt;

            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            if (PtInRect(&g.split_rect, pt)) {
                SetCursor(LoadCursorW(NULL, IDC_SIZEWE));
                return TRUE;
            }
        }
        break;

    case WM_LBUTTONDOWN:
        {
            POINT pt;

            pt.x = GET_X_LPARAM(lparam);
            pt.y = GET_Y_LPARAM(lparam);
            if (PtInRect(&g.split_rect, pt)) {
                g.drag_split = true;
                (void)SetCapture(hwnd);
                SetCursor(LoadCursorW(NULL, IDC_SIZEWE));
                return 0;
            }
        }
        break;

    case WM_MOUSEMOVE:
        if (g.drag_split) {
            RECT rc;
            int split_w = ui_dpi_scale(UI_SPLIT_W);
            int tree_min = ui_dpi_scale(UI_TREE_MIN);
            int tree_max;

            GetClientRect(hwnd, &rc);
            tree_max = (rc.right - UI_MARGIN * 2) * UI_TREE_MAX_PERCENT / 100;
            if (tree_max < tree_min) {
                tree_max = tree_min;
            }
            g.tree_w = GET_X_LPARAM(lparam) - UI_MARGIN - split_w / 2;
            if (g.tree_w < tree_min) {
                g.tree_w = tree_min;
            }
            if (g.tree_w > tree_max) {
                g.tree_w = tree_max;
            }
            ui_layout();
            return 0;
        }
        break;

    case WM_LBUTTONUP:
        if (g.drag_split) {
            g.drag_split = false;
            (void)ReleaseCapture();
            return 0;
        }
        break;

    case WM_CAPTURECHANGED:
        g.drag_split = false;
        break;

    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case IDC_BROWSE:
            if (HIWORD(wparam) == BN_CLICKED) {
                ui_browse();
            }
            break;
        case IDC_CREATE:
            if (HIWORD(wparam) == BN_CLICKED) {
                ui_create_folders_changed();
            }
            break;
        case IDC_ACTION:
            if (HIWORD(wparam) == BN_CLICKED) {
                ui_start_action();
            }
            break;
        case IDC_MUSIC:
            if (HIWORD(wparam) == BN_CLICKED) {
                ui_toggle_music();
            }
            break;
        case IDC_PATH_EDIT:
            if (HIWORD(wparam) == EN_KILLFOCUS) {
                ui_apply_path();
            }
            break;
        default:
            break;
        }
        return 0;

    case WM_NOTIFY:
        {
            NMHDR *header = (NMHDR *)lparam;
            HWND list_header =
                g.list != NULL ? ListView_GetHeader(g.list) : NULL;

            /* Column widths belong to the layout: block header dragging. */
            if (list_header != NULL && header->hwndFrom == list_header &&
                (header->code == HDN_BEGINTRACKW ||
                 header->code == HDN_BEGINTRACKA ||
                 header->code == HDN_DIVIDERDBLCLICKW ||
                 header->code == HDN_DIVIDERDBLCLICKA)) {
                return TRUE;
            }
            if (header->idFrom == IDC_TREE &&
                header->code == TVN_SELCHANGEDW) {
                NMTREEVIEWW *change = (NMTREEVIEWW *)lparam;

                if (!g.ignore_tree_change && change->itemNew.lParam != 0) {
                    CollectionFolder *folder =
                        (CollectionFolder *)(LONG_PTR)change->itemNew.lParam;

                    ui_load_folder(folder->path);
                }
            } else if (header->idFrom == IDC_LIST) {
                if (header->code == NM_CUSTOMDRAW) {
                    NMLVCUSTOMDRAW *draw = (NMLVCUSTOMDRAW *)lparam;

                    if (draw->nmcd.hdr.hwndFrom == g.list) {
                        return ui_list_custom_draw(draw);
                    }
                } else if (header->code == LVN_ITEMCHANGED &&
                           !g.updating_list) {
                    NMLISTVIEW *change = (NMLISTVIEW *)lparam;

                    if (change->iItem >= 0 &&
                        (change->uChanged & LVIF_STATE) != 0) {
                        if (((change->uOldState ^ change->uNewState) &
                             LVIS_SELECTED) != 0) {
                            if ((change->uNewState & LVIS_SELECTED) != 0) {
                                g.selected = change->iItem;
                            } else if (g.selected == change->iItem) {
                                g.selected = -1;
                            }
                            ui_update_cover();
                        }
                        ui_update_status();
                        ui_update_action();
                    }
                } else if (header->code == LVN_KEYDOWN) {
                    NMLVKEYDOWN *key = (NMLVKEYDOWN *)lparam;

                    if (key->wVKey == VK_INSERT) {
                        int focus = ListView_GetNextItem(g.list, -1,
                                                         LVNI_FOCUSED);

                        ui_toggle_check_row(focus >= 0 ? focus : g.selected);
                    }
                } else if (header->code == NM_DBLCLK) {
                    ui_start_action();
                }
            }
        }
        return 0;

    case WM_TIMER:
        if (wparam == IDT_MUSIC) {
            media_music_service();
        }
        return 0;

    case WM_APP_WORKER:
        ui_worker_events();
        return 0;

    case WM_APP_VOLUME:
        return ui_volume_required((wchar_t *)wparam, (size_t)lparam);

    case WM_APP_SCAN:
        if (g.collection.content_exists) {
            g.ignore_tree_change = true;
            if (g.root_item != NULL) {
                (void)TreeView_SelectItem(g.tree, g.root_item);
            }
            g.ignore_tree_change = false;
            ui_load_folder(g.collection.content_dir);
            ui_focus_first_row();
        } else {
            SetWindowTextW(g.status, i18n_text(TXT_CONTENT_MISSING));
        }
        return 0;

    case WM_PAINT:
        {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);

            ui_paint_splitter(dc);
            ui_paint_right(dc);
            EndPaint(hwnd, &ps);
        }
        return 0;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        worker_shutdown();
        KillTimer(hwnd, IDT_MUSIC);
        ui_free_queue();
        if (g.cover_loaded) {
            ui_image_free(&g.cover);
            g.cover_loaded = false;
        }
        game_list_free(&g.games);
        collection_tree_free(&g.collection);
        if (g.font_ui != NULL) {
            DeleteObject(g.font_ui);
        }
        if (g.font_bold != NULL) {
            DeleteObject(g.font_bold);
        }
        ui_delete_brushes();
        media_music_close();
        g.hwnd = NULL;
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

int main_wnd_run(HINSTANCE instance, const ShellSettings *settings)
{
    WNDCLASSEXW wc;
    HWND hwnd;
    MSG message;
    RECT work;
    wchar_t exe_dir[CD_PATH_CHARS];
    int width = 1280;
    int height = 800;

    memset(&g, 0, sizeof g);
    g.instance = instance;
    g.selected = -1;
    ui_image_init(&g.cover);
    if (settings != NULL) {
        g.settings = *settings;
    } else {
        shell_settings_defaults(&g.settings);
    }
    g.dark = g.settings.dark_mode;
    i18n_set_language(i18n_language_from_settings(g.settings.language));
    cd_path_exe_dir(exe_dir, sizeof exe_dir / sizeof exe_dir[0]);
    if (!collection_build_tree(&g.collection, exe_dir)) {
        return 1;
    }

    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = shell_proc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP));
    if (wc.hIcon == NULL) {
        wc.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    }
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = SHELL_CLASS;
    if (RegisterClassExW(&wc) == 0) {
        collection_tree_free(&g.collection);
        return 1;
    }

    (void)SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    if (work.right - work.left > 0 && width > work.right - work.left) {
        width = work.right - work.left;
    }
    if (work.bottom - work.top > 0 && height > work.bottom - work.top) {
        height = work.bottom - work.top;
    }
    hwnd = CreateWindowExW(
        0, SHELL_CLASS, g.settings.window_title,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, CW_USEDEFAULT,
        CW_USEDEFAULT, width, height, NULL, NULL, instance, NULL);
    if (hwnd == NULL) {
        collection_tree_free(&g.collection);
        return 1;
    }
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    SetTimer(hwnd, IDT_MUSIC, 1000, NULL);
    (void)PostMessageW(hwnd, WM_APP_SCAN, 0, 0);

    while (GetMessageW(&message, NULL, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    media_music_close();
    return (int)message.wParam;
}
