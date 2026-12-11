/*
 * tc_win_util.c - Windows 版の共通の小道具
 */
#include "tc_win_util.h"
#include "tc_utf8.h"

#include <commctrl.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int g_dpi = 96;

int tw_px(int v)
{
    return MulDiv(v, g_dpi, 96);
}

wchar_t *tw_u2w(const char *s)
{
    int n;
    wchar_t *w;

    if (s == NULL) {
        s = "";
    }
    n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) {
        return NULL;
    }
    w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (w != NULL) {
        MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    }
    return w;
}

char *tw_w2u(const wchar_t *s, int len)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, s, len, NULL, 0, NULL, NULL);
    char *u;

    if (n < 0) {
        return NULL;
    }
    u = (char *)malloc((size_t)n + 1);
    if (u == NULL) {
        return NULL;
    }
    WideCharToMultiByte(CP_UTF8, 0, s, len, u, n, NULL, NULL);
    u[n] = '\0';   /* len を指定したときは NUL が付かないため */
    return u;
}

wchar_t *tw_cps2w(const uint32_t *cps, size_t n, int *out_len)
{
    wchar_t *w = (wchar_t *)malloc((n * 2 + 1) * sizeof(wchar_t));
    size_t i;
    int k = 0;

    if (w == NULL) {
        *out_len = 0;
        return NULL;
    }
    for (i = 0; i < n; i++) {
        uint32_t c = cps[i];
        if (c >= 0x10000 && c <= 0x10FFFF) {
            c -= 0x10000;
            w[k++] = (wchar_t)(0xD800 + (c >> 10));
            w[k++] = (wchar_t)(0xDC00 + (c & 0x3FF));
        } else {
            w[k++] = (wchar_t)c;
        }
    }
    w[k] = 0;
    *out_len = k;
    return w;
}

void tw_set_text(HWND h, const char *utf8)
{
    wchar_t *w = tw_u2w(utf8);
    SetWindowTextW(h, w != NULL ? w : L"");
    free(w);
}

static int CALLBACK font_found(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM lp)
{
    (void)lf;
    (void)tm;
    (void)type;
    *(int *)lp = 1;
    return 0;
}

static int font_exists(const wchar_t *face)
{
    LOGFONTW lf;
    HDC dc = GetDC(NULL);
    int found = 0;

    memset(&lf, 0, sizeof(lf));
    lf.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(lf.lfFaceName, face, LF_FACESIZE);
    EnumFontFamiliesExW(dc, &lf, font_found, (LPARAM)&found, 0);
    ReleaseDC(NULL, dc);
    return found;
}

HFONT tw_font(const wchar_t *const *faces, int px, int bold)
{
    const wchar_t *face = NULL;
    int i;

    for (i = 0; faces[i] != NULL; i++) {
        face = faces[i];
        if (font_exists(face)) {
            break;
        }
    }
    return CreateFontW(-tw_px(px), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, face != NULL ? face : L"MS UI Gothic");
}

uint64_t tw_now_ms(void)
{
    static LARGE_INTEGER freq;
    LARGE_INTEGER c;

    if (freq.QuadPart == 0) {
        QueryPerformanceFrequency(&freq);
    }
    QueryPerformanceCounter(&c);
    return (uint64_t)((double)c.QuadPart * 1000.0 / (double)freq.QuadPart);
}

static FILE *g_log;

void tw_log_open(const wchar_t *dir)
{
    wchar_t path[MAX_PATH + 32];

    swprintf(path, sizeof(path) / sizeof(path[0]), L"%ls\\debug.txt", dir);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) {
        return;
    }
    swprintf(path, sizeof(path) / sizeof(path[0]), L"%ls\\debug.log", dir);
    g_log = _wfopen(path, L"ab");
    tw_log("---- 起動 ----");
}

