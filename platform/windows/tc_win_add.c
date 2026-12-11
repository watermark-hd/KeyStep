/*
 * tc_win_add.c - 自分で問題を追加するウィンドウ
 *
 * Mac 版（platform/macos/TCAddProblemController.m）と同じ構成にする。
 * 自作の問題は %APPDATA%\TypingApp\problems\ に、付属の問題と同じ形式の
 * TXT（1行に1問、説明はタブで区切る）で保存する。メモ帳などで直接編集してもよい。
 */
#include "tc_win_windows.h"

#include <commctrl.h>
#include <commdlg.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "tc_problemset.h"

#define ADD_CLASS L"TCToolAdd"

enum { ID_GENRE_SEL = 500, ID_FOLDER, ID_IMPORT };

/* 読み込めるファイルの大きさの上限 */
#define IMPORT_MAX_BYTES (8 * 1024 * 1024)

static struct {
    HINSTANCE inst;
    HWND owner;
    HFONT ui, small, problem_font;
    wchar_t *dir;
    void (*added)(void);
    void (*open_folder)(void);

    HWND win, genre_combo, name_edit, problem_edit, note_edit, status, guide, hint;
    wchar_t **files;   /* 自作の問題TXTのフルパス */
    int nfiles;
    int status_ok;
} ad;

static int cmp_wstr(const void *a, const void *b)
{
    return wcscmp(*(wchar_t *const *)a, *(wchar_t *const *)b);
}

static void free_files(void)
{
    int i;
    for (i = 0; i < ad.nfiles; i++) {
        free(ad.files[i]);
    }
    free(ad.files);
    ad.files = NULL;
    ad.nfiles = 0;
}

static void genre_changed(void)
{
    int idx = (int)SendMessageW(ad.genre_combo, CB_GETCURSEL, 0, 0);
    BOOL is_new = (idx < 0 || idx >= ad.nfiles);
    EnableWindow(ad.name_edit, is_new);
    if (!is_new) {
        SetWindowTextW(ad.name_edit, L"");
    }
}

/* 自作の問題TXTを探して一覧を作り直す（select と同じパスがあれば選ぶ） */
static void reload_files(const wchar_t *select)
{
    wchar_t pattern[MAX_PATH + 16];
    WIN32_FIND_DATAW fd;
    HANDLE f;
    int cap = 0, i, sel = 0;
    wchar_t *keep = (select != NULL) ? _wcsdup(select) : NULL;

    free_files();
    SendMessageW(ad.genre_combo, CB_RESETCONTENT, 0, 0);
    if (ad.dir != NULL) {
        swprintf(pattern, sizeof(pattern) / sizeof(pattern[0]), L"%ls\\*.txt", ad.dir);
        f = FindFirstFileW(pattern, &fd);
        if (f != INVALID_HANDLE_VALUE) {
            do {
                size_t len;
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') {
                    continue;
                }
                if (ad.nfiles == cap) {
                    wchar_t **nf;
                    cap = cap ? cap * 2 : 16;
                    nf = (wchar_t **)realloc(ad.files, (size_t)cap * sizeof(wchar_t *));
                    if (nf == NULL) {
                        break;
                    }
                    ad.files = nf;
                }
                len = wcslen(ad.dir) + wcslen(fd.cFileName) + 2;
                ad.files[ad.nfiles] = (wchar_t *)malloc(len * sizeof(wchar_t));
                if (ad.files[ad.nfiles] == NULL) {
                    break;
                }
                swprintf(ad.files[ad.nfiles], len, L"%ls\\%ls", ad.dir, fd.cFileName);
                ad.nfiles++;
            } while (FindNextFileW(f, &fd));
            FindClose(f);
        }
    }
    if (ad.nfiles > 1) {
        qsort(ad.files, (size_t)ad.nfiles, sizeof(wchar_t *), cmp_wstr);
    }
    for (i = 0; i < ad.nfiles; i++) {
        /* 表示はファイル名から .txt を除いたもの */
        const wchar_t *base = wcsrchr(ad.files[i], L'\\');
        wchar_t *name = _wcsdup(base != NULL ? base + 1 : ad.files[i]), *dot;
        if (name != NULL) {
            dot = wcsrchr(name, L'.');
            if (dot != NULL) {
                *dot = 0;
            }
            SendMessageW(ad.genre_combo, CB_ADDSTRING, 0, (LPARAM)name);
            free(name);
        }
        if (keep != NULL && _wcsicmp(keep, ad.files[i]) == 0) {
            sel = i;
        }
    }
    {
        wchar_t *w = tw_u2w("新しいジャンルを作る");
        SendMessageW(ad.genre_combo, CB_ADDSTRING, 0, (LPARAM)w);
        free(w);
    }
    SendMessageW(ad.genre_combo, CB_SETCURSEL, (WPARAM)sel, 0);
    free(keep);
    genre_changed();
}

