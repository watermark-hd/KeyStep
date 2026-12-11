/*
 * tc_win_keyboard.c - キーボードの絵
 */
#include "tc_lang.h"
#include "tc_win_keyboard.h"
#include "tc_weak.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAPTION_H 26
#define NO_KEY ((size_t)-1)
#define MAX_KEYS 80

typedef struct {
    const tc_keyboard *kb;
    int     heat;                  /* 1: ヒートマップ  0: 運指の案内 */
    size_t  target, shift;         /* 案内するキーと Shift（NO_KEY はなし） */
    unsigned char levels[MAX_KEYS];
    int     has_levels;
    wchar_t *texts[MAX_KEYS];      /* キーごとの補足 */
    wchar_t *caption;
    int     legend;
    /* 描いた絵を取っておく（出し入れの間は写すだけにする） */
    HBITMAP cache;
    int     cache_w;
    int     dirty;
    HFONT   caption_font;
} kb_data;

static kb_data *get(HWND h)
{
    return (kb_data *)GetWindowLongPtrW(h, GWLP_USERDATA);
}

/* 指ごとの色（左手小指〜右手小指） */
static COLORREF finger_color(int f)
{
    static const COLORREF c[TC_FINGER_COUNT] = {
        RGB(245, 158, 158), RGB(250, 199, 128), RGB(247, 235, 133), RGB(163, 222, 148),
        RGB(209, 209, 209),
        RGB(140, 209, 245), RGB(179, 184, 250), RGB(219, 173, 242), RGB(245, 168, 219)
    };
    if (f < 0 || f >= TC_FINGER_COUNT) {
        f = TC_FINGER_THUMB;
    }
    return c[f];
}

/* 苦手の段階ごとの色 */
static COLORREF level_color(int level)
{
    switch (level) {
    case TC_LEVEL_GOOD:     return RGB(143, 209, 143);
    case TC_LEVEL_PRACTICE: return RGB(250, 214, 102);
    case TC_LEVEL_WEAK:     return RGB(240, 120, 110);
    default:                return RGB(230, 230, 230);
    }
}

/* 白に寄せる（案内の対象でないキーを淡くする） */
static COLORREF lighten(COLORREF c, double a)
{
    return RGB((int)(GetRValue(c) + (255 - GetRValue(c)) * a),
               (int)(GetGValue(c) + (255 - GetGValue(c)) * a),
               (int)(GetBValue(c) + (255 - GetBValue(c)) * a));
}

static HFONT key_font(int px, int bold)
{
    return CreateFontW(-px, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                       L"Segoe UI");
}

