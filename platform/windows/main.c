/*
 * main.c - Windows 版の練習画面
 *
 * 判定・計測・記録はすべて共通コアで行い、ここでは表示と入力の受け渡しだけを行う。
 * 画面の構成と動きは Mac 版（platform/macos/TCController.m）に合わせる。
 */
#include "tc_win_util.h"
#include "tc_win_text.h"
#include "tc_win_keyboard.h"
#include "tc_win_windows.h"
#include "resource.h"

#include <commctrl.h>
#include <shlobj.h>

#include "tc_history.h"
#include "tc_keyboard.h"
#include "tc_problemset.h"
#include "tc_session.h"
#include "tc_utf8.h"
#include "tc_version.h"
#include "tc_weak.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN64
#define TC_PLATFORM "windows-x86_64"
#else
#define TC_PLATFORM "windows-x86"
#endif

/* 画面の配置（96dpi での値。Mac 版と同じ寸法） */
#define CLIENT_W       800
#define BOTTOM_H       124   /* 結果とボタンの行 */
#define PROBLEM_TOP    58    /* 上端から問題文の上端まで */
#define PROBLEM_MAX_H  136
#define NOTE_LINES     2     /* 説明は2行まで */
#define CONTENT_W      760
#define INPUT_H        84
#define REVIEW_H       36
#define KEYBOARD_H     210   /* キーボードの入れ物の高さ（出し入れで 0〜この値） */

#define WEAK_DAYS      30    /* 苦手克服で参照する期間（日） */

/* 練習方式・判定方式（選択肢の並び順） */
enum { PRACTICE_FREE = 0, PRACTICE_ONE_MINUTE = 1, PRACTICE_WEAK = 2 };
enum { JUDGE_STRICT = 0, JUDGE_FREE = 1 };

/* 部品の番号 */
enum {
    ID_GENRE = 100, ID_PRACTICE, ID_JUDGE, ID_START, ID_STOP,
    ID_KEYBOARD_BTN, ID_REVIEW, ID_HISTORY, ID_WEAK,
    /* メニュー */
    IDM_HISTORY = 200, IDM_WEAK, IDM_KEYBOARD, IDM_JIS, IDM_US, IDM_ADD, IDM_FOLDER, IDM_EXIT, IDM_ABOUT,
    ID_TIMER = 1, ID_ANIM = 2
};

/* 問題TXT */
typedef struct {
    wchar_t *path;     /* フルパス */
    char    *set_id;   /* 問題セットID（UTF-8） */
    char    *name;     /* 表示名（UTF-8） */
    int      measured; /* 高さを測ったか */
    int      region;   /* 問題文と説明に必要な高さ（画素） */
    int      notes;    /* 説明があるか */
} genre;

static struct {
    HINSTANCE inst;
    HWND win;
    HWND genre_label, genre_combo, practice_label, practice_combo, judge_label, judge_combo;
    HWND start_btn, stop_btn;
    HWND problem_panel, input_box, review_panel, status_label, result_label;
    HWND keyboard_view, keyboard_btn, review_btn, history_btn, weak_btn;
    HMENU menu, practice_menu;
    HACCEL accel;

    /* キーボード */
    const tc_keyboard *kb;
    int kb_shown;       /* 表示する設定か */
    int kb_cur;         /* 今の入れ物の高さ（96dpi。出し入れの途中はその途中の値） */

    /* 今回のおさらい（完了した問題と説明） */
    char **rv_text, **rv_note;
    size_t review_count;
    HWND review_win, review_list;

    HFONT ui_font, problem_jp, problem_jp_small, problem_mono, note_font;
    HFONT input_mono, input_jp, review_small, review_mono, review_bold, review_note;

    genre *genres;
    int    genre_count;

    int region;         /* 問題文＋説明の領域の高さ（画素） */
    int set_has_notes;

    /* 練習 */
    tc_problemset problems;
    int        problems_loaded;
    tc_session *session;
    size_t    *order;
    size_t     order_pos;
    double    *weights;
    size_t     current;
    int        last_miss;
    int        ascii;
    int        genre_index;
    int64_t    started_unix;

    tc_history *history;
    char       *history_error;   /* 開けなかった理由（UTF-8） */
} app;

/* ---- 文字列の組み立て ---- */

/* 書式付きで UTF-8 の文字列を作る（呼び出し側で free する） */
static char *fmt(const char *f, ...)
{
    va_list ap;
    int n;
    char *s;

    va_start(ap, f);
    n = vsnprintf(NULL, 0, f, ap);
    va_end(ap);
    if (n < 0) {
        return NULL;
    }
    s = (char *)malloc((size_t)n + 1);
    if (s == NULL) {
        return NULL;
    }
    va_start(ap, f);
    vsnprintf(s, (size_t)n + 1, f, ap);
    va_end(ap);
    return s;
}

/* s に t を足す（s は free され、新しい文字列を返す） */
static char *cat(char *s, const char *t)
{
    size_t a = (s != NULL) ? strlen(s) : 0, b = strlen(t);
    char *r = (char *)realloc(s, a + b + 1);
    if (r == NULL) {
        return s;
    }
    memcpy(r + a, t, b + 1);
    return r;
}

/* ---- 保存場所 ---- */

/* %APPDATA%\TypingApp（なければ作る）。sub があればその下 */
static wchar_t *data_dir(const wchar_t *sub)
{
    wchar_t base[MAX_PATH];
    wchar_t *dir;
    size_t n;

    if (SHGetFolderPathW(NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, base) != S_OK) {
        return NULL;
    }
    n = wcslen(base) + 32 + (sub != NULL ? wcslen(sub) : 0);
    dir = (wchar_t *)malloc(n * sizeof(wchar_t));
    if (dir == NULL) {
        return NULL;
    }
    swprintf(dir, n, L"%ls\\TypingApp", base);
    CreateDirectoryW(dir, NULL);
    if (sub != NULL) {
        wcscat(dir, L"\\");
        wcscat(dir, sub);
        CreateDirectoryW(dir, NULL);
    }
    return dir;
}

static void open_history(void)
{
    wchar_t *dir = data_dir(NULL);
    wchar_t path[MAX_PATH + 64];
    char *u;
    tc_status st;

    if (dir == NULL) {
        app.history_error = fmt("履歴の保存場所が見つかりません。");
        return;
    }
    swprintf(path, sizeof(path) / sizeof(path[0]), L"%ls\\history.sqlite3", dir);
    free(dir);
    u = tw_w2u(path, -1);
    st = tc_history_open(&app.history, u);
    free(u);
    if (st != TC_OK) {
        app.history = NULL;
        app.history_error = fmt("履歴を開けませんでした（%s）。練習結果は保存されません。", tc_status_message(st));
    }
}

/* 設定（キーボード配列・表示）を読む。保存場所はすべての版で共通の履歴データベース */
static void load_settings(void)
{
    char buf[16];

    app.kb = tc_keyboard_get(TC_KB_JIS);
    app.kb_shown = 1;
    if (app.history != NULL) {
        if (tc_history_get_setting(app.history, "keyboard", "jis", buf, sizeof(buf)) == TC_OK) {
            app.kb = tc_keyboard_get(tc_keyboard_from_name(buf));
        }
        if (tc_history_get_setting(app.history, "show_keyboard", "1", buf, sizeof(buf)) == TC_OK) {
            app.kb_shown = (strcmp(buf, "0") != 0);
        }
    }
    app.kb_cur = app.kb_shown ? KEYBOARD_H : 0;
}

/* ---- ジャンル ---- */

/* 「01_国語_300」→「国語」（3つ以上に分かれるときは最初と最後を除く） */
static char *genre_name(const char *base)
{
    const char *a = strchr(base, '_');
    const char *b = strrchr(base, '_');
    char *s;

    if (a == NULL || a == b) {
        return fmt("%s", base);
    }
    s = (char *)malloc((size_t)(b - a));
    if (s == NULL) {
        return NULL;
    }
    memcpy(s, a + 1, (size_t)(b - a - 1));
    s[b - a - 1] = '\0';
    return s;
}

static int cmp_wstr(const void *a, const void *b)
{
    return wcscmp(*(wchar_t *const *)a, *(wchar_t *const *)b);
}