/* 状態の表示（成功は緑、うまくいかなかったときは赤） */
static void set_status(const char *text, int ok)
{
    ad.status_ok = ok;
    tw_set_text(ad.status, text);
    InvalidateRect(ad.status, NULL, TRUE);
}

static int is_space(wchar_t c)
{
    return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == 0x3000 || c == 0x00A0;
}

/* 部品の文字列を取り出して前後の空白を除く（呼び出し側で free する） */
static wchar_t *get_trimmed(HWND e)
{
    int n = GetWindowTextLengthW(e);
    wchar_t *w = (wchar_t *)malloc(((size_t)n + 1) * sizeof(wchar_t));
    size_t a = 0, b;
    if (w == NULL) {
        return NULL;
    }
    GetWindowTextW(e, w, n + 1);
    b = wcslen(w);
    while (a < b && is_space(w[a])) {
        a++;
    }
    while (b > a && is_space(w[b - 1])) {
        b--;
    }
    memmove(w, w + a, (b - a) * sizeof(wchar_t));
    w[b - a] = 0;
    return w;
}

/* ファイル名に使えない文字を取り除く */
static void safe_file_name(wchar_t *s)
{
    size_t i, n;
    for (i = 0; s[i] != 0; i++) {
        if (wcschr(L"\\/:*?\"<>|", s[i]) != NULL || s[i] < 0x20) {
            s[i] = L'_';
        }
    }
    while (s[0] == L'.') {
        memmove(s, s + 1, wcslen(s) * sizeof(wchar_t));
    }
    /* 末尾の . と空白は Windows が取り除いてしまうので、先に除く */
    n = wcslen(s);
    while (n > 0 && (s[n - 1] == L'.' || is_space(s[n - 1]))) {
        s[--n] = 0;
    }
}

