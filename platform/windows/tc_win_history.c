/*
 * tc_win_history.c - 履歴ウィンドウと成長曲線
 *
 * Mac 版（platform/macos/TCHistoryController.m / TCChartView.m）と同じ構成にする。
 * 集計はすべて共通コア（tc_history_*）で行い、ここでは表示と操作だけを扱う。
 */
#include "tc_lang.h"
#include "tc_win_windows.h"

#include <commctrl.h>
#include <commdlg.h>

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* 表示する履歴の最大件数 */
#define LIST_LIMIT 500

/* 部品の番号 */
enum { ID_COND = 300, ID_PERIOD, ID_GOAL_SAVE, ID_CSV, ID_JSON };

#define HISTORY_CLASS L"TCToolHistory"
#define CHART_CLASS   L"TCChart"

/* グラフの余白（96dpi） */
#define MARGIN_LEFT   52
#define MARGIN_RIGHT  14
#define MARGIN_TOP    22
#define MARGIN_BOTTOM 22

static struct {
    HINSTANCE inst;
    HWND owner;
    tc_history *h;
    HFONT ui, small;

    HWND win, cond_combo, period_combo, totals, goal_cpm, goal_acc, goal_btn, chart, list, status;
    tc_history_condition *conds;
    size_t ncond;
} hs;

/* 成長曲線のデータ */
static struct {
    tc_trend_point *pts;
    size_t n;
    char *message;
    double goal_cpm, goal_acc;   /* 負なら目標なし */
    HFONT title_font, small_font, message_font;
} ch;

/* ---- 文字列 ---- */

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

static void practice_name(char *buf, size_t size, const char *practice, uint32_t limit_ms)
{
    if (strcmp(practice, "timed") == 0) {
        if (limit_ms % 60000 == 0) {
            snprintf(buf, size, tc_str(TS_HIST_TIMED_MIN), (unsigned)(limit_ms / 60000));
        } else {
            snprintf(buf, size, tc_str(TS_HIST_TIMED_SEC), (unsigned)(limit_ms / 1000));
        }
    } else if (strcmp(practice, "weak") == 0) {
        snprintf(buf, size, tc_str(TS_PRACTICE_WEAK));
    } else {
        snprintf(buf, size, tc_str(TS_PRACTICE_FREE));
    }
}

static const char *judge_name(const char *judge)
{
    return (strcmp(judge, "free") == 0) ? tc_str(TS_JUDGE_FREE) : tc_str(TS_JUDGE_STRICT);
}

/* 「1時間23分」「12分」 */
static void duration_text(char *buf, size_t size, int64_t ms)
{
    int64_t min = ms / 60000;
    if (min >= 60) {
        snprintf(buf, size, tc_str(TS_DUR_HM), (int)(min / 60), (int)(min % 60));
    } else if (min > 0) {
        snprintf(buf, size, tc_str(TS_DUR_M), (int)min);
    } else {
        snprintf(buf, size, tc_str(TS_DUR_S), (int)(ms / 1000));
    }
}

/* 3桁区切り */
static void grouped(char *out, int64_t v)
{
    char buf[32];
    int len, i, j = 0;
    snprintf(buf, sizeof(buf), "%lld", (long long)v);
    len = (int)strlen(buf);
    for (i = 0; i < len; i++) {
        if (i > 0 && buf[i - 1] != '-' && (len - i) % 3 == 0) {
            out[j++] = ',';
        }
        out[j++] = buf[i];
    }
    out[j] = '\0';
}

/* ---- 成長曲線 ---- */

/* 目盛りの間隔をきりのよい値にする（1, 2, 5 × 10^n） */
static double nice_step(double range, int ticks)
{
    double raw = range / (double)ticks;
    double mag = pow(10.0, floor(log10(raw)));
    double r = raw / mag;
    if (r <= 1.0) {
        return mag;
    }
    if (r <= 2.0) {
        return 2.0 * mag;
    }
    if (r <= 5.0) {
        return 5.0 * mag;
    }
    return 10.0 * mag;
}

static void text_at(HDC dc, int x, int y, const char *utf8, COLORREF color)
{
    wchar_t *w = tw_u2w(utf8);
    if (w != NULL) {
        SetTextColor(dc, color);
        TextOutW(dc, x, y, w, (int)wcslen(w));
        free(w);
    }
}