/* フォルダ内の問題TXTを集める */
static void collect(const wchar_t *dir, int user)
{
    wchar_t pattern[MAX_PATH + 16];
    WIN32_FIND_DATAW fd;
    HANDLE f;
    wchar_t **names = NULL;
    int n = 0, cap = 0, i;

    swprintf(pattern, sizeof(pattern) / sizeof(pattern[0]), L"%ls\\*.txt", dir);
    f = FindFirstFileW(pattern, &fd);
    if (f == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') {
            continue;
        }
        if (n == cap) {
            wchar_t **nn;
            cap = cap ? cap * 2 : 16;
            nn = (wchar_t **)realloc(names, (size_t)cap * sizeof(wchar_t *));
            if (nn == NULL) {
                break;
            }
            names = nn;
        }
        names[n++] = _wcsdup(fd.cFileName);
    } while (FindNextFileW(f, &fd));
    FindClose(f);
    qsort(names, (size_t)n, sizeof(wchar_t *), cmp_wstr);

    for (i = 0; i < n; i++) {
        genre *g;
        genre *ng = (genre *)realloc(app.genres, (size_t)(app.genre_count + 1) * sizeof(genre));
        size_t len = wcslen(dir) + wcslen(names[i]) + 2;
        wchar_t *dot;
        char *base, *nm;
        if (ng == NULL) {
            break;
        }
        app.genres = ng;
        g = &app.genres[app.genre_count];
        memset(g, 0, sizeof(*g));
        g->path = (wchar_t *)malloc(len * sizeof(wchar_t));
        swprintf(g->path, len, L"%ls\\%ls", dir, names[i]);
        dot = wcsrchr(names[i], L'.');
        if (dot != NULL) {
            *dot = 0;
        }
        base = tw_w2u(names[i], -1);
        nm = genre_name(base);
        if (user) {
            g->set_id = fmt("my:%s", base);
            g->name = fmt("%s（自作）", nm);
        } else {
            g->set_id = fmt("%s", base);
            g->name = fmt("%s", nm);
        }
        free(base);
        free(nm);
        app.genre_count++;
    }
    for (i = 0; i < n; i++) {
        free(names[i]);
    }
    free(names);
}

static void find_genres(void)
{
    wchar_t exe[MAX_PATH], *p, *user;

    GetModuleFileNameW(NULL, exe, MAX_PATH);
    p = wcsrchr(exe, L'\\');
    if (p != NULL) {
        wcscpy(p, L"\\problems");
    }
    collect(exe, 0);
    user = data_dir(L"problems");
    if (user != NULL) {
        collect(user, 1);
        free(user);
    }
}

/* ---- 書体 ---- */

static const wchar_t *const UI_FACES[]   = { L"Meiryo UI", L"Yu Gothic UI", L"MS UI Gothic", NULL };
static const wchar_t *const JP_FACES[]   = { L"Meiryo", L"Yu Gothic", L"MS Gothic", NULL };
static const wchar_t *const MONO_FACES[] = { L"Consolas", L"Courier New", NULL };

static void make_fonts(void)
{
    app.ui_font          = tw_font(UI_FACES, 14, 0);
    app.problem_jp       = tw_font(JP_FACES, 26, 0);
    app.problem_jp_small = tw_font(JP_FACES, 18, 0);
    app.problem_mono     = tw_font(MONO_FACES, 22, 0);
    app.note_font        = tw_font(JP_FACES, 14, 0);
    app.input_mono       = tw_font(MONO_FACES, 18, 0);
    app.input_jp         = tw_font(JP_FACES, 18, 0);
    app.review_small     = tw_font(UI_FACES, 12, 0);
    app.review_mono      = tw_font(MONO_FACES, 13, 0);
    app.review_bold      = tw_font(JP_FACES, 13, 1);
    app.review_note      = tw_font(JP_FACES, 13, 0);
}

static HFONT problem_font(int ascii, size_t len)
{
    if (ascii) {
        return app.problem_mono;
    }
    return (len > 60) ? app.problem_jp_small : app.problem_jp;
}

static int problems_ascii(const tc_problemset *ps)
{
    size_t i, k;
    for (i = 0; i < ps->count; i++) {
        for (k = 0; k < ps->items[i].len; k++) {
            if (ps->items[i].text[k] >= 0x80) {
                return 0;
            }
        }
    }
    return 1;
}

/* 1色の文字列を測る */
static int measure(HDC dc, HFONT font, const wchar_t *s, int len, int width)
{
    tw_style st;
    unsigned char *sty = (unsigned char *)calloc((size_t)len + 1, 1);
    int h;

    memset(&st, 0, sizeof(st));
    st.font = font;
    h = tw_flow(dc, s, sty, len, &st, 1, 0, 0, width, 0, NULL, NULL);
    free(sty);
    return h;
}

static int line_height(HDC dc, HFONT font)
{
    TEXTMETRICW tm;
    HGDIOBJ old = SelectObject(dc, font);
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, old);
    return tm.tmHeight;
}

/*
 * ジャンルの問題文と説明を表示するのに必要な高さを測る。
 * 練習中に入力欄が上下に動かないよう、ジャンル内で最も高いものに合わせる。
 */
static void measure_genre(int gi)
{
    genre *g;
    tc_problemset ps;
    char *u;
    int maxp, maxn = 0, notes = 0, width = tw_px(CONTENT_W);

    if (gi < 0 || gi >= app.genre_count) {
        app.region = tw_px(40);
        app.set_has_notes = 0;
        return;
    }
    g = &app.genres[gi];
    if (!g->measured) {
        HDC dc = GetDC(app.win);
        maxp = tw_px(28);
        u = tw_w2u(g->path, -1);
        if (tc_problemset_load_file(&ps, u) == TC_OK) {
            int ascii = problems_ascii(&ps);
            size_t i;
            for (i = 0; i < ps.count; i++) {
                int len, h;
                wchar_t *w = tw_cps2w(ps.items[i].text, ps.items[i].len, &len);
                h = measure(dc, problem_font(ascii, ps.items[i].len), w, len, width);
                free(w);
                if (h > maxp) {
                    maxp = h;
                }
                if (ps.items[i].note != NULL) {
                    wchar_t *nw = tw_u2w(ps.items[i].note);
                    notes = 1;
                    h = measure(dc, app.note_font, nw, (int)wcslen(nw), width);
                    free(nw);
                    if (h > maxn) {
                        maxn = h;
                    }
                }
            }
            tc_problemset_free(&ps);
        }
        free(u);
        if (maxp > tw_px(PROBLEM_MAX_H)) {
            maxp = tw_px(PROBLEM_MAX_H);
        }
        if (maxn > line_height(dc, app.note_font) * NOTE_LINES) {
            maxn = line_height(dc, app.note_font) * NOTE_LINES;
        }
        ReleaseDC(app.win, dc);
        g->region = maxp + (notes ? tw_px(4) + maxn : 0) + tw_px(4);
        g->notes = notes;
        g->measured = 1;
    }
    app.region = g->region;
    app.set_has_notes = g->notes;
}

/* ---- 配置 ---- */