static void add(void)
{
    wchar_t *problem = get_trimmed(ad.problem_edit);
    wchar_t *note = get_trimmed(ad.note_edit);
    wchar_t *path = NULL;
    char *upath = NULL, *uproblem = NULL, *unote = NULL;
    int idx = (int)SendMessageW(ad.genre_combo, CB_GETCURSEL, 0, 0);
    tc_problemset ps;
    tc_status st;
    size_t i, count = 0;

    if (problem == NULL || note == NULL) {
        goto done;
    }
    if (ad.dir == NULL) {
        set_status("問題の保存場所が見つかりません。", 0);
        goto done;
    }
    if (idx < 0 || idx >= ad.nfiles) {
        wchar_t *name = get_trimmed(ad.name_edit);
        size_t len;
        if (name != NULL) {
            safe_file_name(name);
        }
        if (name == NULL || name[0] == 0) {
            free(name);
            set_status("新しいジャンルの名前を入力してください。", 0);
            SetFocus(ad.name_edit);
            goto done;
        }
        len = wcslen(ad.dir) + wcslen(name) + 8;
        path = (wchar_t *)malloc(len * sizeof(wchar_t));
        if (path != NULL) {
            swprintf(path, len, L"%ls\\%ls.txt", ad.dir, name);
        }
        free(name);
        if (path == NULL) {
            goto done;
        }
    } else {
        path = _wcsdup(ad.files[idx]);
    }
    if (problem[0] == 0) {
        set_status("問題文を入力してください。", 0);
        SetFocus(ad.problem_edit);
        goto done;
    }
    if (wcschr(problem, L'\t') != NULL) {
        set_status("問題文にタブは使えません。", 0);
        goto done;
    }
    upath = tw_w2u(path, -1);
    uproblem = tw_w2u(problem, -1);
    unote = tw_w2u(note, -1);
    if (upath == NULL || uproblem == NULL || unote == NULL) {
        goto done;
    }

    /* 同じ問題がすでにあれば追加しない */
    if (tc_problemset_load_file(&ps, upath) == TC_OK) {
        for (i = 0; i < ps.count; i++) {
            if (strcmp(ps.items[i].utf8, uproblem) == 0) {
                tc_problemset_free(&ps);
                set_status("この問題はすでにあります。", 0);
                goto done;
            }
        }
        count = ps.count;
        tc_problemset_free(&ps);
    }

    st = tc_problemset_append(upath, uproblem, (unote[0] != '\0') ? unote : NULL);
    if (st != TC_OK) {
        char buf[256];
        snprintf(buf, sizeof(buf), "追加できませんでした（%s）。", tc_status_message(st));
        set_status(buf, 0);
        goto done;
    }
    {
        char buf[128];
        snprintf(buf, sizeof(buf), "追加しました（このジャンルは %u 問）。", (unsigned)(count + 1));
        set_status(buf, 1);
    }
    SetWindowTextW(ad.problem_edit, L"");
    SetWindowTextW(ad.note_edit, L"");
    reload_files(path);
    SetFocus(ad.problem_edit);
    if (ad.added != NULL) {
        ad.added();
    }

done:
    free(problem);
    free(note);
    free(path);
    free(upath);
    free(uproblem);
    free(unote);
}

/* ---- TXTファイルの読み込み ---- */

/* ファイルの中身を読む（呼び出し側で free する） */
static char *read_all(const wchar_t *path, size_t *out_len, int *too_big)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER size;
    char *buf;
    DWORD got = 0;

    *too_big = 0;
    if (f == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    if (!GetFileSizeEx(f, &size) || size.QuadPart > IMPORT_MAX_BYTES) {
        *too_big = (size.QuadPart > IMPORT_MAX_BYTES);
        CloseHandle(f);
        return NULL;
    }
    buf = (char *)malloc((size_t)size.QuadPart + 1);
    if (buf != NULL && !ReadFile(f, buf, (DWORD)size.QuadPart, &got, NULL)) {
        free(buf);
        buf = NULL;
    }
    CloseHandle(f);
    if (buf != NULL) {
        buf[got] = '\0';
        *out_len = got;
    }
    return buf;
}

/*
 * 文字コードを判別して UTF-8 にする（呼び出し側で free する）。
 * BOM 付き UTF-16、UTF-8（BOM の有無は問わない）、それ以外は Shift_JIS とみなす。
 * *enc に判別した文字コードの名前を返す。
 */
