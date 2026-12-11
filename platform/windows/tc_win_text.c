/*
 * tc_win_text.c - 色や書体の混ざった文字の折り返し表示と、練習用の入力欄
 */
#include "tc_win_text.h"

#include <imm.h>
#include <stdlib.h>
#include <string.h>

/* ---- 折り返し表示 ---- */

static int is_high(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
static int is_low(wchar_t c)  { return c >= 0xDC00 && c <= 0xDFFF; }

/* 日本語など、文字の間で折り返してよい文字 */
static int is_wide(wchar_t c)
{
    return c >= 0x2E80;
}

/* 1行を描く（書式の同じ文字をまとめて描く） */
static void draw_line(HDC dc, const wchar_t *s, const unsigned char *sty, const int *w,
                      int ls, int le, const tw_style *st, const int *asc, int line_asc, int line_h,
                      int x, int y)
{
    int i = ls;

    while (i < le) {
        int k = sty[i], j = i, rw = 0;
        const tw_style *t = &st[k];
        while (j < le && sty[j] == k) {
            rw += w[j];
            j++;
        }
        if (t->has_bg) {
            RECT r;
            HBRUSH b = CreateSolidBrush(t->bg);
            SetRect(&r, x, y, x + rw, y + line_h);
            FillRect(dc, &r, b);
            DeleteObject(b);
        }
        SelectObject(dc, t->font);
        SetTextColor(dc, t->color);
        SetBkMode(dc, TRANSPARENT);
        /* 測った幅どおりに1文字ずつ置く（測定と描画のずれをなくす） */
        ExtTextOutW(dc, x, y + line_asc - asc[k], 0, NULL, s + i, (UINT)(j - i), w + i);
        if (t->underline) {
            HPEN pen = CreatePen(PS_SOLID, tw_px(1) > 0 ? tw_px(1) : 1, t->color);
            HGDIOBJ old = SelectObject(dc, pen);
            MoveToEx(dc, x, y + line_asc + tw_px(2), NULL);
            LineTo(dc, x + rw, y + line_asc + tw_px(2));
            SelectObject(dc, old);
            DeleteObject(pen);
        }
        x += rw;
        i = j;
    }
}

int tw_flow(HDC dc, const wchar_t *s, const unsigned char *sty, int len,
            const tw_style *st, int nst, int x, int y, int width, int draw,
            POINT *end, int *end_h)
{
    int asc[TW_MAX_STYLES], des[TW_MAX_STYLES];
    int *w;
    int i, ls, lastbrk, cx, top = y;
    HGDIOBJ oldfont;

    if (nst > TW_MAX_STYLES) {
        nst = TW_MAX_STYLES;
    }
    oldfont = SelectObject(dc, st[0].font);
    for (i = 0; i < nst; i++) {
        TEXTMETRICW tm;
        SelectObject(dc, st[i].font);
        GetTextMetricsW(dc, &tm);
        asc[i] = tm.tmAscent;
        des[i] = tm.tmDescent;
    }
    if (len <= 0) {
        if (end != NULL) {
            end->x = x;
            end->y = y;
        }
        if (end_h != NULL) {
            *end_h = asc[0] + des[0];
        }
        SelectObject(dc, oldfont);
        return asc[0] + des[0];
    }

    /* 1文字ずつ幅を測る（サロゲートペアは2つ目を幅0にする） */
    w = (int *)calloc((size_t)len, sizeof(int));
    if (w == NULL) {
        SelectObject(dc, oldfont);
        return 0;
    }
    for (i = 0; i < len; i++) {
        int n = (is_high(s[i]) && i + 1 < len && is_low(s[i + 1])) ? 2 : 1;
        SIZE sz;
        if (s[i] == L'\n') {
            w[i] = 0;
            continue;
        }
        SelectObject(dc, st[sty[i] < nst ? sty[i] : 0].font);
        GetTextExtentPoint32W(dc, s + i, n, &sz);
        w[i] = sz.cx;
        if (n == 2) {
            w[i + 1] = 0;
            i++;
        }
    }

    /* 折り返しながら1行ずつ処理する */
    ls = 0;
    lastbrk = -1;
    cx = 0;
    i = 0;
    for (;;) {
        int le = -1, next = 0;

        if (i >= len) {
            le = len;
            next = len;
        } else if (s[i] == L'\n') {
            le = i;
            next = i + 1;
        } else if (cx + w[i] > width && i > ls) {
            le = (lastbrk > ls) ? lastbrk : i;
            next = le;
        }
        if (le >= 0) {
            /* この行の高さ（行内の書式で最も大きいもの） */
            int la = 0, ld = 0, k, lw = 0;
            for (k = ls; k < le; k++) {
                int t = sty[k] < nst ? sty[k] : 0;
                if (asc[t] > la) la = asc[t];
                if (des[t] > ld) ld = des[t];
                lw += w[k];
            }
            if (la == 0) {
                int t = (le < len && sty[le] < nst) ? sty[le] : 0;
                la = asc[t];
                ld = des[t];
            }
            if (draw) {
                draw_line(dc, s, sty, w, ls, le, st, asc, la, la + ld, x, y);
            }
            if (next >= len && (le == len)) {
                if (end != NULL) {
                    end->x = x + lw;
                    end->y = y;
                }
                if (end_h != NULL) {
                    *end_h = la + ld;
                }
                y += la + ld;
                break;
            }
            y += la + ld;
            ls = next;
            lastbrk = -1;
            cx = 0;
            for (k = ls; k < i; k++) {
                cx += w[k];
            }
            if (next == len) {
                /* 最後が改行で終わった: 空の行を1つ数える */
                if (end != NULL) {
                    end->x = x;
                    end->y = y;
                }
                if (end_h != NULL) {
                    *end_h = la + ld;
                }
                y += la + ld;
                break;
            }
            if (i < len && s[i] == L'\n') {
                i++;
            }
            continue;
        }
        cx += w[i];
        /* この文字の後ろで折り返せるか */
        if (s[i] == L' ' || is_wide(s[i]) || (i + 1 < len && is_wide(s[i + 1]))) {
            lastbrk = i + 1;
        }
        i++;
    }
    free(w);
    SelectObject(dc, oldfont);
    return y - top;
}

/* ---- 表示欄と入力欄 ---- */

typedef struct {
    wchar_t      *s;
    unsigned char *sty;
    int           len;
    tw_style      st[TW_MAX_STYLES];
    int           nst;
    int           is_input;
    /* 入力欄だけで使う */
    tw_input_cb   cb;
    int           enabled;
    wchar_t       high;        /* サロゲートペアの1つ目（2つ目を待っている） */
    POINT         caret;       /* 文字の後ろの位置 */
    int           caret_h;
    int           has_caret;
} tw_data;

static tw_data *get_data(HWND h)
{
    return (tw_data *)GetWindowLongPtrW(h, GWLP_USERDATA);
}

void tw_text_set(HWND h, const wchar_t *s, const unsigned char *sty, int len,
                 const tw_style *st, int nst)
{
    tw_data *d = get_data(h);
    if (d == NULL) {
        return;
    }
    free(d->s);
    free(d->sty);
    d->s = (wchar_t *)malloc(((size_t)len + 1) * sizeof(wchar_t));
    d->sty = (unsigned char *)malloc((size_t)len + 1);
    if (d->s == NULL || d->sty == NULL) {
        d->len = 0;
    } else {
        memcpy(d->s, s, (size_t)len * sizeof(wchar_t));
        memcpy(d->sty, sty, (size_t)len);
        d->len = len;
    }
    if (nst > TW_MAX_STYLES) {
        nst = TW_MAX_STYLES;
    }
    memcpy(d->st, st, (size_t)nst * sizeof(tw_style));
    d->nst = nst;
    InvalidateRect(h, NULL, FALSE);
}

void tw_input_set_callbacks(HWND h, const tw_input_cb *cb)
{
    tw_data *d = get_data(h);
    if (d != NULL) {
        d->cb = *cb;
    }
}

void tw_input_set_enabled(HWND h, int on)
{
    tw_data *d = get_data(h);
    if (d != NULL) {
        d->enabled = on;
        d->high = 0;
        InvalidateRect(h, NULL, FALSE);
    }
}

#define INPUT_PAD 6

/* 入力欄のカーソルと、日本語入力の変換中の文字の位置を合わせる */
static void update_caret(HWND h, tw_data *d)
{
    HIMC imc;

    if (!d->has_caret) {
        return;
    }
    SetCaretPos(d->caret.x, d->caret.y);
    imc = ImmGetContext(h);
    if (imc != NULL) {
        COMPOSITIONFORM cf;
        LOGFONTW lf;
        cf.dwStyle = CFS_POINT;
        cf.ptCurrentPos = d->caret;
        SetRectEmpty(&cf.rcArea);
        ImmSetCompositionWindow(imc, &cf);
        if (d->nst > 0 && GetObjectW(d->st[0].font, sizeof(lf), &lf) != 0) {
            ImmSetCompositionFontW(imc, &lf);
        }
        ImmReleaseContext(h, imc);
    }
}

static void paint(HWND h, tw_data *d)
{
    PAINTSTRUCT ps;
    RECT rc;
    HDC dc = BeginPaint(h, &ps);
    HDC mem;
    HBITMAP bmp;
    HGDIOBJ oldbmp;

    GetClientRect(h, &rc);
    mem = CreateCompatibleDC(dc);
    bmp = CreateCompatibleBitmap(dc, rc.right > 0 ? rc.right : 1, rc.bottom > 0 ? rc.bottom : 1);
    oldbmp = SelectObject(mem, bmp);

    if (d->is_input) {
        int pad = tw_px(INPUT_PAD), inner_h = rc.bottom - pad * 2, height, oy = 0;
        HBRUSH frame = CreateSolidBrush(RGB(122, 122, 122));
        FillRect(mem, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH));
        FrameRect(mem, &rc, frame);
        DeleteObject(frame);
        if (d->nst > 0) {
            POINT end;
            int eh;
            height = tw_flow(mem, d->s, d->sty, d->len, d->st, d->nst, pad, pad,
                             rc.right - pad * 2, 0, &end, &eh);
            /* はみ出すときは最後の行が見えるようにずらす */
            if (height > inner_h) {
                oy = inner_h - height;
            }
            IntersectClipRect(mem, 1, 1, rc.right - 1, rc.bottom - 1);
            tw_flow(mem, d->s, d->sty, d->len, d->st, d->nst, pad, pad + oy,
                    rc.right - pad * 2, 1, &end, &eh);
            d->caret.x = end.x;
            d->caret.y = end.y;
            d->caret_h = eh;
        }
    } else {
        FillRect(mem, &rc, GetSysColorBrush(COLOR_BTNFACE));
        if (d->nst > 0) {
            tw_flow(mem, d->s, d->sty, d->len, d->st, d->nst, 0, 0, rc.right, 1, NULL, NULL);
        }
    }
    BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldbmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(h, &ps);

    if (d->is_input && d->has_caret) {
        update_caret(h, d);
    }
}