static void place(HWND h, int x, int y, int w, int hh)
{
    SetWindowPos(h, NULL, tw_px(x), tw_px(y), tw_px(w), tw_px(hh), SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
}

/*
 * 上から順に部品を並べ、ウィンドウの高さを合わせる（上端の位置は保つ）。
 *   操作の行 / 問題文と説明 / 入力欄 / 直前の問題（説明のあるジャンルだけ）/ 状態 / 結果
 */
static void relayout(void)
{
    int review = app.set_has_notes ? REVIEW_H : 0;
    int fixed = PROBLEM_TOP + 10 + INPUT_H + 6 + review + 30 + app.kb_cur + BOTTOM_H;
    int R = app.region, H, y, frame_w, frame_h, win_h;
    RECT work, wr, cr;

    /*
     * 枠・タイトル・メニューバーの厚みは、今のウィンドウと中身の大きさの差から求める
     * （メニューバーが折り返した場合も合う）
     */
    GetWindowRect(app.win, &wr);
    GetClientRect(app.win, &cr);
    frame_w = (wr.right - wr.left) - cr.right;
    frame_h = (wr.bottom - wr.top) - cr.bottom;

    /* 画面に収まらない場合は問題文の領域を縮める */
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    if (tw_px(fixed) + R + frame_h > work.bottom - work.top) {
        R = (work.bottom - work.top) - frame_h - tw_px(fixed);
        if (R < tw_px(60)) {
            R = tw_px(60);
        }
    }
    H = tw_px(fixed) + R;

    win_h = H + frame_h;
    if (cr.bottom != H || cr.right != tw_px(CLIENT_W)) {
        int top = wr.top;
        if (top + win_h > work.bottom) {
            top = work.bottom - win_h;
        }
        if (top < work.top) {
            top = work.top;
        }
        SetWindowPos(app.win, NULL, wr.left, top, tw_px(CLIENT_W) + frame_w, win_h,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }

    /* 操作の行 */
    place(app.genre_label, 20, 19, 60, 20);
    place(app.genre_combo, 80, 14, 184, 400);
    place(app.practice_label, 276, 19, 36, 20);
    place(app.practice_combo, 312, 14, 134, 200);
    place(app.judge_label, 458, 19, 36, 20);
    place(app.judge_combo, 494, 14, 154, 200);
    place(app.start_btn, 658, 12, 64, 30);
    place(app.stop_btn, 726, 12, 64, 30);

    /* 問題文と説明 */
    SetWindowPos(app.problem_panel, NULL, tw_px(20), tw_px(PROBLEM_TOP), tw_px(CONTENT_W), R,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);

    /* 入力欄・直前の問題・状態 */
    y = tw_px(PROBLEM_TOP + 10) + R;
    SetWindowPos(app.input_box, NULL, tw_px(20), y, tw_px(CONTENT_W), tw_px(INPUT_H),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    y += tw_px(INPUT_H + 6);
    ShowWindow(app.review_panel, app.set_has_notes ? SW_SHOWNA : SW_HIDE);
    SetWindowPos(app.review_panel, NULL, tw_px(20), y, tw_px(CONTENT_W), tw_px(REVIEW_H),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    y += tw_px(review);
    SetWindowPos(app.status_label, NULL, tw_px(20), y + tw_px(5), tw_px(CONTENT_W - 132), tw_px(22),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    /* キーボードの表示・非表示ボタンは状態の行の右端（隠しても見える位置） */
    SetWindowPos(app.keyboard_btn, NULL, tw_px(20 + CONTENT_W - 124), y + tw_px(1), tw_px(124), tw_px(26),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    y += tw_px(30);

    /* キーボード（入れ物の高さで出し入れする。絵は上端に合わせて描く） */
    SetWindowPos(app.keyboard_view, NULL, tw_px(20), y, tw_px(CONTENT_W), tw_px(app.kb_cur),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    ShowWindow(app.keyboard_view, app.kb_cur > 0 ? SW_SHOWNA : SW_HIDE);

    /* 結果と、練習後の操作（おさらい・履歴・苦手分析） */
    SetWindowPos(app.result_label, NULL, tw_px(20), H - tw_px(BOTTOM_H) + tw_px(4), tw_px(CONTENT_W),
                 tw_px(BOTTOM_H - 50), SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    ShowWindow(app.review_btn, app.set_has_notes ? SW_SHOWNA : SW_HIDE);
    SetWindowPos(app.review_btn, NULL, tw_px(14), H - tw_px(42), tw_px(180), tw_px(32),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    SetWindowPos(app.history_btn, NULL, tw_px(536), H - tw_px(42), tw_px(120), tw_px(32),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    SetWindowPos(app.weak_btn, NULL, tw_px(662), H - tw_px(42), tw_px(126), tw_px(32),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
    {
        RECT nc, nw, bw;
        GetClientRect(app.win, &nc);
        GetWindowRect(app.win, &nw);
        GetWindowRect(app.weak_btn, &bw);
        MapWindowPoints(NULL, app.win, (POINT *)&bw, 2);
        tw_log("配置 kb=%d 作業領域=%ld-%ld 枠=%d R=%d H=%d 窓=%ld-%ld 中身=%ldx%ld ボタン=%ld-%ld 表示=%d",
               app.kb_cur, (long)work.top, (long)work.bottom, frame_h, R, H, (long)nw.top, (long)nw.bottom,
               (long)nc.right, (long)nc.bottom, (long)bw.top, (long)bw.bottom, IsWindowVisible(app.weak_btn));
    }
    /*
     * ボタンなどの子部品も含めて描き直す。
     * （動かした部品が描き直されず、出し入れの後にボタンが消えて見えることがあったため）
     */
    RedrawWindow(app.win, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

/* ---- 表示 ---- */

static void show_message_problem(const char *msg)
{
    tw_style st;
    wchar_t *w = tw_u2w(msg);
    int len = (int)wcslen(w);
    unsigned char *sty = (unsigned char *)calloc((size_t)len + 1, 1);

    memset(&st, 0, sizeof(st));
    st.font = app.problem_jp_small;
    st.color = GetSysColor(COLOR_WINDOWTEXT);
    tw_text_set(app.problem_panel, w, sty, len, &st, 1);
    free(sty);
    free(w);
}

static void clear_text(HWND h)
{
    tw_style st;
    unsigned char sty = 0;
    memset(&st, 0, sizeof(st));
    st.font = app.ui_font;
    tw_text_set(h, L"", &sty, 0, &st, 1);
}

/* ---- キーボード ---- */

/* 練習していないとき: 指の色分けだけを表示 */
static void show_idle_keyboard(void)
{
    tw_keyboard_guide(app.keyboard_view, 0);
    tw_keyboard_caption(app.keyboard_view, "同じ色のキーは同じ指で打ちます。F と J の印がホームポジションです");
}

/* 次に押すキーを案内する（半角の問題だけ。日本語は日本語入力の打ち方が人によって違うため案内しない） */
static void update_keyboard_guide(void)
{
    const tc_problem *pr;
    size_t len = 0, prefix;

    if (app.session == NULL || !app.problems_loaded) {
        return;
    }
    if (!app.ascii) {
        tw_keyboard_guide(app.keyboard_view, 0);
        tw_keyboard_caption(app.keyboard_view,
                            "日本語の問題では次のキーは表示しません（ローマ字・かな入力で打ち方が違うため）");
        return;
    }
    pr = &app.problems.items[app.current];
    tc_session_typed(app.session, &len);
    prefix = tc_session_correct_prefix(app.session);
    if (len > prefix) {
        /* 「誤入力も残す」で誤りが残っている */
        tw_keyboard_guide(app.keyboard_view, 0);
        tw_keyboard_caption(app.keyboard_view, "誤りが残っています。Backspace（BS）で消してから続けてください");
        return;
    }
    tw_keyboard_guide(app.keyboard_view, (prefix < pr->len) ? pr->text[prefix] : 0);
}

/* 練習の終了後: 今回誤入力のあったキーを表示 */
static void show_session_keyboard(void)
{
    const tc_event *ev;
    size_t count = 0, i, n = app.kb->count;
    int *att, *mis, total = 0;
    unsigned char *lv;
    char **texts;

    if (app.session == NULL || !app.ascii) {
        show_idle_keyboard();
        return;
    }
    att = (int *)calloc(n, sizeof(int));
    mis = (int *)calloc(n, sizeof(int));
    lv = (unsigned char *)calloc(n, 1);
    texts = (char **)calloc(n, sizeof(char *));
    if (att == NULL || mis == NULL || lv == NULL || texts == NULL) {
        free(att);
        free(mis);
        free(lv);
        free(texts);
        show_idle_keyboard();
        return;
    }
    ev = tc_session_events(app.session, &count);
    for (i = 0; i < count; i++) {
        size_t key;
        int shift;
        if (ev[i].kind == TC_EV_CHAR && ev[i].expected != 0 &&
            tc_keyboard_lookup(app.kb, ev[i].expected, &key, &shift)) {
            att[key]++;
            if (!ev[i].correct) {
                mis[key]++;
                total++;
            }
        }
    }
    for (i = 0; i < n; i++) {
        lv[i] = (unsigned char)(mis[i] > 0 ? TC_LEVEL_WEAK : att[i] > 0 ? TC_LEVEL_GOOD : TC_LEVEL_NODATA);
        if (mis[i] > 0) {
            texts[i] = fmt("x%d", mis[i]);
        }
    }
    tw_keyboard_levels(app.keyboard_view, lv, (const char *const *)texts, 0);
    tw_keyboard_caption(app.keyboard_view, total > 0
                        ? "今回の練習：赤いキーで誤入力がありました（数字は回数）。緑は誤入力なし"
                        : "今回の練習：誤入力はありませんでした");
    for (i = 0; i < n; i++) {
        free(texts[i]);
    }
    free(texts);
    free(att);
    free(mis);
    free(lv);
}

/* ▼ は開いている、▶ は閉じている（押すと開く） */
static void update_keyboard_button(void)
{
    tw_set_text(app.keyboard_btn, app.kb_shown ? "キーボード ▼" : "キーボード ▶");
    CheckMenuItem(app.menu, IDM_KEYBOARD, app.kb_shown ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(app.menu, IDM_JIS, app.kb == tc_keyboard_get(TC_KB_JIS) ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(app.menu, IDM_US, app.kb == tc_keyboard_get(TC_KB_US) ? MF_CHECKED : MF_UNCHECKED);
}

static void relayout(void);

/* 出し入れのアニメーション */
#define ANIM_MS 200.0
static int anim_from;
static uint64_t anim_start;

/* キーボードの表示・非表示（入れ物の高さを少しずつ変え、引き出しのように出し入れする） */
static void toggle_keyboard(void)
{
    app.kb_shown = !app.kb_shown;
    if (app.history != NULL) {
        tc_history_set_setting(app.history, "show_keyboard", app.kb_shown ? "1" : "0");
    }
    update_keyboard_button();
    anim_from = app.kb_cur;
    anim_start = tw_now_ms();
    SetTimer(app.win, ID_ANIM, 10, NULL);
}

/* 経過時間から高さを決める（描画が遅れても全体の時間は変わらない）。最後はゆっくり止める */
static void animate_keyboard(void)
{
    int target = app.kb_shown ? KEYBOARD_H : 0;
    double t = (double)(tw_now_ms() - anim_start) / ANIM_MS, e;

    if (t >= 1.0) {
        t = 1.0;
    }
    e = 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t);
    app.kb_cur = anim_from + (int)((target - anim_from) * e + (target > anim_from ? 0.5 : -0.5));
    if (t >= 1.0) {
        app.kb_cur = target;
        KillTimer(app.win, ID_ANIM);
    }
    relayout();
    RedrawWindow(app.win, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);   /* 1コマずつ確実に描く */
}

static void update_problem(void);

static void set_layout(tc_kb_layout layout)
{
    app.kb = tc_keyboard_get(layout);
    tw_keyboard_set(app.keyboard_view, app.kb);
    tw_weak_set_keyboard(app.kb);
    if (app.history != NULL) {
        tc_history_set_setting(app.history, "keyboard", tc_keyboard_setting_name(layout));
    }
    if (app.session != NULL) {
        update_keyboard_guide();
    } else {
        show_idle_keyboard();
    }
    update_keyboard_button();
}

/* 問題文: 入力済みは灰色、次に入力する文字は強調、誤入力直後は赤。説明はその下 */
static void update_problem(void)
{
    const tc_problem *pr;
    tw_style st[3];
    wchar_t *w, *note = NULL, *all;
    unsigned char *sty;
    int len, nlen = 0, total, i, k;
    size_t prefix;

    if (app.session == NULL || !app.problems_loaded) {
        return;
    }
    pr = &app.problems.items[app.current];
    prefix = tc_session_correct_prefix(app.session);
    if (prefix > pr->len) {
        prefix = pr->len;
    }

    memset(st, 0, sizeof(st));
    st[0].font = problem_font(app.ascii, pr->len);
    st[0].color = GetSysColor(COLOR_GRAYTEXT);
    st[1].font = st[0].font;
    st[1].color = RGB(0, 0, 0);
    st[1].has_bg = 1;
    st[1].bg = app.last_miss ? RGB(255, 153, 153) : RGB(255, 230, 102);
    st[1].underline = 1;
    st[2].font = st[0].font;
    st[2].color = GetSysColor(COLOR_WINDOWTEXT);

    /* 書式: 0 入力済み / 1 次の文字 / 2 これから / 3 説明（改行して問題文の下に置く） */
    w = tw_cps2w(pr->text, pr->len, &len);
    if (pr->note != NULL) {
        note = tw_u2w(pr->note);
        nlen = (int)wcslen(note);
    }
    total = len + (nlen > 0 ? 1 + nlen : 0);
    all = (wchar_t *)malloc(((size_t)total + 1) * sizeof(wchar_t));
    sty = (unsigned char *)malloc((size_t)total + 1);
    if (all == NULL || sty == NULL || w == NULL) {
        free(all);
        free(sty);
        free(w);
        free(note);
        return;
    }
    memcpy(all, w, (size_t)len * sizeof(wchar_t));
    /* コードポイントの位置を UTF-16 の位置に置き換えながら書式を付ける */
    for (i = 0, k = 0; i < (int)pr->len; i++) {
        int units = (pr->text[i] >= 0x10000) ? 2 : 1, u;
        unsigned char s = (i < (int)prefix) ? 0 : (i == (int)prefix) ? 1 : 2;
        for (u = 0; u < units; u++) {
            sty[k++] = s;
        }
    }
    if (nlen > 0) {
        all[len] = L'\n';
        sty[len] = 3;
        memcpy(all + len + 1, note, (size_t)nlen * sizeof(wchar_t));
        memset(sty + len + 1, 3, (size_t)nlen);
    }
    {
        tw_style st4[4];
        memcpy(st4, st, sizeof(st));
        memset(&st4[3], 0, sizeof(st4[3]));
        st4[3].font = app.note_font;
        st4[3].color = GetSysColor(COLOR_WINDOWTEXT);
        tw_text_set(app.problem_panel, all, sty, total, st4, 4);
    }
    free(all);
    free(sty);
    free(w);
    free(note);
    update_keyboard_guide();
}

/* 入力欄の内容を共通コアの状態に合わせる（誤入力は赤） */
static void update_input(void)
{
    tw_style st[2];
    const uint32_t *typed;
    const tc_problem *pr;
    wchar_t *w;
    unsigned char *sty;
    size_t len, i;
    int wl, k = 0;

    memset(st, 0, sizeof(st));
    st[0].font = app.ascii ? app.input_mono : app.input_jp;
    st[0].color = RGB(0, 0, 0);
    st[1].font = st[0].font;
    st[1].color = RGB(220, 0, 0);
    if (app.session == NULL) {
        unsigned char z = 0;
        tw_text_set(app.input_box, L"", &z, 0, st, 2);
        return;
    }
    pr = &app.problems.items[app.current];
    typed = tc_session_typed(app.session, &len);
    w = tw_cps2w(typed, len, &wl);
    sty = (unsigned char *)malloc((size_t)wl + 1);
    if (w == NULL || sty == NULL) {
        free(w);
        free(sty);
        return;
    }
    for (i = 0; i < len; i++) {
        int units = (typed[i] >= 0x10000) ? 2 : 1, u;
        unsigned char s = (i >= pr->len || typed[i] != pr->text[i]) ? 1 : 0;
        for (u = 0; u < units; u++) {
            sty[k++] = s;
        }
    }
    tw_text_set(app.input_box, w, sty, wl, st, 2);
    free(w);
    free(sty);
}

static void update_status(void)
{
    tc_stats st;
    uint32_t limit, elapsed;
    uint64_t now = tw_now_ms();
    char *t, *s;

    if (app.session == NULL) {
        return;
    }
    st = tc_session_stats(app.session);
    limit = tc_session_time_limit(app.session);
    elapsed = tc_session_elapsed_ms(app.session, now);

    if (st.attempts == 0 && st.corrections == 0) {
        t = fmt("入力を始めると計測を開始します");
    } else if (tc_session_paused(app.session, now)) {
        t = fmt("計測を止めています（%.1f 秒）。次の問題を打ち始めると再開", (double)elapsed / 1000.0);
    } else if (limit != 0) {
        /* 表示用の残り時間。終了判定は共通コアが行う */
        t = fmt("残り %.1f 秒", (double)(limit > elapsed ? limit - elapsed : 0) / 1000.0);
    } else {
        t = fmt("経過 %.1f 秒", (double)elapsed / 1000.0);
    }
    s = fmt("%s　　完了 %u 問　　誤入力 %u 回", t, (unsigned)st.completed, (unsigned)st.misses);
    tw_set_text(app.status_label, s);
    free(t);
    free(s);
}

static void clear_review(void)
{
    size_t i;
    for (i = 0; i < app.review_count; i++) {
        free(app.rv_text[i]);
        free(app.rv_note[i]);
    }
    free(app.rv_text);
    free(app.rv_note);
    app.rv_text = NULL;
    app.rv_note = NULL;
    app.review_count = 0;
    EnableWindow(app.review_btn, FALSE);
}

/* おさらい用に覚えておく（同じ問題は1回だけ） */
static void add_review(const char *text, const char *note)
{
    size_t i;
    char **t, **n;
    for (i = 0; i < app.review_count; i++) {
        if (strcmp(app.rv_text[i], text) == 0) {
            return;
        }
    }
    t = (char **)realloc(app.rv_text, (app.review_count + 1) * sizeof(char *));
    if (t == NULL) {
        return;
    }
    app.rv_text = t;
    n = (char **)realloc(app.rv_note, (app.review_count + 1) * sizeof(char *));
    if (n == NULL) {
        return;
    }
    app.rv_note = n;
    app.rv_text[app.review_count] = fmt("%s", text);
    app.rv_note[app.review_count] = fmt("%s", note);
    app.review_count++;
    EnableWindow(app.review_btn, TRUE);
}

/* 完了した問題の説明を「直前」の欄に出す */
static void note_completed(size_t idx)
{
    const tc_problem *pr = &app.problems.items[idx];
    tw_style st[3];
    wchar_t *a, *b, *c, *all;
    unsigned char *sty;
    int la, lb, lc, n;

    if (pr->note == NULL) {
        return;
    }
    add_review(pr->utf8, pr->note);
    a = tw_u2w("直前：");
    b = tw_u2w(pr->utf8);
    c = tw_u2w(pr->note);
    la = (int)wcslen(a);
    lb = (int)wcslen(b);
    lc = (int)wcslen(c);
    n = la + lb + 3 + lc;
    all = (wchar_t *)malloc(((size_t)n + 1) * sizeof(wchar_t));
    sty = (unsigned char *)malloc((size_t)n + 1);
    if (all != NULL && sty != NULL) {
        memcpy(all, a, (size_t)la * sizeof(wchar_t));
        memcpy(all + la, b, (size_t)lb * sizeof(wchar_t));
        all[la + lb] = 0x3000;      /* 全角空白 */
        all[la + lb + 1] = 0x2026;  /* … */
        all[la + lb + 2] = 0x3000;
        memcpy(all + la + lb + 3, c, (size_t)lc * sizeof(wchar_t));
        memset(sty, 0, (size_t)la);
        memset(sty + la, 1, (size_t)lb);
        memset(sty + la + lb, 2, (size_t)(3 + lc));
        memset(st, 0, sizeof(st));
        st[0].font = app.review_small;
        st[0].color = GetSysColor(COLOR_GRAYTEXT);
        st[1].font = app.ascii ? app.review_mono : app.review_bold;
        st[1].color = GetSysColor(COLOR_WINDOWTEXT);
        st[2].font = app.review_note;
        st[2].color = GetSysColor(COLOR_WINDOWTEXT);
        tw_text_set(app.review_panel, all, sty, n, st, 3);
    }
    free(all);
    free(sty);
    free(a);
    free(b);
    free(c);
}

/* ---- 練習 ---- */

static uint32_t rand32(void)
{
    return ((uint32_t)rand() << 15) ^ (uint32_t)rand();
}

/* 出題順を並べ替える（Fisher-Yates） */
static void shuffle(size_t *a, size_t n)
{
    size_t i;
    for (i = n; i > 1; i--) {
        size_t j = (size_t)(rand32() % (uint32_t)i);
        size_t t = a[i - 1];
        a[i - 1] = a[j];
        a[j] = t;
    }
}

/* [0, 1) の乱数 */
static double random01(void)
{
    return (double)(rand32() & 0x3fffffff) / 1073741824.0;
}

static void set_running(int running)
{
    EnableWindow(app.genre_combo, !running);
    EnableWindow(app.practice_combo, !running);
    EnableWindow(app.judge_combo, !running);
    EnableWindow(app.start_btn, !running && app.genre_count > 0);
    EnableWindow(app.stop_btn, running);
    tw_input_set_enabled(app.input_box, running);
    /* 練習中はジャンルの一覧を変えない */
    EnableMenuItem(app.menu, IDM_ADD, running ? MF_GRAYED : MF_ENABLED);
    if (running) {
        tw_add_hide();
    }
}

static void release_session(void)
{
    if (app.session != NULL) {
        tc_session_free(app.session);
        app.session = NULL;
    }
    if (app.problems_loaded) {
        tc_problemset_free(&app.problems);
        app.problems_loaded = 0;
    }
    free(app.order);
    app.order = NULL;
    free(app.weights);
    app.weights = NULL;
}

/* 苦手克服の準備: 直近の記録から出題の重みを作り、説明文を返す */
static char *prepare_weak(void)
{
    tc_weak_report r;
    char *names = NULL;
    uint32_t picked[8];
    size_t i, weak = 0;
    char *msg;

    app.weights = (double *)malloc(app.problems.count * sizeof(double));
    if (app.weights == NULL) {
        return fmt("");
    }
    memset(&r, 0, sizeof(r));
    if (app.history != NULL) {
        tc_weak_analyze(app.history, app.genres[app.genre_index].set_id, WEAK_DAYS, (int64_t)time(NULL), &r);
    }
    tc_weak_weights(&r, &app.problems, app.weights);

    /* 苦手・要練習の文字を誤入力率の高い順に最大 8 個 */
    while (weak < 8) {
        const tc_weak_char *best = NULL;
        for (i = 0; i < r.char_count; i++) {
            const tc_weak_char *c = &r.chars[i];
            size_t k;
            int dup = 0;
            if (tc_weak_level_of(c->attempts, c->misses) < TC_LEVEL_PRACTICE) {
                continue;
            }
            for (k = 0; k < weak; k++) {
                if (picked[k] == c->cp) {
                    dup = 1;
                }
            }
            if (dup) {
                continue;
            }
            if (best == NULL || tc_weak_rate(c->attempts, c->misses) > tc_weak_rate(best->attempts, best->misses)) {
                best = c;
            }
        }
        if (best == NULL) {
            break;
        }
        picked[weak++] = best->cp;
        if (names != NULL) {
            names = cat(names, " ");
        }
        if (best->cp == ' ') {
            names = cat(names, "スペース");
        } else {
            char buf[8];
            size_t n = tc_utf8_encode(best->cp, buf);
            buf[n] = '\0';
            names = cat(names, buf);
        }
    }
    tc_weak_report_free(&r);

    if (weak == 0) {
        msg = fmt("苦手克服：直近 %d 日の記録では、まだ苦手と判定できる文字がありません。通常と同じように出題します。",
                  WEAK_DAYS);
    } else {
        msg = fmt("苦手克服：直近 %d 日の記録から、苦手な文字（%s）を含む問題を多めに出題します。通常の問題も混ざります。",
                  WEAK_DAYS, names);
    }
    free(names);
    return msg;
}

static void start(void)
{
    int g = (int)SendMessageW(app.genre_combo, CB_GETCURSEL, 0, 0);
    int practice = (int)SendMessageW(app.practice_combo, CB_GETCURSEL, 0, 0);
    int judge = (int)SendMessageW(app.judge_combo, CB_GETCURSEL, 0, 0);
    char *intro = NULL, *u;
    tc_status st;
    size_t i;

    if (g < 0 || g >= app.genre_count) {
        return;
    }
    release_session();
    u = tw_w2u(app.genres[g].path, -1);
    st = tc_problemset_load_file(&app.problems, u);
    free(u);
    if (st != TC_OK) {
        char *m = fmt("問題を読み込めませんでした: %s", tc_status_message(st));
        tw_set_text(app.result_label, m);
        free(m);
        return;
    }
    app.problems_loaded = 1;
    app.genre_index = g;
    app.started_unix = (int64_t)time(NULL);
    app.ascii = problems_ascii(&app.problems);

    app.order = (size_t *)malloc(app.problems.count * sizeof(size_t));
    if (app.order == NULL) {
        release_session();
        return;
    }
    for (i = 0; i < app.problems.count; i++) {
        app.order[i] = i;
    }
    shuffle(app.order, app.problems.count);
    app.order_pos = 0;
    app.current = app.order[0];

    if (practice == PRACTICE_WEAK) {
        intro = prepare_weak();
        if (app.weights != NULL) {
            app.current = tc_weak_pick(app.weights, app.problems.count, random01());
        }
    }

    app.session = tc_session_new(judge == JUDGE_FREE ? TC_MODE_FREE : TC_MODE_STRICT);
    if (app.session == NULL) {
        free(intro);
        release_session();
        return;
    }
    if (practice == PRACTICE_ONE_MINUTE) {
        tc_session_set_time_limit(app.session, 60000);
    } else if (app.set_has_notes) {
        /* 説明を読む時間は計測に含めない（1分間測定では止めない） */
        tc_session_set_pause_between(app.session, 1);
    }
    tw_log("開始 ジャンル=%s 方式=%d 判定=%d 説明=%d", app.genres[g].set_id, practice, judge, app.set_has_notes);
    app.last_miss = 0;
    tc_session_set_problem(app.session, app.problems.items[app.current].text, app.problems.items[app.current].len);

    clear_text(app.review_panel);
    clear_review();
    tw_set_text(app.result_label, intro != NULL ? intro : "");
    free(intro);
    set_running(1);
    update_problem();
    update_input();
    update_status();
    SetFocus(app.input_box);
    SetTimer(app.win, ID_TIMER, 100, NULL);
}

static void next_problem(void)
{
    if (app.weights != NULL) {
        /* 苦手克服: 重みに従って選ぶ。同じ問題が続かないようにする */
        size_t prev = app.current;
        int tries;
        for (tries = 0; tries < 8; tries++) {
            app.current = tc_weak_pick(app.weights, app.problems.count, random01());
            if (app.current != prev || app.problems.count == 1) {
                break;
            }
        }
    } else {
        app.order_pos++;
        if (app.order_pos >= app.problems.count) {
            /* 一巡したら並べ替えて続ける */
            shuffle(app.order, app.problems.count);
            app.order_pos = 0;
        }
        app.current = app.order[app.order_pos];
    }
    tc_session_set_problem(app.session, app.problems.items[app.current].text, app.problems.items[app.current].len);
    app.last_miss = 0;
    tw_log("次の問題 「%s」", app.problems.items[app.current].utf8);
}

/* 目標との比較（目標がなければ空文字列） */
static char *goal_text(void)
{
    tc_goal goal;
    tc_goal_state cs, as;
    tc_stats st;
    char *s, *t;

    if (app.history == NULL ||
        tc_history_get_goal(app.history, app.genres[app.genre_index].set_id, &goal) != TC_OK) {
        return fmt("");
    }
    st = tc_session_stats(app.session);
    tc_goal_evaluate(&goal, &st, &cs, &as);
    if (cs == TC_GOAL_NONE && as == TC_GOAL_NONE) {
        return fmt("");
    }
    if (cs == TC_GOAL_SHORT || as == TC_GOAL_SHORT) {
        return fmt("\n目標：%u 秒以上の練習で判定します。", (unsigned)(TC_HISTORY_MIN_ELAPSED_MS / 1000));
    }
    s = fmt("\n目標　");
    if (cs == TC_GOAL_MET) {
        t = fmt("入力速度 %.0f 文字/分：達成！　", goal.cpm);
        s = cat(s, t);
        free(t);
    } else if (cs == TC_GOAL_NOT_MET) {
        t = fmt("入力速度 %.0f 文字/分：あと %.1f　", goal.cpm, goal.cpm - tc_stats_speed_cpm(&st));
        s = cat(s, t);
        free(t);
    }
    if (as == TC_GOAL_MET) {
        t = fmt("正確性 %.1f%%：達成！", goal.accuracy);
        s = cat(s, t);
        free(t);
    } else if (as == TC_GOAL_NOT_MET) {
        t = fmt("正確性 %.1f%%：あと %.1f%%", goal.accuracy, goal.accuracy - tc_stats_accuracy(&st));
        s = cat(s, t);
        free(t);
    }
    return s;
}

/* 練習結果を保存し、自己ベスト・前回との比較を文章で返す */
static char *save_history(void)
{
    tc_session_info info;
    tc_history_compare cmp;
    int64_t id = 0;
    tc_status st;
    tc_stats stats;
    double cur;
    char *msg, *t;

    if (app.history == NULL) {
        return fmt("%s", app.history_error != NULL ? app.history_error : "");
    }
    memset(&info, 0, sizeof(info));
    info.started_unix = app.started_unix;
    info.set_id = app.genres[app.genre_index].set_id;
    info.set_version = app.problems.version;
    info.genre = app.genres[app.genre_index].name;
    if (app.weights != NULL) {
        info.practice = "weak";
    } else {
        info.practice = (tc_session_time_limit(app.session) != 0) ? "timed" : "free";
    }
    info.input_method = "";
    info.platform = TC_PLATFORM;
    info.app_version = TC_APP_VERSION;

    st = tc_history_save(app.history, &info, app.session, &id);
    if (st == TC_ERR_EMPTY) {
        return fmt("入力がなかったため、記録は保存していません。");
    }
    if (st != TC_OK || tc_history_compare_with_past(app.history, id, &cmp) != TC_OK) {
        return fmt("記録を保存できませんでした（%s）。", tc_status_message(st == TC_OK ? TC_ERR_DB : st));
    }
    if (!cmp.eligible) {
        return fmt("記録を保存しました。%u 秒未満の練習は自己ベストの比較対象外です。",
                   (unsigned)(TC_HISTORY_MIN_ELAPSED_MS / 1000));
    }
    stats = tc_session_stats(app.session);
    cur = tc_stats_speed_cpm(&stats);
    if (cmp.is_new_best && cmp.has_best) {
        msg = fmt("自己ベスト更新（これまで %.1f 文字/分）", cmp.best_cpm);
    } else if (cmp.is_new_best) {
        msg = fmt("この条件での初めての記録です");
    } else {
        msg = fmt("自己ベスト %.1f 文字/分", cmp.best_cpm);
    }
    if (cmp.has_previous) {
        t = fmt("　　前回 %.1f 文字/分（%+.1f）", cmp.prev_cpm, cur - cmp.prev_cpm);
        msg = cat(msg, t);
        free(t);
    }
    t = goal_text();
    msg = cat(msg, t);
    free(t);
    return msg;
}

static void end_session(void)
{
    tc_stats st;
    double speed, acc;
    char *speed_t, *acc_t, *hist, *res;

    KillTimer(app.win, ID_TIMER);
    if (app.session == NULL) {
        return;
    }
    tc_session_finish(app.session, tw_now_ms());
    st = tc_session_stats(app.session);
    speed = tc_stats_speed_cpm(&st);
    acc = tc_stats_accuracy(&st);
    hist = save_history();
    show_session_keyboard();

    speed_t = (speed < 0) ? fmt("計測中（データ不足）") : fmt("%.1f 文字/分", speed);
    acc_t = (acc < 0) ? fmt("計測中（データ不足）") : fmt("%.1f %%", acc);
    res = fmt("入力速度：%s　　正確性：%s\n"
              "正しく入力した文字：%u 文字　完了：%u 問　誤入力：%u 回　訂正：%u 回　時間：%.1f 秒\n"
              "%s",
              speed_t, acc_t, (unsigned)st.correct_chars, (unsigned)st.completed, (unsigned)st.misses,
              (unsigned)st.corrections, (double)st.elapsed_ms / 1000.0, hist);
    tw_set_text(app.result_label, res);
    tw_set_text(app.status_label, "終了しました。");
    free(speed_t);
    free(acc_t);
    free(hist);
    free(res);

    release_session();
    update_input();
    show_message_problem("ジャンルと方式を選んで「開始」を押してください。");
    set_running(0);
    SetFocus(app.start_btn);
    tw_history_reload_if_visible();
    tw_weak_reload_if_visible();
}

static void tick(void)
{
    if (app.session == NULL) {
        return;
    }
    if (tc_session_finished(app.session, tw_now_ms())) {
        end_session();
        return;
    }
    {
        /* 計測を止めた・再開したときだけ記録する */
        static int was_paused = -1;
        int p = tc_session_paused(app.session, tw_now_ms());
        if (p != was_paused) {
            tw_log("  計測停止=%d 経過=%u", p, (unsigned)tc_session_elapsed_ms(app.session, tw_now_ms()));
            was_paused = p;
        }
    }
    update_status();
}

/* 入力欄から: 確定した文字列 */
static void on_commit(void *ctx, const wchar_t *s, int len)
{
    char *u;
    tc_stats before, after;
    tc_status st;

    (void)ctx;
    if (app.session == NULL) {
        return;
    }
    u = tw_w2u(s, len);
    if (u == NULL) {
        return;
    }
    before = tc_session_stats(app.session);
    st = tc_session_input_utf8(app.session, u, strlen(u), tw_now_ms());
    free(u);
    if (st == TC_ERR_STATE && tc_session_finished(app.session, tw_now_ms())) {
        end_session();
        return;
    }
    after = tc_session_stats(app.session);
    app.last_miss = (after.misses > before.misses);
    tw_log("  入力 st=%d 完了=%d 誤入力=%u 経過=%u", (int)st, tc_session_problem_done(app.session),
           (unsigned)after.misses, (unsigned)tc_session_elapsed_ms(app.session, tw_now_ms()));

    if (tc_session_problem_done(app.session)) {
        note_completed(app.current);
        next_problem();
    }
    update_problem();
    update_input();
    update_status();
}

/* 入力欄から: Backspace */
static void on_backspace(void *ctx)
{
    (void)ctx;
    if (app.session == NULL) {
        return;
    }
    tc_session_backspace(app.session, tw_now_ms());
    tw_log("  Backspace 経過=%u", (unsigned)tc_session_elapsed_ms(app.session, tw_now_ms()));
    app.last_miss = 0;
    update_problem();
    update_input();
}

static void genre_changed(void)
{
    if (app.session != NULL) {
        return;
    }
    measure_genre((int)SendMessageW(app.genre_combo, CB_GETCURSEL, 0, 0));
    clear_text(app.review_panel);
    clear_review();
    relayout();
}

/* ジャンルの一覧を苦手分析ウィンドウに渡す */
static void send_genres_to_weak(void)
{
    char **ids = (char **)calloc((size_t)app.genre_count + 1, sizeof(char *));
    char **names = (char **)calloc((size_t)app.genre_count + 1, sizeof(char *));
    int i;

    if (ids != NULL && names != NULL) {
        for (i = 0; i < app.genre_count; i++) {
            ids[i] = app.genres[i].set_id;
            names[i] = app.genres[i].name;
        }
        tw_weak_set_sets(ids, names, app.genre_count);
    }
    free(ids);
    free(names);
}

static void free_genres(genre *g, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        free(g[i].path);
        free(g[i].set_id);
        free(g[i].name);
    }
    free(g);
}

/*
 * ジャンル（問題TXT）を探し直す。changed_only なら、ファイルが増減したときだけ一覧を作り直す
 * （フォルダで直接編集したときのため。おさらいの一覧はむやみに消さない）。練習中は何もしない。
 */
static void reload_genres(int changed_only)
{
    genre *old = app.genres;
    int old_n = app.genre_count, g, i, sel = 0, same;
    char *keep = NULL;

    if (app.session != NULL || app.genre_combo == NULL) {
        return;
    }
    g = (int)SendMessageW(app.genre_combo, CB_GETCURSEL, 0, 0);
    app.genres = NULL;
    app.genre_count = 0;
    find_genres();
    same = (old_n == app.genre_count);
    for (i = 0; same && i < old_n; i++) {
        same = (wcscmp(old[i].path, app.genres[i].path) == 0);
    }
    if (same && changed_only) {
        free_genres(app.genres, app.genre_count);
        app.genres = old;
        app.genre_count = old_n;
        return;
    }
    if (g >= 0 && g < old_n) {
        keep = old[g].set_id;
        old[g].set_id = NULL;
    }
    free_genres(old, old_n);

    SendMessageW(app.genre_combo, CB_RESETCONTENT, 0, 0);
    for (i = 0; i < app.genre_count; i++) {
        wchar_t *w = tw_u2w(app.genres[i].name);
        SendMessageW(app.genre_combo, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
        if (keep != NULL && strcmp(keep, app.genres[i].set_id) == 0) {
            sel = i;
        }
    }
    if (app.genre_count == 0) {
        wchar_t *w = tw_u2w("（問題がありません）");
        SendMessageW(app.genre_combo, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
    }
    SendMessageW(app.genre_combo, CB_SETCURSEL, (WPARAM)sel, 0);
    free(keep);
    set_running(0);
    send_genres_to_weak();
    if (app.genre_count == 0) {
        show_message_problem("問題TXTが見つかりません。zip ファイルは「すべて展開」してから KeyStep.exe を開いてください（同じ場所に problems フォルダが必要です）。");
    } else {
        show_message_problem("ジャンルと方式を選んで「開始」を押してください。");
    }
    genre_changed();
}

/* 問題を追加したとき */
static void problem_added(void)
{
    reload_genres(0);
}

/* 今選んでいるジャンルの問題セットID（なければ NULL） */
static const char *current_set_id(void)
{
    int g = (int)SendMessageW(app.genre_combo, CB_GETCURSEL, 0, 0);
    return (g >= 0 && g < app.genre_count) ? app.genres[g].set_id : NULL;
}

/* ---- 今回のおさらい ---- */

static void fill_review(void)
{
    size_t i;
    SendMessageW(app.review_list, LVM_DELETEALLITEMS, 0, 0);
    for (i = 0; i < app.review_count; i++) {
        LVITEMW it;
        wchar_t *t = tw_u2w(app.rv_text[i]);
        wchar_t *n = tw_u2w(app.rv_note[i]);
        memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = (int)i;
        it.pszText = t;
        SendMessageW(app.review_list, LVM_INSERTITEMW, 0, (LPARAM)&it);
        it.iSubItem = 1;
        it.pszText = n;
        SendMessageW(app.review_list, LVM_SETITEMTEXTW, i, (LPARAM)&it);
        free(t);
        free(n);
    }
}

static LRESULT CALLBACK review_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_SIZE:
        if (app.review_list != NULL) {
            MoveWindow(app.review_list, 0, 0, LOWORD(lp), HIWORD(lp), TRUE);
        }
        return 0;
    case WM_CLOSE:
        ShowWindow(h, SW_HIDE);   /* 閉じても次に開くときに使う */
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void show_review(void)
{
    char *title;
    wchar_t *wt;

    if (app.review_win == NULL) {
        WNDCLASSEXW wc;
        LVCOLUMNW col;
        wchar_t *c1 = tw_u2w("問題文"), *c2 = tw_u2w("説明");
        memset(&wc, 0, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = review_proc;
        wc.hInstance = app.inst;
        wc.hIcon = LoadIconW(app.inst, MAKEINTRESOURCEW(IDI_APP));
        wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszClassName = L"TCReviewWindow";
        RegisterClassExW(&wc);
        app.review_win = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW,
                                         CW_USEDEFAULT, CW_USEDEFAULT, tw_px(760), tw_px(500),
                                         app.win, NULL, app.inst, NULL);
        app.review_list = CreateWindowExW(0, WC_LISTVIEWW, L"",
                                          WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_NOSORTHEADER,
                                          0, 0, 10, 10, app.review_win, NULL, app.inst, NULL);
        SendMessageW(app.review_list, LVM_SETEXTENDEDLISTVIEWSTYLE, 0,
                     LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_LABELTIP);
        SendMessageW(app.review_list, WM_SETFONT, (WPARAM)app.note_font, TRUE);
        memset(&col, 0, sizeof(col));
        col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.cx = tw_px(300);
        col.pszText = c1;
        SendMessageW(app.review_list, LVM_INSERTCOLUMNW, 0, (LPARAM)&col);
        col.cx = tw_px(420);
        col.pszText = c2;
        SendMessageW(app.review_list, LVM_INSERTCOLUMNW, 1, (LPARAM)&col);
        free(c1);
        free(c2);
        {
            RECT rc;
            GetClientRect(app.review_win, &rc);
            MoveWindow(app.review_list, 0, 0, rc.right, rc.bottom, TRUE);
        }
    }
    title = fmt("今回のおさらい（%s・%u 問）",
                app.genre_index < app.genre_count ? app.genres[app.genre_index].name : "",
                (unsigned)app.review_count);
    wt = tw_u2w(title);
    SetWindowTextW(app.review_win, wt);
    free(wt);
    free(title);
    fill_review();
    ShowWindow(app.review_win, SW_SHOW);
    SetForegroundWindow(app.review_win);
}

/* 自分の問題フォルダをエクスプローラーで開く */
static void open_user_folder(void)
{
    wchar_t *dir = data_dir(L"problems");
    if (dir != NULL) {
        ShellExecuteW(app.win, L"open", dir, NULL, NULL, SW_SHOWNORMAL);
        free(dir);
    }
}

/* ---- KeyStep について ---- */

static HRESULT CALLBACK about_cb(HWND h, UINT msg, WPARAM wp, LPARAM lp, LONG_PTR data)
{
    (void)wp;
    (void)data;
    if (msg == TDN_HYPERLINK_CLICKED) {
        ShellExecuteW(h, L"open", (LPCWSTR)lp, NULL, NULL, SW_SHOWNORMAL);
    }
    return S_OK;
}

/* 版・作者・サイト（サイトはクリックで開ける） */
static void show_about(void)
{
    TASKDIALOGCONFIG tc;
    char *body = fmt("バージョン %s\n\n作者：%s\n<a href=\"%s\">%s</a>",
                     TC_APP_VERSION, TC_APP_AUTHOR, TC_APP_URL, TC_APP_URL);
    char *title = fmt("%s について", TC_APP_NAME);
    wchar_t *wbody = tw_u2w(body), *wtitle = tw_u2w(title), *wname = tw_u2w(TC_APP_NAME);

    memset(&tc, 0, sizeof(tc));
    tc.cbSize = sizeof(tc);
    tc.hwndParent = app.win;
    tc.hInstance = app.inst;
    tc.dwFlags = TDF_ENABLE_HYPERLINKS | TDF_USE_HICON_MAIN | TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
    tc.dwCommonButtons = TDCBF_OK_BUTTON;
    tc.pszWindowTitle = wtitle;
    tc.hMainIcon = (HICON)LoadImageW(app.inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                                     tw_px(32), tw_px(32), 0);
    tc.pszMainInstruction = wname;
    tc.pszContent = wbody;
    tc.pfCallback = about_cb;
    TaskDialogIndirect(&tc, NULL, NULL, NULL);
    if (tc.hMainIcon != NULL) {
        DestroyIcon(tc.hMainIcon);
    }
    free(body);
    free(title);
    free(wbody);
    free(wtitle);
    free(wname);
}

/* ---- メニュー ---- */

static void append(HMENU m, UINT flags, UINT_PTR id, const char *text)
{
    wchar_t *w = tw_u2w(text);
    AppendMenuW(m, flags, id, w);
    free(w);
}

static void build_menu(void)
{
    static ACCEL acc[] = {
        { FCONTROL | FVIRTKEY, 'Y', IDM_HISTORY },
        { FCONTROL | FVIRTKEY, 'J', IDM_WEAK },
        { FCONTROL | FVIRTKEY, 'K', IDM_KEYBOARD },
        { FCONTROL | FVIRTKEY, 'N', IDM_ADD },
    };
    HMENU file = CreatePopupMenu();
    HMENU practice = CreatePopupMenu();
    HMENU help = CreatePopupMenu();

    append(file, MF_STRING, IDM_EXIT, "終了(&X)\tAlt+F4");
    append(practice, MF_STRING, IDM_HISTORY, "履歴を表示(&H)\tCtrl+Y");
    append(practice, MF_STRING, IDM_WEAK, "苦手分析を表示(&W)\tCtrl+J");
    append(practice, MF_SEPARATOR, 0, "");
    append(practice, MF_STRING, IDM_KEYBOARD, "キーボードを表示(&K)\tCtrl+K");
    append(practice, MF_STRING, IDM_JIS, "JIS 配列(&J)");
    append(practice, MF_STRING, IDM_US, "US 配列(&U)");
    append(practice, MF_SEPARATOR, 0, "");
    append(practice, MF_STRING, IDM_ADD, "問題を追加(&A)...\tCtrl+N");
    append(practice, MF_STRING, IDM_FOLDER, "自分の問題フォルダを開く(&O)");

    app.menu = CreateMenu();
    append(app.menu, MF_POPUP, (UINT_PTR)file, "ファイル(&F)");
    append(app.menu, MF_POPUP, (UINT_PTR)practice, "練習(&P)");
    {
        char *t = fmt("%s について(&A)", TC_APP_NAME);
        append(help, MF_STRING, IDM_ABOUT, t);
        free(t);
    }
    append(app.menu, MF_POPUP, (UINT_PTR)help, "ヘルプ(&H)");
    app.practice_menu = practice;
    app.accel = CreateAcceleratorTableW(acc, (int)(sizeof(acc) / sizeof(acc[0])));
}

/* ---- ウィンドウ ---- */

static HWND make(const wchar_t *cls, const char *text, DWORD style, int id)
{
    wchar_t *w = tw_u2w(text);
    HWND h = CreateWindowExW(0, cls, w, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10,
                             app.win, (HMENU)(INT_PTR)id, app.inst, NULL);
    free(w);
    SendMessageW(h, WM_SETFONT, (WPARAM)app.ui_font, TRUE);
    return h;
}

static void add_items(HWND combo, const char *const *items, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        wchar_t *w = tw_u2w(items[i]);
        SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
    }
    SendMessageW(combo, CB_SETCURSEL, 0, 0);
}

static void build_window(void)
{
    static const char *const practices[] = { "自由練習", "1分間測定", "苦手克服" };
    static const char *const judges[] = { "誤入力で止める", "誤入力も残す" };
    tw_input_cb cb;
    int i;

    app.genre_label = make(L"STATIC", "ジャンル", SS_LEFT, 0);
    app.genre_combo = make(WC_COMBOBOXW, "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_GENRE);
    for (i = 0; i < app.genre_count; i++) {
        wchar_t *w = tw_u2w(app.genres[i].name);
        SendMessageW(app.genre_combo, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
    }
    if (app.genre_count == 0) {
        wchar_t *w = tw_u2w("（問題がありません）");
        SendMessageW(app.genre_combo, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
    }
    SendMessageW(app.genre_combo, CB_SETCURSEL, 0, 0);
    app.practice_label = make(L"STATIC", "方式", SS_LEFT, 0);
    app.practice_combo = make(WC_COMBOBOXW, "", CBS_DROPDOWNLIST | WS_TABSTOP, ID_PRACTICE);
    add_items(app.practice_combo, practices, 3);
    app.judge_label = make(L"STATIC", "判定", SS_LEFT, 0);
    app.judge_combo = make(WC_COMBOBOXW, "", CBS_DROPDOWNLIST | WS_TABSTOP, ID_JUDGE);
    add_items(app.judge_combo, judges, 2);
    app.start_btn = make(L"BUTTON", "開始", BS_PUSHBUTTON | WS_TABSTOP, ID_START);
    app.stop_btn = make(L"BUTTON", "終了", BS_PUSHBUTTON | WS_TABSTOP, ID_STOP);

    app.problem_panel = CreateWindowExW(0, TW_PANEL_CLASS, L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10,
                                        app.win, NULL, app.inst, NULL);
    /* 作成時の引数が NULL でなければ入力欄として動く */
    app.input_box = CreateWindowExW(0, TW_INPUT_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 10, 10,
                                    app.win, NULL, app.inst, (LPVOID)1);
    app.review_panel = CreateWindowExW(0, TW_PANEL_CLASS, L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10,
                                       app.win, NULL, app.inst, NULL);
    app.status_label = make(L"STATIC", "", SS_LEFT | SS_NOPREFIX, 0);
    app.keyboard_btn = make(L"BUTTON", "", BS_PUSHBUTTON, ID_KEYBOARD_BTN);
    app.keyboard_view = CreateWindowExW(0, TW_KEYBOARD_CLASS, L"", WS_CHILD, 0, 0, 10, 10,
                                        app.win, NULL, app.inst, NULL);
    tw_keyboard_set(app.keyboard_view, app.kb);
    app.result_label = make(L"STATIC", "", SS_LEFT | SS_NOPREFIX, 0);
    app.review_btn = make(L"BUTTON", "今回のおさらい…", BS_PUSHBUTTON, ID_REVIEW);
    app.history_btn = make(L"BUTTON", "履歴…", BS_PUSHBUTTON, ID_HISTORY);
    app.weak_btn = make(L"BUTTON", "苦手分析…", BS_PUSHBUTTON, ID_WEAK);
    EnableWindow(app.review_btn, FALSE);

    cb.commit = on_commit;
    cb.backspace = on_backspace;
    cb.ctx = NULL;
    tw_input_set_callbacks(app.input_box, &cb);
    clear_text(app.review_panel);
    update_input();
    set_running(0);

    if (app.genre_count == 0) {
        show_message_problem("問題TXTが見つかりません。zip ファイルは「すべて展開」してから KeyStep.exe を開いてください（同じ場所に problems フォルダが必要です）。");
    } else {
        show_message_problem("ジャンルと方式を選んで「開始」を押してください。");
    }
    if (app.history_error != NULL) {
        tw_set_text(app.result_label, app.history_error);
    }
    show_idle_keyboard();
    update_keyboard_button();
    measure_genre(0);
    relayout();
}

static LRESULT CALLBACK main_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_START:
            start();
            return 0;
        case ID_STOP:
            end_session();
            return 0;
        case ID_KEYBOARD_BTN:
        case IDM_KEYBOARD:
            toggle_keyboard();
            if (app.session != NULL) {
                SetFocus(app.input_box);   /* 練習中に押しても入力欄から離れない */
            }
            return 0;
        case IDM_JIS:
            set_layout(TC_KB_JIS);
            return 0;
        case IDM_US:
            set_layout(TC_KB_US);
            return 0;
        case ID_REVIEW:
            show_review();
            return 0;
        case ID_HISTORY:
        case IDM_HISTORY:
            tw_history_show();
            return 0;
        case ID_WEAK:
        case IDM_WEAK:
            tw_weak_show(app.session != NULL && app.genre_index < app.genre_count
                         ? app.genres[app.genre_index].set_id : current_set_id());
            return 0;
        case IDM_ADD:
            if (app.session == NULL) {
                tw_add_show();
            }
            return 0;
        case IDM_FOLDER:
            open_user_folder();
            return 0;
        case IDM_EXIT:
            SendMessageW(h, WM_CLOSE, 0, 0);
            return 0;
        case IDM_ABOUT:
            show_about();
            return 0;
        case ID_GENRE:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                genre_changed();
            }
            return 0;
        }
        break;
    case WM_TIMER:
        if (wp == ID_TIMER) {
            tick();
        } else if (wp == ID_ANIM) {
            animate_keyboard();
        }
        return 0;
    case WM_ACTIVATE:
        /* 練習中にウィンドウへ戻ったら入力欄で続けられるようにする */
        if (LOWORD(wp) != WA_INACTIVE && app.session != NULL) {
            SetFocus(app.input_box);
            return 0;
        }
        /* 戻ったとき、フォルダで直接編集された問題を読み直す */
        if (LOWORD(wp) != WA_INACTIVE) {
            reload_genres(1);
        }
        break;
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
    }
    case WM_CLOSE:
        if (app.session != NULL) {
            end_session();   /* 練習中に閉じても記録は保存する */
        }
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show)
{
    WNDCLASSEXW wc;
    INITCOMMONCONTROLSEX icc;
    MSG m;
    HDC dc;
    wchar_t *title;

    (void)prev;
    (void)cmd;
    app.inst = inst;
    srand((unsigned)time(NULL) ^ (unsigned)GetTickCount());

    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icc);

    dc = GetDC(NULL);
    g_dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(NULL, dc);

    tw_register_classes(inst);
    tw_keyboard_register(inst);
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = main_proc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                                   GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"TCMainWindow";
    RegisterClassExW(&wc);

    {
        wchar_t *dir = data_dir(NULL);
        if (dir != NULL) {
            tw_log_open(dir);
            free(dir);
        }
    }
    make_fonts();
    open_history();
    load_settings();
    find_genres();
    build_menu();

    title = tw_u2w(TC_APP_NAME);
    app.win = CreateWindowExW(0, wc.lpszClassName, title,
                              WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                              CW_USEDEFAULT, CW_USEDEFAULT, tw_px(CLIENT_W), tw_px(600),
                              NULL, app.menu, inst, NULL);
    free(title);
    build_window();
    {
        wchar_t *user = data_dir(L"problems");
        tw_history_init(inst, app.win, app.history, app.ui_font, app.review_small);
        tw_weak_init(inst, app.win, app.history, app.ui_font, app.review_small);
        tw_weak_set_keyboard(app.kb);
        send_genres_to_weak();
        tw_add_init(inst, app.win, app.ui_font, app.review_small, user, problem_added, open_user_folder);
        free(user);
    }
    {
        /* 画面の中央に置く */
        RECT wr, work;
        GetWindowRect(app.win, &wr);
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        SetWindowPos(app.win, NULL,
                     work.left + ((work.right - work.left) - (wr.right - wr.left)) / 2,
                     work.top + ((work.bottom - work.top) - (wr.bottom - wr.top)) / 2,
                     0, 0, SWP_NOZORDER | SWP_NOSIZE);
    }
    ShowWindow(app.win, show);
    UpdateWindow(app.win);
    SetFocus(app.start_btn);

    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (app.accel != NULL && TranslateAcceleratorW(app.win, app.accel, &m)) {
            continue;
        }
        if (tw_windows_message(&m)) {
            continue;   /* 補助ウィンドウの Tab・Enter・Esc */
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    tc_history_close(app.history);
    return (int)m.wParam;
}