void tw_log(const char *fmt, ...)
{
    va_list ap;

    if (g_log == NULL) {
        return;
    }
    fprintf(g_log, "%10llu ", (unsigned long long)tw_now_ms());
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

/* ---- 補助ウィンドウの部品 ---- */

HWND tw_tool_window(HINSTANCE inst, const wchar_t *cls, WNDPROC proc, HWND owner,
                    const char *title, int cw, int ch)
{
    WNDCLASSEXW wc;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT r;
    wchar_t *wt;
    HWND w;

    if (!GetClassInfoExW(inst, cls, &wc)) {
        memset(&wc, 0, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = proc;
        wc.hInstance = inst;
        wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
        wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = cls;
        RegisterClassExW(&wc);
    }
    SetRect(&r, 0, 0, tw_px(cw), tw_px(ch));
    AdjustWindowRectEx(&r, style, FALSE, 0);
    wt = tw_u2w(title);
    w = CreateWindowExW(0, cls, wt != NULL ? wt : L"", style, CW_USEDEFAULT, CW_USEDEFAULT,
                        r.right - r.left, r.bottom - r.top, owner, NULL, inst, NULL);
    free(wt);
    return w;
}

HWND tw_child(HWND parent, const wchar_t *cls, const char *text, DWORD style, int id,
              HFONT font, int x, int y, int w, int h)
{
    wchar_t *wt = tw_u2w(text != NULL ? text : "");
    DWORD ex = (wcscmp(cls, L"EDIT") == 0) ? WS_EX_CLIENTEDGE : 0;
    HWND c = CreateWindowExW(ex, cls, wt != NULL ? wt : L"", WS_CHILD | WS_VISIBLE | style,
                             tw_px(x), tw_px(y), tw_px(w), tw_px(h), parent, (HMENU)(INT_PTR)id,
                             (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE), NULL);
    free(wt);
    if (font != NULL) {
        SendMessageW(c, WM_SETFONT, (WPARAM)font, FALSE);
    }
    return c;
}

HWND tw_list(HWND parent, HFONT font, int x, int y, int w, int h,
             const char *const *titles, const int *widths, const int *right, int n)
{
    HWND lv = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_NOSORTHEADER |
                              LVS_SHOWSELALWAYS,
                              tw_px(x), tw_px(y), tw_px(w), tw_px(h), parent, NULL,
                              (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE), NULL);
    int i;

    SendMessageW(lv, LVM_SETEXTENDEDLISTVIEWSTYLE, 0,
                 LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_LABELTIP | LVS_EX_DOUBLEBUFFER);
    if (font != NULL) {
        SendMessageW(lv, WM_SETFONT, (WPARAM)font, FALSE);
    }
    for (i = 0; i < n; i++) {
        LVCOLUMNW col;
        wchar_t *t = tw_u2w(titles[i]);
        memset(&col, 0, sizeof(col));
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        col.fmt = (right != NULL && right[i] && i > 0) ? LVCFMT_RIGHT : LVCFMT_LEFT;
        col.cx = tw_px(widths[i]);
        col.pszText = t;
        SendMessageW(lv, LVM_INSERTCOLUMNW, (WPARAM)i, (LPARAM)&col);
        free(t);
    }
    return lv;
}

void tw_list_set(HWND list, int row, int col, const char *utf8)
{
    LVITEMW it;
    wchar_t *t = tw_u2w(utf8 != NULL ? utf8 : "");

    memset(&it, 0, sizeof(it));
    it.mask = LVIF_TEXT;
    it.iItem = row;
    it.iSubItem = col;
    it.pszText = (t != NULL) ? t : (wchar_t *)L"";
    if (col == 0) {
        SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&it);
    } else {
        SendMessageW(list, LVM_SETITEMTEXTW, (WPARAM)row, (LPARAM)&it);
    }
    free(t);
}

char *tw_get_text(HWND h)
{
    int n = GetWindowTextLengthW(h);
    wchar_t *w = (wchar_t *)malloc(((size_t)n + 1) * sizeof(wchar_t));
    char *u;
    if (w == NULL) {
        return NULL;
    }
    GetWindowTextW(h, w, n + 1);
    u = tw_w2u(w, -1);
    free(w);
    return u;
}

void tw_center_on(HWND w, HWND owner)
{
    RECT wr, orc, work;
    int x, y;

    GetWindowRect(w, &wr);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    if (owner != NULL && IsWindowVisible(owner) && !IsIconic(owner)) {
        GetWindowRect(owner, &orc);
    } else {
        orc = work;
    }
    x = orc.left + ((orc.right - orc.left) - (wr.right - wr.left)) / 2;
    y = orc.top + ((orc.bottom - orc.top) - (wr.bottom - wr.top)) / 2;
    /* 画面からはみ出さないようにする */
    if (x + (wr.right - wr.left) > work.right) {
        x = work.right - (wr.right - wr.left);
    }
    if (y + (wr.bottom - wr.top) > work.bottom) {
        y = work.bottom - (wr.bottom - wr.top);
    }
    if (x < work.left) {
        x = work.left;
    }
    if (y < work.top) {
        y = work.top;
    }
    SetWindowPos(w, NULL, x, y, 0, 0, SWP_NOZORDER | SWP_NOSIZE);
}