static void make_caret(HWND h, tw_data *d)
{
    int ch = d->caret_h > 0 ? d->caret_h : tw_px(20);
    CreateCaret(h, NULL, tw_px(2) > 1 ? tw_px(2) : 2, ch);
    d->has_caret = 1;
    update_caret(h, d);
    ShowCaret(h);
}

/* 確定した文字列を渡す */
static void commit(tw_data *d, const wchar_t *s, int len)
{
    if (d->enabled && d->cb.commit != NULL && len > 0) {
        d->cb.commit(d->cb.ctx, s, len);
    }
}

static LRESULT CALLBACK text_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    tw_data *d = get_data(h);

    switch (msg) {
    case WM_NCCREATE: {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
        tw_data *nd = (tw_data *)calloc(1, sizeof(tw_data));
        if (nd == NULL) {
            return FALSE;
        }
        nd->is_input = (cs->lpCreateParams != NULL);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)nd);
        break;
    }
    case WM_NCDESTROY:
        if (d != NULL) {
            free(d->s);
            free(d->sty);
            free(d);
            SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        }
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        if (d != NULL) {
            paint(h, d);
            return 0;
        }
        break;
    case WM_SIZE:
        InvalidateRect(h, NULL, FALSE);
        break;
    }

    if (d == NULL || !d->is_input) {
        return DefWindowProcW(h, msg, wp, lp);
    }

    /* ここから入力欄だけの処理 */
    switch (msg) {
    case WM_LBUTTONDOWN:
        SetFocus(h);
        return 0;
    case WM_SETFOCUS:
        make_caret(h, d);
        return 0;
    case WM_KILLFOCUS:
        if (d->has_caret) {
            DestroyCaret();
            d->has_caret = 0;
        }
        return 0;
    case WM_GETDLGCODE:
        return DLGC_WANTCHARS | DLGC_WANTALLKEYS;
    case WM_CHAR: {
        wchar_t c = (wchar_t)wp;
        tw_log("WM_CHAR %04X", (unsigned)c);
        if (c == 0x08) {
            d->high = 0;
            if (d->enabled && d->cb.backspace != NULL) {
                d->cb.backspace(d->cb.ctx);
            }
            return 0;
        }
        if (c < 0x20 || c == 0x7F) {
            return 0;   /* Enter・Tab・Ctrl との組み合わせなどは使わない */
        }
        if (is_high(c)) {
            d->high = c;
            return 0;
        }
        if (is_low(c) && d->high != 0) {
            wchar_t pair[2];
            pair[0] = d->high;
            pair[1] = c;
            d->high = 0;
            commit(d, pair, 2);
            return 0;
        }
        d->high = 0;
        commit(d, &c, 1);
        return 0;
    }
    case WM_IME_STARTCOMPOSITION:
        update_caret(h, d);
        break;   /* 変換中の文字は日本語入力の窓に表示してもらう */
    case WM_IME_COMPOSITION:
        tw_log("WM_IME_COMPOSITION flags=%08lX", (unsigned long)lp);
        if (lp & GCS_RESULTSTR) {
            /* 確定した文字列をまとめて受け取る（1文字ずつにしない。判定で確定単位を使うため） */
            HIMC imc = ImmGetContext(h);
            if (imc != NULL) {
                LONG bytes = ImmGetCompositionStringW(imc, GCS_RESULTSTR, NULL, 0);
                if (bytes > 0) {
                    wchar_t *buf = (wchar_t *)malloc((size_t)bytes + sizeof(wchar_t));
                    if (buf != NULL) {
                        ImmGetCompositionStringW(imc, GCS_RESULTSTR, buf, (DWORD)bytes);
                        buf[bytes / (LONG)sizeof(wchar_t)] = 0;
                        {
                            char *u = tw_w2u(buf, -1);
                            tw_log("確定 「%s」", u != NULL ? u : "");
                            free(u);
                        }
                        commit(d, buf, (int)(bytes / (LONG)sizeof(wchar_t)));
                        free(buf);
                    }
                }
                ImmReleaseContext(h, imc);
            }
            /* 確定分は処理済み。残り（続けて始まった変換など）だけを既定の処理に渡す */
            lp &= ~(LPARAM)(GCS_RESULTSTR | GCS_RESULTCLAUSE | GCS_RESULTREADSTR | GCS_RESULTREADCLAUSE);
            if (lp == 0) {
                return 0;
            }
        }
        update_caret(h, d);
        break;
    case WM_IME_CHAR:
        tw_log("WM_IME_CHAR %04X（無視）", (unsigned)wp);
        return 0;
    case WM_KEYDOWN:
        tw_log("WM_KEYDOWN %02X", (unsigned)wp);
        break;   /* 確定は WM_IME_COMPOSITION で受け取り済み */
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void tw_register_classes(HINSTANCE inst)
{
    WNDCLASSEXW wc;

    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = text_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.lpszClassName = TW_PANEL_CLASS;
    RegisterClassExW(&wc);

    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_IBEAM);
    wc.lpszClassName = TW_INPUT_CLASS;
    RegisterClassExW(&wc);
}