static SIZE text_size(HDC dc, const char *utf8)
{
    SIZE sz = { 0, 0 };
    wchar_t *w = tw_u2w(utf8);
    if (w != NULL) {
        GetTextExtentPoint32W(dc, w, (int)wcslen(w), &sz);
        free(w);
    }
    return sz;
}

/* 破線のペン（dash は 96dpi での長さ） */
static HPEN dash_pen(COLORREF c, int width, int on, int off)
{
    LOGBRUSH lb;
    DWORD style[2];
    lb.lbStyle = BS_SOLID;
    lb.lbColor = c;
    lb.lbHatch = 0;
    style[0] = (DWORD)tw_px(on);
    style[1] = (DWORD)tw_px(off);
    return ExtCreatePen(PS_GEOMETRIC | PS_USERSTYLE | PS_ENDCAP_FLAT | PS_JOIN_ROUND,
                        (DWORD)width, &lb, 2, style);
}

static HPEN solid_pen(COLORREF c, int width)
{
    LOGBRUSH lb;
    lb.lbStyle = BS_SOLID;
    lb.lbColor = c;
    lb.lbHatch = 0;
    return ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, (DWORD)width, &lb, 0, NULL);
}

/* X 座標（点を等間隔に並べる） */
static int x_for(size_t i, size_t n, const RECT *plot)
{
    if (n <= 1) {
        return (plot->left + plot->right) / 2;
    }
    return plot->left + (int)((double)(plot->right - plot->left) * (double)i / (double)(n - 1) + 0.5);
}

static int y_for(double v, double ymin, double ymax, const RECT *plot)
{
    return plot->bottom - (int)((double)(plot->bottom - plot->top) * (v - ymin) / (ymax - ymin) + 0.5);
}

/*
 * 1つのグラフを描く。field が 0 なら入力速度（移動平均つき）、1 なら正確性。
 */