static char *to_utf8(const char *data, size_t len, const char **enc)
{
    const unsigned char *u = (const unsigned char *)data;
    wchar_t *w = NULL;
    char *out;
    int n;

    if (len >= 2 && ((u[0] == 0xFF && u[1] == 0xFE) || (u[0] == 0xFE && u[1] == 0xFF))) {
        size_t i, count = (len - 2) / 2;
        int be = (u[0] == 0xFE);
        w = (wchar_t *)malloc((count + 1) * sizeof(wchar_t));
        if (w == NULL) {
            return NULL;
        }
        for (i = 0; i < count; i++) {
            unsigned char a = u[2 + i * 2], b = u[3 + i * 2];
            w[i] = (wchar_t)(be ? ((a << 8) | b) : ((b << 8) | a));
        }
        w[count] = 0;
        *enc = "UTF-16";
        out = tw_w2u(w, -1);
        free(w);
        return out;
    }
    if (len == 0) {
        *enc = "UTF-8";
        return _strdup("");
    }
    /* 正しい UTF-8 ならそのまま使う */
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, (int)len, NULL, 0) > 0) {
        out = (char *)malloc(len + 1);
        if (out != NULL) {
            memcpy(out, data, len);
            out[len] = '\0';
        }
        *enc = "UTF-8";
        return out;
    }
    /* Shift_JIS（Windows の日本語の既定） */
    n = MultiByteToWideChar(932, 0, data, (int)len, NULL, 0);
    if (n <= 0) {
        return NULL;
    }
    w = (wchar_t *)malloc(((size_t)n + 1) * sizeof(wchar_t));
    if (w == NULL) {
        return NULL;
    }
    MultiByteToWideChar(932, 0, data, (int)len, w, n);
    w[n] = 0;
    *enc = "Shift_JIS";
    out = tw_w2u(w, -1);
    free(w);
    return out;
}

/* 読み込むファイルを選ばせる（キャンセルなら 0） */
static int ask_open_path(wchar_t *file, DWORD size)
{
    OPENFILENAMEW ofn;
    wchar_t *filter = tw_u2w("テキストファイル (*.txt)|*.txt|すべてのファイル (*.*)|*.*||"), *p;
    int ok;

    if (filter == NULL) {
        return 0;
    }
    for (p = filter; *p != 0; p++) {
        if (*p == L'|') {
            *p = 0;
        }
    }
    file[0] = 0;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = ad.win;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = file;
    ofn.nMaxFile = size;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    ok = GetOpenFileNameW(&ofn) ? 1 : 0;
    free(filter);
    return ok;
}

/*
 * TXTファイルの問題をまとめて取り込む。
 * ジャンルの欄で既存のジャンルを選んでいればそこへ追加し、「新しいジャンルを作る」なら
 * 名前の欄（空ならファイル名）のジャンルを作る。同じ名前があれば確かめてから追加する。
 */
