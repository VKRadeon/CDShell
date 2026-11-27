/*
 * media.c - splash window (GDI+) and background music through MCI.
 */

#include "media.h"
#include "ui_image.h"
#include "path_util.h"

#include <mmsystem.h>

#define SPLASH_CLASS L"CDShellSplashWnd"
#define MUSIC_ALIAS L"cdshell_bgmusic"

static ULONG_PTR g_gdiplus_token = 0;
static bool g_gdiplus_started = false;

static UiImage g_splash_image;
static bool g_splash_image_loaded = false;

static wchar_t g_music_path[CD_PATH_CHARS];
static bool g_music_opened = false;
static bool g_music_playing = false;

static LRESULT CALLBACK media_splash_proc(HWND hwnd, UINT message,
                                          WPARAM wparam, LPARAM lparam)
{
    UiImage *image =
        (UiImage *)(LONG_PTR)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (message) {
    case WM_PAINT:
        {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc;

            GetClientRect(hwnd, &rc);
            FillRect(dc, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH));
            if (image != NULL && image->image != NULL) {
                ui_image_draw(dc, image, 0, 0, rc.right, rc.bottom);
            }
            EndPaint(hwnd, &ps);
        }
        return 0;
    case WM_LBUTTONDOWN:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

/* Splash picture of the CD; also the fallback cover of the main window. */
bool media_splash_path(const wchar_t *exe_dir, const wchar_t *exe_name,
                       wchar_t *path, size_t cap)
{
    wchar_t stem[CD_NAME_CHARS];
    wchar_t leaf[CD_NAME_CHARS + 16];
    const wchar_t *names[2];

    cd_path_stem(exe_name != NULL ? exe_name : L"autorun", stem,
                 sizeof stem / sizeof stem[0]);
    if (stem[0] != L'\0' &&
        swprintf(leaf, sizeof leaf / sizeof leaf[0], L"%ls.png", stem) > 0) {
        names[0] = leaf;
        names[1] = NULL;
        if (cd_find_file(path, cap, exe_dir, names)) {
            return true;
        }
    }
    names[0] = L"Autorun.png";
    names[1] = NULL;
    if (cd_find_file(path, cap, exe_dir, names)) {
        return true;
    }
    if (stem[0] != L'\0' &&
        swprintf(leaf, sizeof leaf / sizeof leaf[0], L"%ls.jpg", stem) > 0) {
        names[0] = leaf;
        names[1] = NULL;
        if (cd_find_file(path, cap, exe_dir, names)) {
            return true;
        }
    }
    names[0] = L"Autorun.jpg";
    return cd_find_file(path, cap, exe_dir, names);
}

bool media_init(HINSTANCE instance)
{
    GdiplusStartupInput input;
    GpStatus status;

    (void)instance;
    memset(&input, 0, sizeof input);
    input.GdiplusVersion = 1;
    status = GdiplusStartup(&g_gdiplus_token, &input, NULL);
    g_gdiplus_started = status == Ok;
    return g_gdiplus_started;
}

void media_shutdown(void)
{
    media_music_close();
    if (g_splash_image_loaded) {
        ui_image_free(&g_splash_image);
        g_splash_image_loaded = false;
    }
    if (g_gdiplus_started) {
        GdiplusShutdown(g_gdiplus_token);
        g_gdiplus_started = false;
        g_gdiplus_token = 0;
    }
}

bool media_splash_show(HINSTANCE instance, const wchar_t *exe_dir,
                       const wchar_t *exe_name, int duration_ms)
{
    wchar_t path[CD_PATH_CHARS];
    WNDCLASSEXW wc;
    HWND hwnd;
    int screen_w;
    int screen_h;
    int width;
    int height;
    int x;
    int y;
    double scale;
    ULONGLONG start;
    bool quit = false;

    if (!g_gdiplus_started || exe_dir == NULL ||
        !media_splash_path(exe_dir, exe_name, path,
                           sizeof path / sizeof path[0])) {
        return false;
    }
    ui_image_init(&g_splash_image);
    if (!ui_image_load(&g_splash_image, path)) {
        return false;
    }
    g_splash_image_loaded = true;

    screen_w = GetSystemMetrics(SM_CXSCREEN);
    screen_h = GetSystemMetrics(SM_CYSCREEN);
    if (screen_w <= 0 || screen_h <= 0) {
        ui_image_free(&g_splash_image);
        g_splash_image_loaded = false;
        return false;
    }
    width = (int)g_splash_image.width;
    height = (int)g_splash_image.height;
    scale = 1.0;
    if (width > screen_w * 4 / 5) {
        scale = (double)(screen_w * 4 / 5) / (double)width;
    }
    if (height > screen_h * 4 / 5) {
        double vertical = (double)(screen_h * 4 / 5) / (double)height;

        if (vertical < scale) {
            scale = vertical;
        }
    }
    if (scale < 1.0) {
        width = (int)((double)width * scale);
        height = (int)((double)height * scale);
    }
    if (width < 1) {
        width = 1;
    }
    if (height < 1) {
        height = 1;
    }
    x = (screen_w - width) / 2;
    y = (screen_h - height) / 2;

    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = media_splash_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = SPLASH_CLASS;
    if (RegisterClassExW(&wc) == 0 &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        ui_image_free(&g_splash_image);
        g_splash_image_loaded = false;
        return false;
    }

    hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, SPLASH_CLASS,
                           L"", WS_POPUP, x, y, width, height, NULL, NULL,
                           instance, NULL);
    if (hwnd == NULL) {
        ui_image_free(&g_splash_image);
        g_splash_image_loaded = false;
        return false;
    }
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)&g_splash_image);
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd);

    start = GetTickCount64();
    while (!quit && IsWindow(hwnd) &&
           GetTickCount64() - start < (ULONGLONG)duration_ms) {
        MSG msg;

        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                PostQuitMessage((int)msg.wParam);
                quit = true;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!quit && IsWindow(hwnd)) {
            Sleep(10);
        }
    }
    if (IsWindow(hwnd)) {
        DestroyWindow(hwnd);
    }
    ui_image_free(&g_splash_image);
    g_splash_image_loaded = false;
    return true;
}