static void draw_centered(HDC dc, const char *utf8, RECT r, HFONT f, COLORREF color)
{
    wchar_t *w = tw_u2w(utf8);
    if (w == NULL) {
        return;
    }
    SelectObject(dc, f);
    SetTextColor(dc, color);
    DrawTextW(dc, w, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    free(w);
}

static void draw_legend(HDC dc, int right, int y, HFONT f)
{
    static const int order[4] = { TC_LEVEL_GOOD, TC_LEVEL_PRACTICE, TC_LEVEL_WEAK, TC_LEVEL_NODATA };
    const char *const names[4] = { tc_str(TS_LEVEL_GOOD), tc_str(TS_LEVEL_PRACTICE), tc_str(TS_LEVEL_WEAK), tc_str(TS_LEVEL_NODATA) };
    int widths[4], total = 0, i, x, box = tw_px(12);

    SelectObject(dc, f);
    for (i = 0; i < 4; i++) {
        wchar_t *w = tw_u2w(names[i]);
        SIZE sz;
        GetTextExtentPoint32W(dc, w, (int)wcslen(w), &sz);
        widths[i] = sz.cx;
        total += box + tw_px(4) + sz.cx + tw_px(14);
        free(w);
    }
    x = right - total;
    for (i = 0; i < 4; i++) {
        RECT r;
        HBRUSH b = CreateSolidBrush(level_color(order[i]));
        wchar_t *w = tw_u2w(names[i]);
        SetRect(&r, x, y + tw_px(3), x + box, y + tw_px(3) + box);
        FillRect(dc, &r, b);
        DeleteObject(b);
        b = CreateSolidBrush(RGB(128, 128, 128));
        FrameRect(dc, &r, b);
        DeleteObject(b);
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        TextOutW(dc, x + box + tw_px(4), y, w, (int)wcslen(w));
        free(w);
        x += box + tw_px(4) + widths[i] + tw_px(14);
    }
}

/* 内容が変わったら描き直す */
static void mark_dirty(HWND h, kb_data *d)
{
    d->dirty = 1;
    InvalidateRect(h, NULL, FALSE);
}

static void render(HDC dc, HDC mem, RECT rc, kb_data *d);

static void paint(HWND h, kb_data *d)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps), mem;
    RECT rc;
    HGDIOBJ oldbmp;

    GetClientRect(h, &rc);
    mem = CreateCompatibleDC(dc);
    if (d->cache == NULL || d->dirty || d->cache_w != rc.right) {
        if (d->cache != NULL) {
            DeleteObject(d->cache);
        }
        d->cache = CreateCompatibleBitmap(dc, rc.right > 0 ? rc.right : 1, tw_px(TW_KEYBOARD_H));
        d->cache_w = rc.right;
        oldbmp = SelectObject(mem, d->cache);
        render(dc, mem, rc, d);
        d->dirty = 0;
    } else {
        oldbmp = SelectObject(mem, d->cache);
    }
    /* 入れ物が低いときは上から見える分だけ写す。絵より高いときは残りを背景色で塗る */
    {
        int full_h = tw_px(TW_KEYBOARD_H);
        BitBlt(dc, 0, 0, rc.right, rc.bottom < full_h ? rc.bottom : full_h, mem, 0, 0, SRCCOPY);
        if (rc.bottom > full_h) {
            RECT rest = rc;
            rest.top = full_h;
            FillRect(dc, &rest, GetSysColorBrush(COLOR_BTNFACE));
        }
    }
    SelectObject(mem, oldbmp);
    DeleteDC(mem);
    EndPaint(h, &ps);
}