static void import_file(void)
{
    wchar_t src[MAX_PATH * 2];
    wchar_t *path = NULL, *name = NULL, *shown = NULL;
    char *raw = NULL, *text = NULL, *upath = NULL, *uname = NULL;
    const char *enc = "";
    size_t len = 0, added = 0, skipped = 0;
    int idx = (int)SendMessageW(ad.genre_combo, CB_GETCURSEL, 0, 0), too_big = 0;
    tc_status st;
    char msg[512];

    if (ad.dir == NULL) {
        set_status("問題の保存場所が見つかりません。", 0);
        return;
    }
    if (!ask_open_path(src, MAX_PATH * 2)) {
        return;
    }
    raw = read_all(src, &len, &too_big);
    if (raw == NULL) {
        set_status(too_big ? "ファイルが大きすぎます（8MB まで）。" : "ファイルを読み込めませんでした。", 0);
        goto done;
    }
    text = to_utf8(raw, len, &enc);
    if (text == NULL) {
        set_status("ファイルの文字コードを判別できませんでした。", 0);
        goto done;
    }

    if (idx >= 0 && idx < ad.nfiles) {
        path = _wcsdup(ad.files[idx]);
    } else {
        size_t plen;
        name = get_trimmed(ad.name_edit);
        if (name != NULL && name[0] == 0) {
            /* 名前が空ならファイル名（拡張子を除く）を使う */
            const wchar_t *base = wcsrchr(src, L'\\');
            wchar_t *dot;
            free(name);
            name = _wcsdup(base != NULL ? base + 1 : src);
            if (name != NULL && (dot = wcsrchr(name, L'.')) != NULL) {
                *dot = 0;
            }
        }
        if (name != NULL) {
            safe_file_name(name);
        }
        if (name == NULL || name[0] == 0) {
            set_status("新しいジャンルの名前を入力してください。", 0);
            goto done;
        }
        plen = wcslen(ad.dir) + wcslen(name) + 8;
        path = (wchar_t *)malloc(plen * sizeof(wchar_t));
        if (path == NULL) {
            goto done;
        }
        swprintf(path, plen, L"%ls\\%ls.txt", ad.dir, name);
        if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
            char *q;
            wchar_t *wq, *wt;
            uname = tw_w2u(name, -1);
            q = (char *)malloc(strlen(uname != NULL ? uname : "") + 256);
            if (q == NULL) {
                goto done;
            }
            sprintf(q, "「%s」というジャンルはすでにあります。\nこのジャンルに、まだない問題だけを追加しますか？",
                    uname != NULL ? uname : "");
            wq = tw_u2w(q);
            wt = tw_u2w("TXTファイルを読み込む");
            free(q);
            if (MessageBoxW(ad.win, wq, wt, MB_YESNO | MB_ICONQUESTION) != IDYES) {
                free(wq);
                free(wt);
                goto done;
            }
            free(wq);
            free(wt);
        }
    }

    upath = tw_w2u(path, -1);
    if (upath == NULL) {
        goto done;
    }
    st = tc_problemset_import(upath, text, strlen(text), &added, &skipped);
    {
        const wchar_t *base = wcsrchr(path, L'\\');
        wchar_t *dot;
        shown = _wcsdup(base != NULL ? base + 1 : path);
        if (shown != NULL && (dot = wcsrchr(shown, L'.')) != NULL) {
            *dot = 0;
        }
        free(uname);
        uname = tw_w2u(shown != NULL ? shown : L"", -1);
    }
    if (st == TC_OK) {
        if (skipped > 0) {
            snprintf(msg, sizeof(msg), "「%s」に %u 問を読み込みました（%s。重複などで %u 行は飛ばしました）。",
                     uname, (unsigned)added, enc, (unsigned)skipped);
        } else {
            snprintf(msg, sizeof(msg), "「%s」に %u 問を読み込みました（%s）。", uname, (unsigned)added, enc);
        }
        set_status(msg, 1);
        SetWindowTextW(ad.name_edit, L"");
        reload_files(path);
        if (ad.added != NULL) {
            ad.added();
        }
    } else if (st == TC_ERR_EMPTY) {
        if (skipped > 0) {
            snprintf(msg, sizeof(msg), "追加できる問題がありませんでした（%u 行はすでにあるか、読めない文字を含みます）。",
                     (unsigned)skipped);
        } else {
            snprintf(msg, sizeof(msg), "追加できる問題がありませんでした（空のファイルです）。");
        }
        set_status(msg, 0);
    } else {
        snprintf(msg, sizeof(msg), "読み込めませんでした（%s）。", tc_status_message(st));
        set_status(msg, 0);
    }

done:
    free(raw);
    free(text);
    free(path);
    free(name);
    free(shown);
    free(upath);
    free(uname);
}