static void draw_plot(HDC dc, RECT area, const char *title, const char *unit, double ymin, double ymax,
                      int field, int show_avg, COLORREF color, double goal)
{
    RECT plot;
    COLORREF gray = RGB(128, 128, 128);
    double step = nice_step(ymax - ymin, 4), v;
    HPEN pen, old;
    size_t i;
    int small_h;

    plot.left = area.left + tw_px(MARGIN_LEFT);
    plot.right = area.right - tw_px(MARGIN_RIGHT);
    plot.top = area.top + tw_px(MARGIN_TOP);
    plot.bottom = area.bottom - tw_px(MARGIN_BOTTOM);

    /* 題名と凡例 */
    SelectObject(dc, ch.title_font);
    text_at(dc, area.left + tw_px(4), area.top + tw_px(2), title, GetSysColor(COLOR_WINDOWTEXT));
    SelectObject(dc, ch.small_font);
    small_h = text_size(dc, "0").cy;
    if (show_avg) {
        char *legend = sfmt(tc_str(TS_CHART_LEGEND), title, TC_TREND_AVERAGE_POINTS);
        text_at(dc, area.left + tw_px(160), area.top + tw_px(4), legend, gray);
        free(legend);
    }

    /* 目盛り線と数値 */
    pen = CreatePen(PS_SOLID, 1, RGB(226, 226, 226));
    old = (HPEN)SelectObject(dc, pen);
    for (v = ceil(ymin / step) * step; v <= ymax + 1e-9; v += step) {
        int y = y_for(v, ymin, ymax, &plot);
        char label[32];
        snprintf(label, sizeof(label), "%g%s", v, unit);
        MoveToEx(dc, plot.left, y, NULL);
        LineTo(dc, plot.right, y);
        text_at(dc, area.left + tw_px(2), y - small_h / 2, label, gray);
    }
    SelectObject(dc, old);
    DeleteObject(pen);

    /* X 軸のラベル（最初・最後・中央） */
    if (ch.n > 0) {
        size_t idx[3];
        int k, nlab = (ch.n >= 3) ? 3 : (int)ch.n;
        idx[0] = 0;
        idx[1] = ch.n - 1;
        idx[2] = ch.n / 2;
        for (k = 0; k < nlab; k++) {
            const char *s = ch.pts[idx[k]].label;
            SIZE sz = text_size(dc, s);
            int x = x_for(idx[k], ch.n, &plot) - sz.cx / 2;
            if (x < plot.left - tw_px(20)) {
                x = plot.left - tw_px(20);
            }
            if (x + sz.cx > area.right) {
                x = area.right - sz.cx;
            }
            text_at(dc, x, area.bottom - tw_px(4) - sz.cy, s, gray);
        }
    }

    /* 目標（赤い破線） */
    if (goal >= ymin && goal <= ymax) {
        COLORREF red = RGB(217, 51, 51);
        int y = y_for(goal, ymin, ymax, &plot);
        SIZE sz = text_size(dc, tc_str(TS_CHART_GOAL));
        pen = dash_pen(red, tw_px(1) > 1 ? tw_px(1) : 1, 6, 4);
        old = (HPEN)SelectObject(dc, pen);
        MoveToEx(dc, plot.left, y, NULL);
        LineTo(dc, plot.right, y);
        SelectObject(dc, old);
        DeleteObject(pen);
        text_at(dc, plot.right - sz.cx - tw_px(2), y - sz.cy - 1, tc_str(TS_CHART_GOAL), red);
    }

    /* 移動平均（破線） */
    if (show_avg && ch.n >= 2) {
        pen = dash_pen(RGB(255, 128, 0), tw_px(2) > 1 ? tw_px(2) - 1 : 1, 4, 3);
        old = (HPEN)SelectObject(dc, pen);
        for (i = 0; i < ch.n; i++) {
            int x = x_for(i, ch.n, &plot), y = y_for(ch.pts[i].cpm_average, ymin, ymax, &plot);
            if (i == 0) {
                MoveToEx(dc, x, y, NULL);
            } else {
                LineTo(dc, x, y);
            }
        }
        SelectObject(dc, old);
        DeleteObject(pen);
    }

    /* 値の折れ線と点 */
    pen = solid_pen(color, tw_px(2));
    old = (HPEN)SelectObject(dc, pen);
    {
        int started = 0;
        for (i = 0; i < ch.n; i++) {
            double val = (field == 0) ? ch.pts[i].cpm : ch.pts[i].accuracy;
            int x, y;
            if (val < 0) {
                continue;   /* 値がない点は飛ばす */
            }
            x = x_for(i, ch.n, &plot);
            y = y_for(val, ymin, ymax, &plot);
            if (!started) {
                MoveToEx(dc, x, y, NULL);
                started = 1;
            } else {
                LineTo(dc, x, y);
            }
        }
    }
    SelectObject(dc, old);
    DeleteObject(pen);
    if (ch.n <= 60) {
        HBRUSH br = CreateSolidBrush(color);
        HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, GetStockObject(NULL_PEN));
        int r = tw_px(3);
        for (i = 0; i < ch.n; i++) {
            double val = (field == 0) ? ch.pts[i].cpm : ch.pts[i].accuracy;
            int x, y;
            if (val < 0) {
                continue;
            }
            x = x_for(i, ch.n, &plot);
            y = y_for(val, ymin, ymax, &plot);
            Ellipse(dc, x - r, y - r, x + r + 1, y + r + 1);
        }
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(br);
    }
}

