/*
 * tc_win_weak.c - 苦手分析ウィンドウ
 *
 * Mac 版（platform/macos/TCWeakController.m）と同じ構成にする。
 * 集計は共通コア（tc_weak_*）で行い、ここでは表示だけを扱う。
 */
#include "tc_lang.h"
#include "tc_win_windows.h"
#include "tc_win_keyboard.h"

#include <commctrl.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "tc_utf8.h"
#include "tc_weak.h"

#define WEAK_CLASS L"TCToolWeak"

enum { ID_SET = 400, ID_DAYS };

/* 期間の選択肢の並び */
static const int PERIOD_DAYS[3] = { 14, 30, 0 };

static struct {
    HINSTANCE inst;
    HWND owner;
    tc_history *h;
    HFONT ui, small;
    const tc_keyboard *kb;

    char **ids, **names;
    int nsets;

    HWND win, set_combo, period_combo, layout_label, kb_view, summary, char_list, prob_list, note;
    tc_weak_report rep;
    size_t *order;
    size_t nrows;
    int days;
} wk;

static char *sfmt(const char *f, ...)
{
    va_list ap;
    int n;
    char *s;

    va_start(ap, f);
    n = vsnprintf(NULL, 0, f, ap);
    va_end(ap);
    if (n < 0 || (s = (char *)malloc((size_t)n + 1)) == NULL) {
        return NULL;
    }
    va_start(ap, f);
    vsnprintf(s, (size_t)n + 1, f, ap);
    va_end(ap);
    return s;
}

/* s に t を足す（s は free され、新しい文字列を返す） */
static char *cat(char *s, char *t)
{
    size_t a = (s != NULL) ? strlen(s) : 0, b = (t != NULL) ? strlen(t) : 0;
    char *r = (char *)realloc(s, a + b + 1);
    if (r != NULL) {
        if (t != NULL) {
            memcpy(r + a, t, b);
        }
        r[a + b] = '\0';
    } else {
        r = s;
    }
    free(t);
    return r;
}

static void char_name(char *buf, uint32_t cp)
{
    size_t n;
    if (cp == ' ') {
        strcpy(buf, tc_str(TS_SPACE));
        return;
    }
    if (cp == 0x3000) {
        strcpy(buf, tc_str(TS_FULLWIDTH_SPACE));
        return;
    }
    n = tc_utf8_encode(cp, buf);
    buf[n] = '\0';
}

static void rate_text(char *buf, size_t size, int64_t attempts, int64_t misses)
{
    if (attempts <= 0) {
        snprintf(buf, size, "-");
    } else {
        snprintf(buf, size, "%.1f%%", tc_weak_rate(attempts, misses));
    }
}

/* 苦手な文字の並び順: データが十分な文字を誤入力率の高い順、その後にデータ不足の文字 */
static int compare_chars(const void *a, const void *b)
{
    const tc_weak_char *x = &wk.rep.chars[*(const size_t *)a];
    const tc_weak_char *y = &wk.rep.chars[*(const size_t *)b];
    int xd = (x->attempts >= TC_WEAK_MIN_ATTEMPTS), yd = (y->attempts >= TC_WEAK_MIN_ATTEMPTS);
    double xr, yr;

    if (xd != yd) {
        return yd - xd;
    }
    if (!xd) {
        return (x->attempts > y->attempts) ? -1 : (x->attempts < y->attempts);
    }
    xr = tc_weak_rate(x->attempts, x->misses);
    yr = tc_weak_rate(y->attempts, y->misses);
    if (xr != yr) {
        return (xr > yr) ? -1 : 1;
    }
    if (x->misses != y->misses) {
        return (x->misses > y->misses) ? -1 : 1;
    }
    return (x->cp < y->cp) ? -1 : (x->cp > y->cp);
}