static LRESULT CALLBACK add_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDOK:   /* 「追加」または Enter */
            add();
            return 0;
        case ID_GENRE_SEL:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                genre_changed();
            }
            return 0;
        case ID_IMPORT:
            import_file();
            return 0;
        case ID_FOLDER:
            if (ad.open_folder != NULL) {
                ad.open_folder();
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
        COLORREF color = GetSysColor(COLOR_WINDOWTEXT);
        if (c == ad.name_edit) {
            break;   /* 使えないときの名前欄は既定の見た目にする */
        }
        if (c == ad.status) {
            color = ad.status_ok ? RGB(26, 140, 51) : RGB(217, 38, 38);
        } else if (c == ad.guide || c == ad.hint) {
            color = RGB(110, 110, 110);
        }
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color);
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
    HWND w = ad.win = tw_tool_window(ad.inst, ADD_CLASS, add_proc, ad.owner, "問題を追加", 600, 350);

    ad.problem_font = tw_font((const wchar_t *const[]){ L"Meiryo", L"Yu Gothic", L"MS Gothic", NULL }, 17, 0);

    tw_child(w, L"STATIC", "ジャンル", SS_LEFT, 0, ad.ui, 20, 22, 80, 20);
    ad.genre_combo = tw_child(w, WC_COMBOBOXW, "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_GENRE_SEL,
                              ad.ui, 100, 18, 250, 300);
    tw_child(w, L"STATIC", "名前", SS_LEFT, 0, ad.ui, 366, 22, 44, 20);
    ad.name_edit = tw_child(w, L"EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, 0, ad.ui, 410, 18, 170, 26);

    tw_child(w, L"STATIC", "問題文", SS_LEFT, 0, ad.ui, 20, 66, 80, 20);
    ad.problem_edit = tw_child(w, L"EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, 0, ad.problem_font,
                               100, 60, 480, 32);

    tw_child(w, L"STATIC", "説明", SS_LEFT, 0, ad.ui, 20, 108, 80, 20);
    ad.note_edit = tw_child(w, L"EDIT", "", ES_AUTOHSCROLL | WS_TABSTOP, 0, ad.ui, 100, 104, 480, 26);
    ad.hint = tw_child(w, L"STATIC", "説明は省略できます（例：ファイルの一覧を詳しく表示する）",
                       SS_LEFT | SS_NOPREFIX, 0, ad.small, 100, 134, 480, 18);

    ad.status = tw_child(w, L"STATIC", "", SS_LEFT | SS_NOPREFIX, 0, ad.ui, 20, 166, 440, 20);
    tw_child(w, L"BUTTON", "追加", BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK, ad.ui, 476, 160, 104, 30);

    ad.guide = tw_child(w, L"STATIC",
        "追加した問題は、メイン画面のジャンルに「（自作）」として表示されます。\r\n"
        "「TXTファイルを読み込む…」で、ほかのTXTファイルの問題をまとめて登録できます。"
        "上で選んだジャンルに追加し、「新しいジャンルを作る」のときは名前の欄（空ならファイル名）の"
        "ジャンルを作ります。書き方：1行に1問。説明を付けるときは「問題文」「タブ」「説明」の順です"
        "（UTF-8・Shift_JIS のどちらでも読めます）。\r\n"
        "修正や削除は「問題のフォルダを開く」から、メモ帳などで直接編集できます。",
        SS_LEFT | SS_NOPREFIX, 0, ad.small, 20, 200, 560, 100);

    tw_child(w, L"BUTTON", "TXTファイルを読み込む…", BS_PUSHBUTTON | WS_TABSTOP, ID_IMPORT, ad.ui,
             20, 308, 200, 30);
    tw_child(w, L"BUTTON", "問題のフォルダを開く", BS_PUSHBUTTON | WS_TABSTOP, ID_FOLDER, ad.ui, 228, 308, 180, 30);
}

void tw_add_init(HINSTANCE inst, HWND owner, HFONT ui, HFONT small, const wchar_t *user_dir,
                 void (*added)(void), void (*open_folder)(void))
{
    ad.inst = inst;
    ad.owner = owner;
    ad.ui = ui;
    ad.small = small;
    ad.dir = (user_dir != NULL) ? _wcsdup(user_dir) : NULL;
    ad.added = added;
    ad.open_folder = open_folder;
}

void tw_add_show(void)
{
    if (ad.win == NULL) {
        build();
    }
    reload_files(NULL);
    set_status("", 1);
    if (!IsWindowVisible(ad.win)) {
        tw_center_on(ad.win, ad.owner);
        ShowWindow(ad.win, SW_SHOW);
    }
    if (IsIconic(ad.win)) {
        ShowWindow(ad.win, SW_RESTORE);
    }
    SetForegroundWindow(ad.win);
    SetFocus(IsWindowEnabled(ad.name_edit) ? ad.name_edit : ad.problem_edit);
}

void tw_add_hide(void)
{
    if (ad.win != NULL && IsWindowVisible(ad.win)) {
        ShowWindow(ad.win, SW_HIDE);
    }
}