static void render(HDC dc, HDC mem, RECT rc, kb_data *d)
{
    double unit;
    int ox, full_h, i;
    const tc_keyboard *kb = d->kb;
    HFONT f_char, f_char_b, f_small, f_small_b, f_special, f_special_b, f_tiny, f_caption;

    (void)dc;
    full_h = tw_px(TW_KEYBOARD_H);
    {
        RECT all;
        SetRect(&all, 0, 0, rc.right, full_h);
        FillRect(mem, &all, GetSysColorBrush(COLOR_BTNFACE));
    }
    if (kb == NULL) {
        return;
    }

    unit = (double)(rc.right - 2) / kb->width;
    if ((double)(full_h - tw_px(CAPTION_H) - 2) / kb->height < unit) {
        unit = (double)(full_h - tw_px(CAPTION_H) - 2) / kb->height;
    }
    ox = (int)((rc.right - unit * kb->width) / 2.0);

    f_char      = key_font((int)(unit * 0.36), 0);
    f_char_b    = key_font((int)(unit * 0.36), 1);
    f_small     = key_font((int)(unit * 0.28), 0);
    f_small_b   = key_font((int)(unit * 0.28), 1);
    f_special   = key_font((int)(unit * 0.26), 0);
    f_special_b = key_font((int)(unit * 0.26), 1);
    f_tiny      = key_font((int)(unit * 0.22), 0);
    if (d->caption_font == NULL) {
        d->caption_font = tw_font((const wchar_t *const[]){ L"Meiryo UI", L"Yu Gothic UI", L"MS UI Gothic", NULL },
                                  13, 0);
    }
    f_caption   = d->caption_font;
    SetBkMode(mem, TRANSPARENT);

    for (i = 0; i < (int)kb->count; i++) {
        const tc_key *k = &kb->keys[i];
        RECT r;
        int target = ((size_t)i == d->target || (size_t)i == d->shift);
        int special = (k->role != TC_KEY_CHAR);
        COLORREF fill, text = RGB(38, 38, 38), border;
        HBRUSH brush;
        HPEN pen;
        HGDIOBJ ob, op;
        int radius = (int)(unit * 0.24);

        r.left = ox + (int)(k->x * unit) + 2;
        r.top = 1 + (int)(k->y * unit) + 2;
        r.right = ox + (int)((k->x + k->w) * unit) - 2;
        r.bottom = 1 + (int)((k->y + 1) * unit) - 2;

        if (d->heat) {
            if (k->role == TC_KEY_CHAR || k->role == TC_KEY_SPACE) {
                fill = level_color(d->has_levels ? d->levels[i] : TC_LEVEL_NODATA);
            } else {
                fill = RGB(204, 204, 204);
            }
        } else if (d->target == NO_KEY) {
            /* 案内なし: 指の色分けだけを淡く表示 */
            fill = lighten(finger_color(k->finger), special ? 0.75 : 0.45);
        } else if (target) {
            fill = finger_color(k->finger);
        } else {
            fill = lighten(finger_color(k->finger), special ? 0.85 : 0.70);
            text = RGB(115, 115, 115);
        }
        if (target && k->role == TC_KEY_SHIFT_L) {
            fill = finger_color(TC_FINGER_L_PINKY);
        } else if (target && k->role == TC_KEY_SHIFT_R) {
            fill = finger_color(TC_FINGER_R_PINKY);
        }
        border = target ? RGB(26, 26, 26) : RGB(140, 140, 140);

        brush = CreateSolidBrush(fill);
        pen = CreatePen(PS_SOLID, target ? tw_px(2) + 1 : 1, border);
        ob = SelectObject(mem, brush);
        op = SelectObject(mem, pen);
        RoundRect(mem, r.left, r.top, r.right, r.bottom, radius, radius);
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(brush);
        DeleteObject(pen);

        if (k->shift_label[0] != '\0') {
            /* 記号キー: 上に Shift 側、下にそのままの文字 */
            RECT up = r, low = r;
            up.bottom = (r.top + r.bottom) / 2;
            low.top = up.bottom;
            draw_centered(mem, k->shift_label, up, target ? f_small_b : f_small, text);
            draw_centered(mem, k->label, low, target ? f_small_b : f_small, text);
        } else if (k->label[0] != '\0') {
            HFONT f = special ? (target ? f_special_b : f_special) : (target ? f_char_b : f_char);
            draw_centered(mem, k->label, r, f, text);
        }
        /* ホームポジションの目印 */
        if (k->home) {
            RECT m;
            HBRUSH b = CreateSolidBrush(text);
            int cx = (r.left + r.right) / 2, w = (int)(unit * 0.12);
            SetRect(&m, cx - w, r.bottom - (int)(unit * 0.14), cx + w, r.bottom - (int)(unit * 0.14) + tw_px(2));
            FillRect(mem, &m, b);
            DeleteObject(b);
        }
        /* ヒートマップの補足（誤入力の回数など） */
        if (d->heat && d->texts[i] != NULL) {
            SIZE sz;
            SelectObject(mem, f_tiny);
            SetTextColor(mem, RGB(51, 51, 51));
            GetTextExtentPoint32W(mem, d->texts[i], (int)wcslen(d->texts[i]), &sz);
            TextOutW(mem, r.right - sz.cx - 3, r.top + 1, d->texts[i], (int)wcslen(d->texts[i]));
        }
    }

    /* 下の説明と凡例 */
    {
        int y = 1 + (int)(kb->height * unit) + tw_px(6);
        SelectObject(mem, f_caption);
        SetTextColor(mem, GetSysColor(COLOR_WINDOWTEXT));
        if (d->caption != NULL) {
            TextOutW(mem, ox + 2, y, d->caption, (int)wcslen(d->caption));
        }
        if (d->heat && d->legend) {
            draw_legend(mem, ox + (int)(unit * kb->width), y, f_caption);
        }
    }
    DeleteObject(f_char);
    DeleteObject(f_char_b);
    DeleteObject(f_small);
    DeleteObject(f_small_b);
    DeleteObject(f_special);
    DeleteObject(f_special_b);
    DeleteObject(f_tiny);
}

static void clear_texts(kb_data *d)
{
    int i;
    for (i = 0; i < MAX_KEYS; i++) {
        free(d->texts[i]);
        d->texts[i] = NULL;
    }
}