static void chart_render(HDC dc, RECT b)
{
    double max_cpm = 0.0, min_acc = 100.0;
    size_t i;

    FillRect(dc, &b, GetSysColorBrush(COLOR_WINDOW));
    {
        HBRUSH frame = CreateSolidBrush(RGB(204, 204, 204));
        FrameRect(dc, &b, frame);
        DeleteObject(frame);
    }
    SetBkMode(dc, TRANSPARENT);

    if (ch.n == 0) {
        wchar_t *w = tw_u2w(ch.message != NULL ? ch.message : "");
        if (w != NULL) {
            SelectObject(dc, ch.message_font);
            SetTextColor(dc, RGB(128, 128, 128));
            DrawTextW(dc, w, -1, &b, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            free(w);
        }
        return;
    }

    /* 目標も範囲に入れる */
    if (ch.goal_cpm > max_cpm) {
        max_cpm = ch.goal_cpm;
    }
    if (ch.goal_acc >= 0 && ch.goal_acc < min_acc) {
        min_acc = ch.goal_acc;
    }
    for (i = 0; i < ch.n; i++) {
        if (ch.pts[i].cpm > max_cpm) {
            max_cpm = ch.pts[i].cpm;
        }
        if (ch.pts[i].cpm_average > max_cpm) {
            max_cpm = ch.pts[i].cpm_average;
        }
        if (ch.pts[i].accuracy >= 0 && ch.pts[i].accuracy < min_acc) {
            min_acc = ch.pts[i].accuracy;
        }
    }
    /* 入力速度は 0 から、正確性は最低値の少し下から 100% まで */
    {
        /* 上端は目盛り間隔の倍数に切り上げ、最上段にも数値が付くようにする */
        double cpm_raw = (max_cpm <= 0) ? 10.0 : max_cpm * 1.1;
        double cpm_step = nice_step(cpm_raw, 4);
        double cpm_top = ceil(cpm_raw / cpm_step) * cpm_step;
        double acc_bottom = floor((min_acc - 5.0) / 10.0) * 10.0;
        int half = (b.bottom - b.top) / 2;
        RECT top = b, bottom = b;
        if (acc_bottom < 0) {
            acc_bottom = 0;
        }
        if (acc_bottom > 90) {
            acc_bottom = 90;
        }
        top.bottom = b.top + half;
        bottom.top = b.top + half;
        draw_plot(dc, top, tc_str(TS_CHART_SPEED), "", 0, cpm_top, 0, 1, RGB(38, 115, 217), ch.goal_cpm);
        draw_plot(dc, bottom, tc_str(TS_ACCURACY), "%", acc_bottom, 100, 1, 0, RGB(51, 158, 89), ch.goal_acc);
    }
}

static LRESULT CALLBACK chart_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps), mem;
        RECT rc;
        HBITMAP bmp;
        HGDIOBJ old;

        GetClientRect(h, &rc);
        mem = CreateCompatibleDC(dc);
        bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        old = SelectObject(mem, bmp);
        chart_render(mem, rc);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(h, &ps);
        return 0;
    }
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void chart_set(const tc_trend_point *pts, size_t n, const char *message)
{
    free(ch.pts);
    ch.pts = NULL;
    ch.n = 0;
    if (pts != NULL && n > 0) {
        ch.pts = (tc_trend_point *)malloc(n * sizeof(tc_trend_point));
        if (ch.pts != NULL) {
            memcpy(ch.pts, pts, n * sizeof(tc_trend_point));
            ch.n = n;
        }
    }
    free(ch.message);
    ch.message = sfmt("%s", message != NULL ? message : "");
    InvalidateRect(hs.chart, NULL, FALSE);
}

static void chart_goal(double cpm, double acc)
{
    ch.goal_cpm = cpm;
    ch.goal_acc = acc;
    InvalidateRect(hs.chart, NULL, FALSE);
}

/* ---- 履歴ウィンドウ ---- */

static const tc_history_condition *selected_condition(void)
{
    int idx = (int)SendMessageW(hs.cond_combo, CB_GETCURSEL, 0, 0);
    if (idx <= 0 || (size_t)idx > hs.ncond) {
        return NULL;
    }
    return &hs.conds[idx - 1];
}

/* 条件の一覧を読み直す（選択はできるだけ保つ） */
static void reload_conditions(void)
{
    wchar_t keep[512];
    int sel = (int)SendMessageW(hs.cond_combo, CB_GETCURSEL, 0, 0), found = CB_ERR;
    size_t i;

    keep[0] = 0;
    if (sel != CB_ERR && SendMessageW(hs.cond_combo, CB_GETLBTEXTLEN, (WPARAM)sel, 0) < 511) {
        SendMessageW(hs.cond_combo, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)keep);
    }
    tc_history_free(hs.conds);
    hs.conds = NULL;
    hs.ncond = 0;
    if (hs.h != NULL) {
        tc_history_conditions(hs.h, &hs.conds, &hs.ncond);
    }

    SendMessageW(hs.cond_combo, CB_RESETCONTENT, 0, 0);
    {
        wchar_t *w = tw_u2w(tc_str(TS_HIST_ALL_RECORDS));
        SendMessageW(hs.cond_combo, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
    }
    for (i = 0; i < hs.ncond; i++) {
        const tc_history_condition *c = &hs.conds[i];
        char pn[32];
        char *s;
        wchar_t *w;
        practice_name(pn, sizeof(pn), c->practice, c->time_limit_ms);
        s = sfmt(tc_str(TS_HIST_CONDITION_ITEM), c->genre, pn, judge_name(c->judge), (int)c->sessions);
        w = tw_u2w(s);
        SendMessageW(hs.cond_combo, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
        free(s);
    }
    /* 前回の選択を復元。なければ最近練習した条件を選ぶ */
    if (keep[0] != 0) {
        found = (int)SendMessageW(hs.cond_combo, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)keep);
    }
    SendMessageW(hs.cond_combo, CB_SETCURSEL, (WPARAM)((found != CB_ERR) ? found : (hs.ncond > 0 ? 1 : 0)), 0);
}

