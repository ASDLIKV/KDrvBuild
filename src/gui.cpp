#include "gui.h"

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

const wchar_t* GUI_PH_SCAN  = L"\u6B63\u5728\u626B\u63CF\u53EF\u7528\u6027";
const wchar_t* GUI_PH_RUN   = L"\u6B63\u5728\u8FD0\u884C";
const wchar_t* GUI_PH_IDLE  = L"\u7B49\u5F85 .ksrc \u66F4\u6539";
const wchar_t* GUI_MSG_DONE = L"\u8FD0\u884C\u5B8C\u6BD5";

static HWND   g_hwnd = 0;
static bool   g_closed = false;
static wchar_t g_phase[128] = L"";
static char   g_note[256] = "";
static int    g_pct = 0;

static void CopyNarrow(char* dst, const char* src, size_t cap)
{
    size_t i = 0;
    for (; src && src[i] && i + 1 < cap; ++i) dst[i] = src[i];
    dst[i] = 0;
}
static void CopyWide(wchar_t* dst, const wchar_t* src, size_t cap)
{
    size_t i = 0;
    for (; src && src[i] && i + 1 < cap; ++i) dst[i] = src[i];
    dst[i] = 0;
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        HFONT old = (HFONT)SelectObject(dc, (HFONT)GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(0, 0, 0));
        RECT r1 = { 20, 16, rc.right - 20, 46 };
        DrawTextW(dc, g_phase, -1, &r1, DT_LEFT | DT_SINGLELINE);
        RECT r2 = { 20, 48, rc.right - 20, 72 };
        SetTextColor(dc, RGB(90, 90, 90));
        DrawTextA(dc, g_note, -1, &r2, DT_LEFT | DT_SINGLELINE);
        RECT bar = { 20, 82, rc.right - 20, 112 };
        HBRUSH bg = CreateSolidBrush(RGB(236, 236, 236));
        FillRect(dc, &bar, bg);
        DeleteObject(bg);
        int fw = (bar.right - bar.left) * g_pct / 100;
        if (fw > 0) {
            RECT fill = { bar.left, bar.top, bar.left + fw, bar.bottom };
            HBRUSH bl = CreateSolidBrush(RGB(0, 120, 215));
            FillRect(dc, &fill, bl);
            DeleteObject(bl);
        }
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(150, 150, 150));
        HPEN op = (HPEN)SelectObject(dc, pen);
        HBRUSH ob = (HBRUSH)SelectObject(dc, (HBRUSH)GetStockObject(NULL_BRUSH));
        Rectangle(dc, bar.left, bar.top, bar.right, bar.bottom);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(pen);
        char pctxt[32];
        sprintf(pctxt, "%d%%", g_pct);
        RECT r3 = { 20, 120, rc.right - 20, 146 };
        SetTextColor(dc, RGB(0, 0, 0));
        DrawTextA(dc, pctxt, -1, &r3, DT_RIGHT | DT_SINGLELINE);
        SelectObject(dc, old);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_CLOSE:
        g_closed = true;
        DestroyWindow(h);
        return 0;
    default:
        return DefWindowProcW(h, m, w, l);
    }
}

bool GuiShow()
{
    WNDCLASSW wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(0);
    wc.lpszClassName = L"KDrvGuiWindow";
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    // IDC_ARROW expands via MAKEINTRESOURCE (LPSTR) unless UNICODE is defined,
    // but LoadCursorW takes LPCWSTR -> C2664. Use the wide resource macro.
    wc.hCursor = LoadCursorW(0, MAKEINTRESOURCEW(32512));
    if (!RegisterClassW(&wc)) return false;
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int w = 520, h = 190;
    g_hwnd = CreateWindowExW(0, L"KDrvGuiWindow", L"KDrvBuild",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        (sw - w) / 2, (sh - h) / 2, w, h, 0, 0, GetModuleHandleW(0), 0);
    if (!g_hwnd) return false;
    InvalidateRect(g_hwnd, 0, TRUE);
    GuiPump(60);
    return true;
}

bool GuiAlive() { return !g_closed; }

void GuiPump(int ms)
{
    MSG msg;
    DWORD end = GetTickCount() + (DWORD)ms;
    for (;;) {
        while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        DWORD now = GetTickCount();
        if ((int)(end - now) <= 0) break;
        Sleep(25);
    }
}

void GuiPhase(const wchar_t* title)
{
    CopyWide(g_phase, title, 128);
    if (g_hwnd) InvalidateRect(g_hwnd, 0, TRUE);
    GuiPump(40);
}

void GuiNote(const char* ascii)
{
    CopyNarrow(g_note, ascii, 256);
    if (g_hwnd) InvalidateRect(g_hwnd, 0, TRUE);
    GuiPump(40);
}

void GuiStep(int pct, int delayMs)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    g_pct = pct;
    if (g_hwnd) InvalidateRect(g_hwnd, 0, TRUE);
    GuiPump(delayMs);
}

void GuiAlert(const wchar_t* msg, bool error)
{
    GuiPump(30);
    MessageBoxW(g_hwnd, msg, L"KDrvBuild",
        MB_OK | (error ? MB_ICONERROR : MB_ICONINFORMATION) | MB_TOPMOST);
}

void GuiAlertA(const char* msg, bool error)
{
    GuiPump(30);
    MessageBoxA(g_hwnd, msg, "KDrvBuild",
        MB_OK | (error ? MB_ICONERROR : MB_ICONINFORMATION) | MB_TOPMOST);
}

void GuiFatalA(const char* msg)
{
    // No parent window: GuiShow() may have failed. MB_TOPMOST keeps it visible
    // even if a console window is closing underneath us.
    MessageBoxA(0, msg, "KDrvBuild", MB_OK | MB_ICONERROR | MB_TOPMOST);
}

void GuiFinish()
{
    if (g_hwnd) { DestroyWindow(g_hwnd); g_hwnd = 0; }
}

#endif