static LRESULT CALLBACK kb_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    kb_data *d = get(h);

    switch (msg) {
    case WM_NCCREATE: {
        kb_data *nd = (kb_data *)calloc(1, sizeof(kb_data));
        if (nd == NULL) {
            return FALSE;
        }
        nd->kb = tc_keyboard_get(TC_KB_JIS);
        nd->target = NO_KEY;
        nd->shift = NO_KEY;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)nd);
        break;
    }
    case WM_NCDESTROY:
        if (d != NULL) {
            clear_texts(d);
            free(d->caption);
            if (d->cache != NULL) {
                DeleteObject(d->cache);
            }
            if (d->caption_font != NULL) {
                DeleteObject(d->caption_font);
            }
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
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void tw_keyboard_register(HINSTANCE inst)
{
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = kb_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.lpszClassName = TW_KEYBOARD_CLASS;
    RegisterClassExW(&wc);
}

void tw_keyboard_set(HWND h, const tc_keyboard *kb)
{
    kb_data *d = get(h);
    if (d == NULL || kb == NULL || kb == d->kb) {
        return;
    }
    d->kb = kb;
    d->heat = 0;
    d->has_levels = 0;
    d->target = NO_KEY;
    d->shift = NO_KEY;
    clear_texts(d);
    mark_dirty(h, d);
}

void tw_keyboard_caption(HWND h, const char *utf8)
{
    kb_data *d = get(h);
    wchar_t *w;
    if (d == NULL) {
        return;
    }
    w = tw_u2w(utf8);
    if (d->caption != NULL && w != NULL && wcscmp(d->caption, w) == 0) {
        free(w);
        return;
    }
    free(d->caption);
    d->caption = w;
    mark_dirty(h, d);
}

void tw_keyboard_guide(HWND h, uint32_t cp)
{
    kb_data *d = get(h);
    size_t key = NO_KEY, sk = NO_KEY;
    int shift = 0;
    char text[160] = "";

    if (d == NULL || d->kb == NULL) {
        return;
    }
    if (cp != 0 && tc_keyboard_lookup(d->kb, cp, &key, &shift)) {
        const tc_key *k = &d->kb->keys[key];
        const char *name = (k->role == TC_KEY_SPACE) ? tc_str(TS_SPACE) : k->label;
        if (shift) {
            int left;
            sk = tc_keyboard_shift_key(d->kb, (tc_finger)k->finger);
            left = (sk != NO_KEY && d->kb->keys[sk].role == TC_KEY_SHIFT_L);
            snprintf(text, sizeof(text), tc_str(TS_NEXT_KEY_SHIFT),
                     left ? tc_str(TS_SHIFT_LEFT) : tc_str(TS_SHIFT_RIGHT), name, tc_finger_name((tc_finger)k->finger),
                     left ? tc_str(TS_FINGER_L_PINKY) : tc_str(TS_FINGER_R_PINKY));
        } else {
            snprintf(text, sizeof(text), tc_str(TS_NEXT_KEY), name, tc_finger_name((tc_finger)k->finger));
        }
    } else {
        key = NO_KEY;
    }
    if (d->heat || key != d->target || sk != d->shift) {
        d->heat = 0;
        d->target = key;
        d->shift = sk;
        mark_dirty(h, d);
    }
    tw_keyboard_caption(h, text);
}

void tw_keyboard_levels(HWND h, const unsigned char *lv, const char *const *texts, int legend)
{
    kb_data *d = get(h);
    size_t i, n;
    if (d == NULL || d->kb == NULL) {
        return;
    }
    n = d->kb->count < MAX_KEYS ? d->kb->count : MAX_KEYS;
    d->has_levels = (lv != NULL);
    if (lv != NULL) {
        memcpy(d->levels, lv, n);
    }
    clear_texts(d);
    if (texts != NULL) {
        for (i = 0; i < n; i++) {
            if (texts[i] != NULL) {
                d->texts[i] = tw_u2w(texts[i]);
            }
        }
    }
    d->heat = 1;
    d->legend = legend;
    d->target = NO_KEY;
    d->shift = NO_KEY;
    mark_dirty(h, d);
}