/* 選んだ条件の問題セットの目標を表示する（「すべての記録」では設定できない） */
static void reload_goal(void)
{
    const tc_history_condition *cond = selected_condition();
    tc_goal g;
    BOOL ok = (cond != NULL && hs.h != NULL);
    char buf[32];

    EnableWindow(hs.goal_cpm, ok);
    EnableWindow(hs.goal_acc, ok);
    EnableWindow(hs.goal_btn, ok);
    SetWindowTextW(hs.goal_cpm, L"");
    SetWindowTextW(hs.goal_acc, L"");
    chart_goal(-1.0, -1.0);
    if (!ok || tc_history_get_goal(hs.h, cond->set_id, &g) != TC_OK) {
        return;
    }
    if (g.has_cpm) {
        snprintf(buf, sizeof(buf), "%g", g.cpm);
        tw_set_text(hs.goal_cpm, buf);
    }
    if (g.has_accuracy) {
        snprintf(buf, sizeof(buf), "%g", g.accuracy);
        tw_set_text(hs.goal_acc, buf);
    }
    chart_goal(g.has_cpm ? g.cpm : -1.0, g.has_accuracy ? g.accuracy : -1.0);
}

static void fill_list(const tc_history_row *rows, size_t n)
{
    size_t i;

    SendMessageW(hs.list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(hs.list, LVM_DELETEALLITEMS, 0, 0);
    for (i = 0; i < n; i++) {
        const tc_history_row *r = &rows[i];
        char buf[64];
        double v;
        int row = (int)i;

        tw_list_set(hs.list, row, 0, r->local_time);
        tw_list_set(hs.list, row, 1, r->genre);
        practice_name(buf, sizeof(buf), r->practice, r->time_limit_ms);
        tw_list_set(hs.list, row, 2, buf);
        tw_list_set(hs.list, row, 3, judge_name(r->judge));
        v = tc_stats_speed_cpm(&r->stats);
        if (v < 0) {
            snprintf(buf, sizeof(buf), "-");
        } else {
            snprintf(buf, sizeof(buf), "%.1f", v);
        }
        tw_list_set(hs.list, row, 4, buf);
        v = tc_stats_accuracy(&r->stats);
        if (v < 0) {
            snprintf(buf, sizeof(buf), "-");
        } else {
            snprintf(buf, sizeof(buf), "%.1f%%", v);
        }
        tw_list_set(hs.list, row, 5, buf);
        snprintf(buf, sizeof(buf), tc_str(TS_SECONDS_0), (double)r->stats.elapsed_ms / 1000.0);
        tw_list_set(hs.list, row, 6, buf);
        snprintf(buf, sizeof(buf), "%u", (unsigned)r->stats.completed);
        tw_list_set(hs.list, row, 7, buf);
        snprintf(buf, sizeof(buf), "%u", (unsigned)r->stats.misses);
        tw_list_set(hs.list, row, 8, buf);
    }
    SendMessageW(hs.list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hs.list, NULL, TRUE);
}

static void reload_data(void)
{
    const tc_history_condition *cond = selected_condition();
    tc_history_totals tot;
    tc_trend_point *pts = NULL;
    tc_history_row *rows = NULL;
    size_t n = 0;

    if (hs.h == NULL) {
        tw_set_text(hs.totals, tc_str(TS_HIST_CANNOT_OPEN));
        chart_set(NULL, 0, "");
        return;
    }

    /* 累計（練習量。技能の向上とは分けて表示する） */
    if (tc_history_get_totals(hs.h, cond, &tot) == TC_OK) {
        char dur[32], chars[48];
        char *s;
        duration_text(dur, sizeof(dur), tot.elapsed_ms);
        grouped(chars, tot.correct_chars);
        s = sfmt(tc_str(TS_HIST_TOTALS),
                 (cond != NULL) ? tc_str(TS_HIST_THIS_CONDITION) : tc_str(TS_HIST_ALL), (int)tot.sessions, dur, chars);
        tw_set_text(hs.totals, s);
        free(s);
    }

    reload_goal();

    /* 成長曲線 */
    if (cond == NULL) {
        chart_set(NULL, 0, tc_str(TS_HIST_CHART_PICK));
    } else {
        int period = (int)SendMessageW(hs.period_combo, CB_GETCURSEL, 0, 0);
        tc_history_trend(hs.h, cond, (tc_period)(period < 0 ? 0 : period), &pts, &n);
        chart_set(pts, n, tc_str(TS_HIST_CHART_EMPTY));
        tc_history_free(pts);
    }

    /* 一覧 */
    n = 0;
    tc_history_list(hs.h, cond, LIST_LIMIT, &rows, &n);
    fill_list(rows, n);
    tc_history_free(rows);
}

/*
 * 数字の欄を読む。全角の数字も受け付ける。
 * 空欄なら 0、数字なら 1、数字でなければ -1 を返す。
 */
static int read_number(HWND e, double *out)
{
    int n = GetWindowTextLengthW(e), i, j = 0;
    wchar_t *w = (wchar_t *)malloc(((size_t)n + 1) * sizeof(wchar_t));
    char buf[64], *end;

    if (w == NULL) {
        return -1;
    }
    GetWindowTextW(e, w, n + 1);
    for (i = 0; w[i] != 0 && j < (int)sizeof(buf) - 1; i++) {
        wchar_t c = w[i];
        if (c >= 0xFF10 && c <= 0xFF19) {
            c = (wchar_t)(L'0' + (c - 0xFF10));
        } else if (c == 0xFF0E) {
            c = L'.';
        }
        if (c == L' ' || c == 0x3000 || c == L'\t') {
            continue;
        }
        if (c > 0x7F) {
            free(w);
            return -1;
        }
        buf[j++] = (char)c;
    }
    buf[j] = '\0';
    free(w);
    if (j == 0) {
        return 0;
    }
    *out = strtod(buf, &end);
    return (*end == '\0') ? 1 : -1;
}

static void set_status(const char *s)
{
    tw_set_text(hs.status, s);
}

/* 目標を保存する。空欄はその目標なし */
static void save_goal(void)
{
    const tc_history_condition *cond = selected_condition();
    tc_goal g;
    int rc, ra;

    if (cond == NULL || hs.h == NULL) {
        return;
    }
    memset(&g, 0, sizeof(g));
    rc = read_number(hs.goal_cpm, &g.cpm);
    ra = read_number(hs.goal_acc, &g.accuracy);
    g.has_cpm = (rc == 1);
    g.has_accuracy = (ra == 1);
    if (rc < 0 || ra < 0 ||
        (g.has_cpm && (g.cpm <= 0 || g.cpm > 2000)) || (g.has_accuracy && (g.accuracy <= 0 || g.accuracy > 100))) {
        {
            char *s = sfmt(tc_str(TS_GOAL_INVALID));   /* 表の文字列は %% を含むので書式を通す */
            set_status(s);
            free(s);
        }
        return;
    }
    if (tc_history_set_goal(hs.h, cond->set_id, &g) == TC_OK) {
        char *s = sfmt(tc_str(TS_GOAL_SAVED), cond->genre);
        set_status(s);
        free(s);
    } else {
        set_status(tc_str(TS_GOAL_SAVE_FAILED));
    }
    reload_goal();
}

/* 保存先を選ばせる（UTF-8 のパスを返す。キャンセルなら NULL） */
static char *ask_save_path(const char *default_name, const char *filter, const wchar_t *ext)
{
    OPENFILENAMEW ofn;
    wchar_t file[MAX_PATH * 2];
    wchar_t *wf = tw_u2w(filter), *wn = tw_u2w(default_name), *p;
    char *result = NULL;

    if (wf == NULL || wn == NULL) {
        free(wf);
        free(wn);
        return NULL;
    }
    /* 「説明|*.csv|」の | を区切りの NUL にする */
    for (p = wf; *p != 0; p++) {
        if (*p == L'|') {
            *p = 0;
        }
    }
    lstrcpynW(file, wn, MAX_PATH);
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hs.win;
    ofn.lpstrFilter = wf;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH * 2;
    ofn.lpstrDefExt = ext;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (GetSaveFileNameW(&ofn)) {
        result = tw_w2u(file, -1);
    }
    free(wf);
    free(wn);
    return result;
}

static void export_history(int json)
{
    char date[16], *name, *path;
    time_t now = time(NULL);
    tc_status st;

    if (hs.h == NULL) {
        return;
    }
    strftime(date, sizeof(date), "%Y%m%d", localtime(&now));
    name = sfmt("typing_history_%s.%s", date, json ? "json" : "csv");
    path = json ? ask_save_path(name, tc_str(TS_FILTER_JSON), L"json")
                : ask_save_path(name, tc_str(TS_FILTER_CSV), L"csv");
    free(name);
    if (path == NULL) {
        return;
    }
    st = json ? tc_history_export_json(hs.h, path) : tc_history_export_csv(hs.h, path);
    if (st == TC_OK) {
        char *s = sfmt(tc_str(TS_EXPORTED), path);
        set_status(s);
        free(s);
    } else {
        char *s = sfmt(tc_str(TS_EXPORT_FAILED), tc_status_message(st));
        set_status(s);
        free(s);
    }
    free(path);
}

static LRESULT CALLBACK history_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_COND:
        case ID_PERIOD:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                set_status("");
                reload_data();
            }
            return 0;
        case ID_GOAL_SAVE:
        case IDOK:   /* 目標の欄で Enter */
            save_goal();
            return 0;
        case ID_CSV:
            export_history(0);
            return 0;
        case ID_JSON:
            export_history(1);
            return 0;
        case IDCANCEL:   /* Esc */
            ShowWindow(h, SW_HIDE);
            return 0;
        }
        break;
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, ((HWND)lp == hs.status) ? RGB(110, 110, 110) : GetSysColor(COLOR_WINDOWTEXT));
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    }
    case WM_CLOSE:
        ShowWindow(h, SW_HIDE);   /* 閉じても次に開くときに使う */
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void build(void)
{
    const char *const cols[] = {
        tc_str(TS_COL_TIME), tc_str(TS_LABEL_GENRE), tc_str(TS_LABEL_PRACTICE), tc_str(TS_LABEL_JUDGE), tc_str(TS_COL_SPEED), tc_str(TS_ACCURACY), tc_str(TS_COL_ELAPSED), tc_str(TS_COL_COMPLETED), tc_str(TS_COL_MISSES)
    };
    static const int widths[] = { 136, 104, 88, 106, 92, 64, 56, 44, 56 };
    static const int right[] = { 0, 0, 0, 0, 1, 1, 1, 1, 1 };
    const char *const periods[] = { tc_str(TS_PERIOD_EACH), tc_str(TS_PERIOD_DAY), tc_str(TS_PERIOD_WEEK), tc_str(TS_PERIOD_MONTH) };
    WNDCLASSEXW wc;
    HWND w;
    int i;

    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = chart_proc;
    wc.hInstance = hs.inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.lpszClassName = CHART_CLASS;
    RegisterClassExW(&wc);
    ch.goal_cpm = -1.0;
    ch.goal_acc = -1.0;
    ch.title_font = tw_font((const wchar_t *const[]){ L"Meiryo UI", L"Yu Gothic UI", L"MS UI Gothic", NULL }, 14, 0);
    ch.small_font = tw_font((const wchar_t *const[]){ L"Meiryo UI", L"Yu Gothic UI", L"MS UI Gothic", NULL }, 11, 0);
    ch.message_font = tw_font((const wchar_t *const[]){ L"Meiryo UI", L"Yu Gothic UI", L"MS UI Gothic", NULL }, 14, 0);

    w = hs.win = tw_tool_window(hs.inst, HISTORY_CLASS, history_proc, hs.owner, tc_str(TS_HIST_TITLE), 840, 640);

    /* 条件と期間 */
    tw_child(w, L"STATIC", tc_str(TS_HIST_CONDITION), SS_LEFT, 0, hs.ui, 20, 20, 40, 20);
    hs.cond_combo = tw_child(w, WC_COMBOBOXW, "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_COND,
                             hs.ui, 60, 16, 470, 300);
    tw_child(w, L"STATIC", tc_str(TS_HIST_PERIOD), SS_LEFT, 0, hs.ui, 550, 20, 40, 20);
    hs.period_combo = tw_child(w, WC_COMBOBOXW, "", CBS_DROPDOWNLIST | WS_TABSTOP, ID_PERIOD,
                               hs.ui, 590, 16, 230, 200);
    for (i = 0; i < 4; i++) {
        wchar_t *t = tw_u2w(periods[i]);
        SendMessageW(hs.period_combo, CB_ADDSTRING, 0, (LPARAM)t);
        free(t);
    }
    SendMessageW(hs.period_combo, CB_SETCURSEL, 0, 0);

    /* 累計と目標（問題セットごと） */
    hs.totals = tw_child(w, L"STATIC", "", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, hs.ui, 20, 54, 470, 20);
    tw_child(w, L"STATIC", tc_str(TS_HIST_GOAL_SPEED), SS_RIGHT, 0, hs.ui, 494, 54, 116, 20);
    hs.goal_cpm = tw_child(w, L"EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, 0, hs.ui, 614, 50, 52, 24);
    tw_child(w, L"STATIC", tc_str(TS_ACCURACY), SS_RIGHT, 0, hs.ui, 668, 54, 58, 20);
    hs.goal_acc = tw_child(w, L"EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, 0, hs.ui, 730, 50, 40, 24);
    hs.goal_btn = tw_child(w, L"BUTTON", tc_str(TS_HIST_GOAL_SET), BS_PUSHBUTTON | WS_TABSTOP, ID_GOAL_SAVE, hs.ui, 774, 49, 50, 26);

    /* 成長曲線 */
    hs.chart = CreateWindowExW(0, CHART_CLASS, L"", WS_CHILD | WS_VISIBLE,
                               tw_px(20), tw_px(84), tw_px(800), tw_px(260), w, NULL, hs.inst, NULL);

    /* 履歴一覧 */
    hs.list = tw_list(w, hs.ui, 20, 354, 800, 232, cols, widths, right, 9);

    /* 書き出し */
    tw_child(w, L"BUTTON", tc_str(TS_EXPORT_CSV), BS_PUSHBUTTON | WS_TABSTOP, ID_CSV, hs.ui, 20, 600, 160, 28);
    tw_child(w, L"BUTTON", tc_str(TS_EXPORT_JSON), BS_PUSHBUTTON | WS_TABSTOP, ID_JSON, hs.ui, 188, 600, 160, 28);
    hs.status = tw_child(w, L"STATIC", "", SS_LEFT | SS_NOPREFIX | SS_PATHELLIPSIS, 0, hs.small,
                         360, 606, 460, 18);
}

void tw_history_init(HINSTANCE inst, HWND owner, tc_history *h, HFONT ui, HFONT small)
{
    hs.inst = inst;
    hs.owner = owner;
    hs.h = h;
    hs.ui = ui;
    hs.small = small;
}

void tw_history_show(void)
{
    int first = (hs.win == NULL);
    if (first) {
        build();
    }
    reload_conditions();
    reload_data();
    if (!IsWindowVisible(hs.win)) {
        set_status("");
        tw_center_on(hs.win, hs.owner);
        ShowWindow(hs.win, SW_SHOW);
    }
    if (IsIconic(hs.win)) {
        ShowWindow(hs.win, SW_RESTORE);
    }
    SetForegroundWindow(hs.win);
    if (first) {
        SetFocus(hs.cond_combo);
    }
}

void tw_history_reload_if_visible(void)
{
    if (hs.win != NULL && IsWindowVisible(hs.win)) {
        reload_conditions();
        reload_data();
    }
}

/* 補助ウィンドウ（クラス名が TCTool で始まる）の Tab・Enter・Esc を処理する */
int tw_windows_message(MSG *m)
{
    HWND root;
    wchar_t cls[32];

    if (m->hwnd == NULL) {
        return 0;
    }
    root = GetAncestor(m->hwnd, GA_ROOT);
    if (root == NULL || GetClassNameW(root, cls, 32) == 0 || wcsncmp(cls, L"TCTool", 6) != 0) {
        return 0;
    }
    return IsDialogMessageW(root, m) ? 1 : 0;
}