/* 文字の集計をキーごとにまとめてヒートマップにする（文字と物理キーの対応は配列で変わる） */
static void update_heatmap(void)
{
    const tc_keyboard *kb = wk.kb;
    int64_t *att, *mis;
    unsigned char *lv;
    char **texts;
    size_t i;

    if (kb == NULL || wk.kb_view == NULL) {
        return;
    }
    att = (int64_t *)calloc(kb->count, sizeof(int64_t));
    mis = (int64_t *)calloc(kb->count, sizeof(int64_t));
    lv = (unsigned char *)calloc(kb->count, 1);
    texts = (char **)calloc(kb->count, sizeof(char *));
    if (att != NULL && mis != NULL && lv != NULL && texts != NULL) {
        for (i = 0; i < wk.rep.char_count; i++) {
            size_t key;
            int shift;
            if (tc_keyboard_lookup(kb, wk.rep.chars[i].cp, &key, &shift)) {
                att[key] += wk.rep.chars[i].attempts;
                mis[key] += wk.rep.chars[i].misses;
            }
        }
        for (i = 0; i < kb->count; i++) {
            lv[i] = (unsigned char)tc_weak_level_of(att[i], mis[i]);
            if (att[i] >= TC_WEAK_MIN_ATTEMPTS) {
                texts[i] = sfmt("%.0f%%", tc_weak_rate(att[i], mis[i]));
            }
        }
        tw_keyboard_levels(wk.kb_view, lv, (const char *const *)texts, 1);
        tw_keyboard_caption(wk.kb_view, tc_str(TS_WEAK_KB_CAPTION));
        for (i = 0; i < kb->count; i++) {
            free(texts[i]);
        }
    }
    free(att);
    free(mis);
    free(lv);
    free(texts);
}