static bool media_mci(const wchar_t *command, wchar_t *reply, UINT reply_cap)
{
    return mciSendStringW(command, reply, reply_cap, NULL) == 0;
}

static bool media_music_try_open(void)
{
    wchar_t command[1024];
    wchar_t reply[64];
    const wchar_t *type = NULL;

    if (g_music_path[0] == L'\0') {
        return false;
    }
    reply[0] = L'\0';
    if (swprintf(command, sizeof command / sizeof command[0],
                 L"open \"%ls\" alias %ls", g_music_path, MUSIC_ALIAS) <= 0) {
        return false;
    }
    if (!media_mci(command, reply, sizeof reply / sizeof reply[0])) {
        if (cd_ends_with_i(g_music_path, L".wav")) {
            type = L"waveaudio";
        } else {
            type = L"mpegvideo";
        }
        if (swprintf(command, sizeof command / sizeof command[0],
                     L"open \"%ls\" type %ls alias %ls", g_music_path, type,
                     MUSIC_ALIAS) <= 0 ||
            !media_mci(command, reply, sizeof reply / sizeof reply[0])) {
            g_music_opened = false;
            return false;
        }
    }
    g_music_opened = true;
    return true;
}

static bool media_music_start(void)
{
    wchar_t command[256];
    wchar_t reply[64];

    if (!g_music_opened) {
        return false;
    }
    reply[0] = L'\0';
    if (swprintf(command, sizeof command / sizeof command[0],
                 L"seek %ls to start", MUSIC_ALIAS) > 0) {
        (void)media_mci(command, reply, sizeof reply / sizeof reply[0]);
    }
    if (swprintf(command, sizeof command / sizeof command[0],
                 L"play %ls", MUSIC_ALIAS) <= 0 ||
        !media_mci(command, reply, sizeof reply / sizeof reply[0])) {
        g_music_playing = false;
        return false;
    }
    g_music_playing = true;
    return true;
}

bool media_music_open(const wchar_t *exe_dir, bool autoplay)
{
    const wchar_t *names[3];
    wchar_t path[CD_PATH_CHARS];

    media_music_close();
    if (exe_dir == NULL) {
        return false;
    }
    names[0] = L"Autorun.mp3";
    names[1] = L"Autorun.wav";
    names[2] = NULL;
    if (!cd_find_file(path, sizeof path / sizeof path[0], exe_dir, names)) {
        return false;
    }
    cd_string_copy(g_music_path,
                   sizeof g_music_path / sizeof g_music_path[0], path);
    if (!media_music_try_open()) {
        return false;
    }
    if (autoplay) {
        (void)media_music_start();
    }
    return true;
}

void media_music_close(void)
{
    wchar_t command[128];
    wchar_t reply[64];

    if (g_music_opened) {
        reply[0] = L'\0';
        if (swprintf(command, sizeof command / sizeof command[0],
                     L"close %ls", MUSIC_ALIAS) > 0) {
            (void)media_mci(command, reply, sizeof reply / sizeof reply[0]);
        }
    }
    g_music_opened = false;
    g_music_playing = false;
    g_music_path[0] = L'\0';
}

bool media_music_available(void)
{
    return g_music_path[0] != L'\0';
}

bool media_music_is_playing(void)
{
    return g_music_playing;
}

bool media_music_toggle(void)
{
    wchar_t command[256];
    wchar_t reply[64];
    wchar_t mode[32];

    if (!g_music_opened && !media_music_try_open()) {
        return false;
    }
    if (g_music_playing) {
        reply[0] = L'\0';
        if (swprintf(command, sizeof command / sizeof command[0],
                     L"pause %ls", MUSIC_ALIAS) > 0 &&
            media_mci(command, reply, sizeof reply / sizeof reply[0])) {
            g_music_playing = false;
            return true;
        }
        return false;
    }
    mode[0] = L'\0';
    reply[0] = L'\0';
    if (swprintf(command, sizeof command / sizeof command[0],
                 L"status %ls mode", MUSIC_ALIAS) > 0 &&
        media_mci(command, mode, sizeof mode / sizeof mode[0]) &&
        _wcsicmp(mode, L"paused") == 0) {
        if (swprintf(command, sizeof command / sizeof command[0],
                     L"resume %ls", MUSIC_ALIAS) > 0 &&
            media_mci(command, reply, sizeof reply / sizeof reply[0])) {
            g_music_playing = true;
            return true;
        }
        return false;
    }
    return media_music_start();
}

void media_music_service(void)
{
    wchar_t command[256];
    wchar_t mode[32];

    if (!g_music_opened || !g_music_playing) {
        return;
    }
    mode[0] = L'\0';
    if (swprintf(command, sizeof command / sizeof command[0],
                 L"status %ls mode", MUSIC_ALIAS) <= 0 ||
        !media_mci(command, mode, sizeof mode / sizeof mode[0])) {
        return;
    }
    if (_wcsicmp(mode, L"stopped") == 0) {
        (void)media_music_start();
    }
}

const wchar_t *media_music_path(void)
{
    return g_music_path;
}