static void fill_lists(void)
{
    size_t i;
    char buf[96], a[24], b[24];

    SendMessageW(wk.char_list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(wk.char_list, LVM_DELETEALLITEMS, 0, 0);
    for (i = 0; i < wk.nrows; i++) {
        const tc_weak_char *c = &wk.rep.chars[wk.order[i]];
        int row = (int)i;
        char_name(buf, c->cp);
        tw_list_set(wk.char_list, row, 0, buf);
        if (c->attempts < TC_WEAK_MIN_ATTEMPTS) {
            tw_list_set(wk.char_list, row, 1, tc_str(TS_LOW_DATA));
        } else {
            rate_text(buf, sizeof(buf), c->attempts, c->misses);
            tw_list_set(wk.char_list, row, 1, buf);
        }
        snprintf(buf, sizeof(buf), "%lld", (long long)c->attempts);
        tw_list_set(wk.char_list, row, 2, buf);
        if (c->confused_with != 0) {
            char nm[16];
            char_name(nm, c->confused_with);
            snprintf(buf, sizeof(buf), tc_str(TS_CONFUSED_ITEM), nm, (long long)c->confused_count);
            tw_list_set(wk.char_list, row, 3, buf);
        }
        if (wk.days != 0 && c->prev_attempts >= TC_WEAK_MIN_ATTEMPTS && c->attempts >= TC_WEAK_MIN_ATTEMPTS) {
            double d = tc_weak_rate(c->attempts, c->misses) - tc_weak_rate(c->prev_attempts, c->prev_misses);
            rate_text(a, sizeof(a), c->prev_attempts, c->prev_misses);
            snprintf(buf, sizeof(buf), tc_str(TS_PREV_ITEM), a, (d < -0.05) ? tc_str(TS_CMP_BETTER) : (d > 0.05) ? tc_str(TS_CMP_WORSE) : tc_str(TS_CMP_SAME));
            tw_list_set(wk.char_list, row, 4, buf);
        }
    }
    SendMessageW(wk.char_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(wk.char_list, NULL, TRUE);

    SendMessageW(wk.prob_list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(wk.prob_list, LVM_DELETEALLITEMS, 0, 0);
    for (i = 0; i < wk.rep.problem_count; i++) {
        const tc_weak_problem *p = &wk.rep.problems[i];
        int row = (int)i;
        tw_list_set(wk.prob_list, row, 0, p->text);
        if (p->attempts < TC_WEAK_MIN_ATTEMPTS) {
            tw_list_set(wk.prob_list, row, 1, tc_str(TS_LOW_DATA));
        } else {
            rate_text(b, sizeof(b), p->attempts, p->misses);
            tw_list_set(wk.prob_list, row, 1, b);
        }
        snprintf(buf, sizeof(buf), "%lld", (long long)p->attempts);
        tw_list_set(wk.prob_list, row, 2, buf);
        snprintf(buf, sizeof(buf), "%lld", (long long)p->shown);
        tw_list_set(wk.prob_list, row, 3, buf);
    }
    SendMessageW(wk.prob_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(wk.prob_list, NULL, TRUE);
}

static void reload_data(void)
{
    int si = (int)SendMessageW(wk.set_combo, CB_GETCURSEL, 0, 0);
    int pi = (int)SendMessageW(wk.period_combo, CB_GETCURSEL, 0, 0);
    const char *set_id = NULL;
    int64_t prev_att = 0, prev_mis = 0;
    size_t i;
    tc_status st;

    tc_weak_report_free(&wk.rep);
    memset(&wk.rep, 0, sizeof(wk.rep));
    free(wk.order);
    wk.order = NULL;
    wk.nrows = 0;
    wk.days = PERIOD_DAYS[(pi < 0 || pi > 2) ? 1 : pi];

    if (wk.h == NULL) {
        tw_set_text(wk.summary, tc_str(TS_WEAK_CANNOT_OPEN));
        fill_lists();
        return;
    }
    if (si > 0 && si <= wk.nsets) {
        set_id = wk.ids[si - 1];
    }
    st = tc_weak_analyze(wk.h, set_id, wk.days, (int64_t)time(NULL), &wk.rep);
    if (st != TC_OK) {
        char *s = sfmt(tc_str(TS_WEAK_FAILED), tc_status_message(st));
        tw_set_text(wk.summary, s);
        free(s);
    }

    /* 表示する文字の並び（今の期間に試行がある文字だけ） */
    if (wk.rep.char_count > 0) {
        wk.order = (size_t *)malloc(wk.rep.char_count * sizeof(size_t));
    }
    for (i = 0; wk.order != NULL && i < wk.rep.char_count; i++) {
        prev_att += wk.rep.chars[i].prev_attempts;
        prev_mis += wk.rep.chars[i].prev_misses;
        if (wk.rep.chars[i].attempts > 0) {
            wk.order[wk.nrows++] = i;
        }
    }
    if (wk.nrows > 1) {
        qsort(wk.order, wk.nrows, sizeof(size_t), compare_chars);
    }

    /* 概要 */
    if (st == TC_OK) {
        const char *const kind_names[TC_ERR_KIND_COUNT] = {
            tc_str(TS_KIND_CASE), tc_str(TS_KIND_WIDTH), tc_str(TS_KIND_SKIP),
            tc_str(TS_KIND_EXTRA), tc_str(TS_KIND_OTHER)
        };
        char r1[24], r2[24];
        char *s = cat(sfmt(tc_str(TS_WEAK_SUM_COUNTS), (int)wk.rep.sessions, (long long)wk.rep.attempts), sfmt("\r\n"));
        int k;
        if (wk.rep.attempts > 0) {
            rate_text(r1, sizeof(r1), wk.rep.attempts, wk.rep.misses);
            s = cat(s, sfmt(tc_str(TS_WEAK_SUM_RATE), r1, (long long)wk.rep.misses));
            s = cat(s, sfmt("\r\n"));
        }
        if (wk.days > 0 && prev_att > 0 && wk.rep.attempts > 0) {
            double d = tc_weak_rate(wk.rep.attempts, wk.rep.misses) - tc_weak_rate(prev_att, prev_mis);
            rate_text(r2, sizeof(r2), prev_att, prev_mis);
            s = cat(s, sfmt(tc_str(TS_WEAK_SUM_TREND), wk.days, r2,
                            (d < -0.05) ? tc_str(TS_TREND_BETTER) : (d > 0.05) ? tc_str(TS_TREND_WORSE) : tc_str(TS_TREND_FLAT)));
            s = cat(s, sfmt("\r\n"));
        }
        if (wk.rep.misses > 0) {
            s = cat(s, sfmt("\r\n%s\r\n", tc_str(TS_WEAK_SUM_KINDS_HEAD)));
            for (k = 0; k < TC_ERR_KIND_COUNT; k++) {
                if (wk.rep.error_kinds[k] > 0) {
                    s = cat(s, sfmt(tc_str(TS_WEAK_SUM_KIND_LINE), kind_names[k],
                                    (long long)wk.rep.error_kinds[k],
                                    100.0 * (double)wk.rep.error_kinds[k] / (double)wk.rep.misses));
                    s = cat(s, sfmt("\r\n"));
                }
            }
        } else if (wk.rep.attempts == 0) {
            s = cat(s, sfmt("\r\n%s", tc_str(TS_WEAK_SUM_EMPTY)));
        }
        tw_set_text(wk.summary, s);
        free(s);
    }

    update_heatmap();
    fill_lists();
}

static void fill_sets(const char *keep)
{
    int i, sel = 0;
    wchar_t *w;

    if (wk.set_combo == NULL) {
        return;
    }
    SendMessageW(wk.set_combo, CB_RESETCONTENT, 0, 0);
    w = tw_u2w(tc_str(TS_WEAK_ALL_GENRES));
    SendMessageW(wk.set_combo, CB_ADDSTRING, 0, (LPARAM)w);
    free(w);
    for (i = 0; i < wk.nsets; i++) {
        w = tw_u2w(wk.names[i]);
        SendMessageW(wk.set_combo, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
        if (keep != NULL && strcmp(keep, wk.ids[i]) == 0) {
            sel = i + 1;
        }
    }
    SendMessageW(wk.set_combo, CB_SETCURSEL, (WPARAM)sel, 0);
}

static void update_layout_label(void)
{
    if (wk.layout_label != NULL && wk.kb != NULL) {
        char *s = sfmt(tc_str(TS_WEAK_LAYOUT), wk.kb->name);
        tw_set_text(wk.layout_label, s);
        free(s);
    }
}

static LRESULT CALLBACK weak_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_SET:
        case ID_DAYS:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                reload_data();
            }
            return 0;
        case IDCANCEL:   /* Esc */
            ShowWindow(h, SW_HIDE);
            return 0;
        }
        break;
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        HWND c = (HWND)lp;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, (c == wk.layout_label || c == wk.note) ? RGB(110, 110, 110)
                                                                : GetSysColor(COLOR_WINDOWTEXT));
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    }
    case WM_CLOSE:
        ShowWindow(h, SW_HIDE);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void build(void)
{
    const char *const ccols[] = { tc_str(TS_COL_CHAR), tc_str(TS_COL_RATE), tc_str(TS_COL_ATTEMPTS), tc_str(TS_COL_CONFUSED), tc_str(TS_COL_PREV) };
    static const int cw[] = { 76, 66, 50, 92, 94 };
    static const int cr[] = { 0, 1, 1, 0, 0 };
    const char *const pcols[] = { tc_str(TS_COL_PROBLEM), tc_str(TS_COL_RATE), tc_str(TS_COL_ATTEMPTS), tc_str(TS_COL_SHOWN) };
    static const int pw[] = { 208, 66, 52, 52 };
    static const int pr[] = { 0, 1, 1, 1 };
    const char *const periods[] = { tc_str(TS_WEAK_LAST14), tc_str(TS_WEAK_LAST30), tc_str(TS_WEAK_ALL_TIME) };
    HWND w;
    int i;
    char *note;

    w = wk.win = tw_tool_window(wk.inst, WEAK_CLASS, weak_proc, wk.owner, tc_str(TS_WEAK_TITLE), 860, 660);

    /* 条件 */
    tw_child(w, L"STATIC", tc_str(TS_LABEL_GENRE), SS_LEFT, 0, wk.ui, 20, 20, 64, 20);
    wk.set_combo = tw_child(w, WC_COMBOBOXW, "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_SET,
                            wk.ui, 84, 16, 260, 300);
    tw_child(w, L"STATIC", tc_str(TS_HIST_PERIOD), SS_LEFT, 0, wk.ui, 360, 20, 40, 20);
    wk.period_combo = tw_child(w, WC_COMBOBOXW, "", CBS_DROPDOWNLIST | WS_TABSTOP, ID_DAYS,
                               wk.ui, 400, 16, 150, 200);
    for (i = 0; i < 3; i++) {
        wchar_t *t = tw_u2w(periods[i]);
        SendMessageW(wk.period_combo, CB_ADDSTRING, 0, (LPARAM)t);
        free(t);
    }
    SendMessageW(wk.period_combo, CB_SETCURSEL, 1, 0);
    wk.layout_label = tw_child(w, L"STATIC", "", SS_LEFT | SS_NOPREFIX, 0, wk.small, 566, 22, 284, 18);

    /* ヒートマップと概要 */
    wk.kb_view = CreateWindowExW(0, TW_KEYBOARD_CLASS, L"", WS_CHILD | WS_VISIBLE,
                                 tw_px(20), tw_px(54), tw_px(580), tw_px(TW_KEYBOARD_H), w, NULL, wk.inst, NULL);
    tw_keyboard_set(wk.kb_view, wk.kb);
    wk.summary = tw_child(w, L"STATIC", "", SS_LEFT | SS_NOPREFIX, 0, wk.ui, 616, 54, 230, 230);

    /* 苦手な文字・苦手な問題 */
    tw_child(w, L"STATIC", tc_str(TS_WEAK_CHARS_HEAD), SS_LEFT, 0, wk.ui, 20, 290, 400, 20);
    wk.char_list = tw_list(w, wk.ui, 20, 312, 400, 288, ccols, cw, cr, 5);
    tw_child(w, L"STATIC", tc_str(TS_WEAK_PROBLEMS_HEAD), SS_LEFT, 0, wk.ui, 440, 290, 400, 20);
    wk.prob_list = tw_list(w, wk.ui, 440, 312, 400, 288, pcols, pw, pr, 4);

    note = sfmt(tc_str(TS_WEAK_NOTE), TC_WEAK_MIN_ATTEMPTS);
    wk.note = tw_child(w, L"STATIC", note, SS_LEFT | SS_NOPREFIX, 0, wk.small, 20, 610, 820, 44);
    free(note);

    fill_sets(NULL);
    update_layout_label();
}

void tw_weak_init(HINSTANCE inst, HWND owner, tc_history *h, HFONT ui, HFONT small)
{
    wk.inst = inst;
    wk.owner = owner;
    wk.h = h;
    wk.ui = ui;
    wk.small = small;
    wk.days = 30;
}

void tw_weak_set_sets(char *const *ids, char *const *names, int n)
{
    int si = (wk.set_combo != NULL) ? (int)SendMessageW(wk.set_combo, CB_GETCURSEL, 0, 0) : 0;
    char *keep = NULL;
    int i;

    if (si > 0 && si <= wk.nsets) {
        keep = wk.ids[si - 1];
        wk.ids[si - 1] = NULL;
    }
    for (i = 0; i < wk.nsets; i++) {
        free(wk.ids[i]);
        free(wk.names[i]);
    }
    free(wk.ids);
    free(wk.names);
    wk.ids = (char **)calloc((size_t)(n > 0 ? n : 1), sizeof(char *));
    wk.names = (char **)calloc((size_t)(n > 0 ? n : 1), sizeof(char *));
    wk.nsets = 0;
    if (wk.ids != NULL && wk.names != NULL) {
        for (i = 0; i < n; i++) {
            wk.ids[i] = sfmt("%s", ids[i]);
            wk.names[i] = sfmt("%s", names[i]);
        }
        wk.nsets = n;
    }
    fill_sets(keep);
    free(keep);
    tw_weak_reload_if_visible();
}

void tw_weak_set_keyboard(const tc_keyboard *kb)
{
    wk.kb = kb;
    if (wk.kb_view != NULL) {
        tw_keyboard_set(wk.kb_view, kb);
        update_layout_label();
        if (IsWindowVisible(wk.win)) {
            update_heatmap();
        }
    }
}

void tw_weak_show(const char *set_id)
{
    if (wk.win == NULL) {
        build();
    }
    if (!IsWindowVisible(wk.win)) {
        fill_sets(set_id);
        tw_center_on(wk.win, wk.owner);
    }
    reload_data();
    if (!IsWindowVisible(wk.win)) {
        ShowWindow(wk.win, SW_SHOW);
    }
    if (IsIconic(wk.win)) {
        ShowWindow(wk.win, SW_RESTORE);
    }
    SetForegroundWindow(wk.win);
}

void tw_weak_reload_if_visible(void)
{
    if (wk.win != NULL && IsWindowVisible(wk.win)) {
        reload_data();
    }
}
