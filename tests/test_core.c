/*
 * test_core.c - 共通コアのテスト
 *
 * 外部のテストフレームワークを使わず、Tiger の GCC 4.0.1 でもビルドできるようにしている。
 * 使い方: test_core [問題TXTのパス ...]
 *   パスを指定すると、そのファイルを読み込んで件数を表示する。
 */
#include "../core/tc_history.h"
#include "../core/tc_keyboard.h"
#include "../core/tc_lang.h"
#include "../core/tc_problemset.h"
#include "../core/tc_session.h"
#include "../core/tc_utf8.h"
#include "../core/tc_weak.h"

#include "sqlite3.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <stdlib.h>

/* Windows の引数は ANSI コードページで渡されるため、UTF-16 の引数から UTF-8 に作り直す */
static char **utf8_argv(int *argc)
{
    int n = 0, i;
    LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &n);
    char **a;
    if (w == NULL) {
        return NULL;
    }
    a = (char **)calloc((size_t)n + 1, sizeof(char *));
    for (i = 0; a != NULL && i < n; i++) {
        int len = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, NULL, 0, NULL, NULL);
        a[i] = (char *)malloc((size_t)len);
        WideCharToMultiByte(CP_UTF8, 0, w[i], -1, a[i], len, NULL, NULL);
    }
    LocalFree(w);
    *argc = n;
    return a;
}
#endif

static int g_fail = 0;
static int g_count = 0;

#define CHECK(cond) do { \
    g_count++; \
    if (!(cond)) { \
        g_fail++; \
        printf("失敗: %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

/* UTF-8 文字列からコードポイント列を作る（テスト用、最大 255 文字） */
static size_t cps(const char *s, uint32_t *out)
{
    return tc_utf8_decode(s, strlen(s), out, 256);
}

static void test_byte_order(void)
{
    /* 実行環境のバイト順を表示する（PowerPC はビッグエンディアン） */
    uint32_t v = 1;
    printf("バイト順: %s\n", (*(unsigned char *)&v == 1) ? "リトルエンディアン" : "ビッグエンディアン");
}

static void test_utf8(void)
{
    uint32_t out[16];
    char buf[4];
    size_t n;
    /* 「あいう」 */
    const char *aiu = "\xE3\x81\x82\xE3\x81\x84\xE3\x81\x86";
    /* 不正: 単独の継続バイト・途中で切れた3バイト文字 */
    const char *bad = "a\x80" "b\xE3\x81";

    n = tc_utf8_decode(aiu, strlen(aiu), out, 16);
    CHECK(n == 3);
    CHECK(out[0] == 0x3042 && out[1] == 0x3044 && out[2] == 0x3046);

    CHECK(tc_utf8_decode("print()", 7, NULL, 0) == 7);

    n = tc_utf8_decode(bad, strlen(bad), out, 16);
    CHECK(n == 5);
    CHECK(out[0] == 'a' && out[1] == TC_REPLACEMENT_CHAR && out[2] == 'b');

    /* 4バイト文字（U+1F600） */
    n = tc_utf8_decode("\xF0\x9F\x98\x80", 4, out, 16);
    CHECK(n == 1 && out[0] == 0x1F600);

    CHECK(tc_utf8_encode(0x41, buf) == 1 && buf[0] == 'A');
    CHECK(tc_utf8_encode(0x3042, buf) == 3 && memcmp(buf, "\xE3\x81\x82", 3) == 0);
    CHECK(tc_utf8_encode(0x1F600, buf) == 4 && memcmp(buf, "\xF0\x9F\x98\x80", 4) == 0);
}

static void test_problemset(void)
{
    tc_problemset ps;
    char hex[17];
    /* BOM・CRLF・空行・日本語・C言語の # を含む */
    const char *data = "\xEF\xBB\xBF" "東京都\r\n\r\n#include <stdio.h>\n\nprint(\"a\")";
    tc_status st;

    st = tc_problemset_load_buffer(&ps, data, strlen(data));
    CHECK(st == TC_OK);
    CHECK(ps.count == 3);
    if (ps.count == 3) {
        CHECK(strcmp(ps.items[0].utf8, "東京都") == 0);
        CHECK(ps.items[0].len == 3 && ps.items[0].line == 1);
        CHECK(strcmp(ps.items[1].utf8, "#include <stdio.h>") == 0);
        CHECK(ps.items[1].line == 3);
        CHECK(strcmp(ps.items[2].utf8, "print(\"a\")") == 0);
        CHECK(ps.items[2].line == 5);
        /* 同じ内容なら同じID */
        CHECK(ps.items[0].id == tc_problem_id("東京都", strlen("東京都")));
    }
    tc_problemset_free(&ps);

    /* FNV-1a 64bit の既知の値。バイト順が違う環境でも一致すること */
    tc_problem_id_hex(tc_problem_id("a", 1), hex);
    CHECK(strcmp(hex, "af63dc4c8601ec8c") == 0);
    tc_problem_id_hex(tc_problem_id("", 0), hex);
    CHECK(strcmp(hex, "cbf29ce484222325") == 0);

    CHECK(tc_problemset_load_buffer(&ps, "\n\r\n", 3) == TC_ERR_EMPTY);

    /* 「問題文<TAB>説明」形式。説明が変わっても問題IDは同じ */
    {
        const char *d2 = "ls -la\t隠しファイルも含めて詳しく一覧表示する\r\npwd\n\t説明だけの行\nwc -l\t\n";
        st = tc_problemset_load_buffer(&ps, d2, strlen(d2));
        CHECK(st == TC_OK && ps.count == 3);
        if (ps.count == 3) {
            CHECK(strcmp(ps.items[0].utf8, "ls -la") == 0 && ps.items[0].len == 6);
            CHECK(ps.items[0].note != NULL &&
                  strcmp(ps.items[0].note, "隠しファイルも含めて詳しく一覧表示する") == 0);
            CHECK(ps.items[0].id == tc_problem_id("ls -la", 6));
            CHECK(strcmp(ps.items[1].utf8, "pwd") == 0 && ps.items[1].note == NULL);
            CHECK(strcmp(ps.items[2].utf8, "wc -l") == 0 && ps.items[2].note == NULL);
            CHECK(ps.items[2].line == 4);
        }
        tc_problemset_free(&ps);
    }
    CHECK(tc_problemset_load_file(&ps, "存在しないファイル.txt") == TC_ERR_IO);

    /* 問題の追加 */
    {
        const char *path = "tc_test_append.txt";
        FILE *fp;
        remove(path);
        CHECK(tc_problemset_append(path, "git status", "変更の状態を確認する") == TC_OK);
        CHECK(tc_problemset_append(path, "七転び八起き", NULL) == TC_OK);
        CHECK(tc_problemset_append(path, "", NULL) == TC_ERR_ARG);
        CHECK(tc_problemset_append(path, "a\tb", NULL) == TC_ERR_ARG);
        CHECK(tc_problemset_append(path, "ab", "x\ny") == TC_ERR_ARG);
        CHECK(tc_problemset_append(path, "\xE3\x81", NULL) == TC_ERR_ARG);   /* 途中で切れた UTF-8 */
        /* 改行で終わっていないファイルにも追加できる */
        fp = fopen(path, "ab");
        if (fp != NULL) {
            fputs("pwd", fp);
            fclose(fp);
        }
        CHECK(tc_problemset_append(path, "ls -la", "") == TC_OK);
        CHECK(tc_problemset_load_file(&ps, path) == TC_OK && ps.count == 4);
        if (ps.count == 4) {
            CHECK(strcmp(ps.items[0].utf8, "git status") == 0 && ps.items[0].note != NULL &&
                  strcmp(ps.items[0].note, "変更の状態を確認する") == 0);
            CHECK(strcmp(ps.items[1].utf8, "七転び八起き") == 0 && ps.items[1].note == NULL);
            CHECK(strcmp(ps.items[2].utf8, "pwd") == 0);
            CHECK(strcmp(ps.items[3].utf8, "ls -la") == 0 && ps.items[3].note == NULL);
            tc_problemset_free(&ps);
        }
        fp = fopen(path, "rb");
        if (fp != NULL) {
            unsigned char bom[3] = { 0, 0, 0 };
            CHECK(fread(bom, 1, 3, fp) == 3 && bom[0] == 0xEF && bom[1] == 0xBB && bom[2] == 0xBF);
            fclose(fp);
        }
        CHECK(tc_problemset_append("存在しないフォルダ/x.txt", "a", NULL) == TC_ERR_IO);
        remove(path);
    }

    /* まとめて取り込む */
    {
        const char *path = "tc_test_import.txt";
        const char *src = "\xEF\xBB\xBF" "ls -la\t一覧を詳しく表示\r\n"
                          "\r\n"
                          "  pwd  \r\n"
                          "\xE3\x80\x80" "七転び八起き" "\xE3\x80\x80\t\r\n"
                          "ls -la\t重複\r\n"
                          "\t説明だけ\r\n"
                          "cd\ta\tb\n"
                          "\xE3\x81\n"
                          "echo";
        size_t added = 0, skipped = 0;
        remove(path);
        CHECK(tc_problemset_import(path, "\n \n", 3, &added, &skipped) == TC_ERR_EMPTY);
        CHECK(tc_problemset_load_file(&ps, path) == TC_ERR_IO);   /* 作らない */
        CHECK(tc_problemset_import(path, src, strlen(src), &added, &skipped) == TC_OK);
        CHECK(added == 5 && skipped == 2);
        CHECK(tc_problemset_load_file(&ps, path) == TC_OK && ps.count == 5);
        if (ps.count == 5) {
            CHECK(strcmp(ps.items[0].utf8, "ls -la") == 0 && ps.items[0].note != NULL &&
                  strcmp(ps.items[0].note, "一覧を詳しく表示") == 0);
            CHECK(strcmp(ps.items[1].utf8, "pwd") == 0 && ps.items[1].note == NULL);
            CHECK(strcmp(ps.items[2].utf8, "七転び八起き") == 0 && ps.items[2].note == NULL);
            CHECK(strcmp(ps.items[3].utf8, "cd") == 0 && strcmp(ps.items[3].note, "a b") == 0);
            CHECK(strcmp(ps.items[4].utf8, "echo") == 0);
            tc_problemset_free(&ps);
        }
        /* 2回目はすでにある問題を飛ばし、新しい問題だけ足す */
        CHECK(tc_problemset_import(path, src, strlen(src), &added, &skipped) == TC_ERR_EMPTY);
        CHECK(added == 0 && skipped == 7);
        CHECK(tc_problemset_import(path, "pwd\nwhoami\n", 11, &added, &skipped) == TC_OK);
        CHECK(added == 1 && skipped == 1);
        CHECK(tc_problemset_load_file(&ps, path) == TC_OK && ps.count == 6);
        tc_problemset_free(&ps);
        remove(path);
    }
}

static void test_strict(void)
{
    uint32_t p[256];
    size_t n = cps("print", p);
    tc_session *s = tc_session_new(TC_MODE_STRICT);
    tc_stats st;
    size_t count;
    const tc_event *ev;

    CHECK(tc_session_input_cp(s, 'p', 0) == TC_ERR_STATE); /* 問題未設定 */
    CHECK(tc_session_set_problem(s, p, n) == TC_OK);

    CHECK(tc_session_input_utf8(s, "prin", 4, 1000) == TC_OK);
    CHECK(tc_session_input_cp(s, 'r', 1200) == TC_OK);   /* 誤入力 */
    CHECK(tc_session_correct_prefix(s) == 4);             /* カーソルは進まない */
    CHECK(tc_session_backspace(s, 1300) == TC_OK);       /* STRICT では無視 */
    CHECK(!tc_session_problem_done(s));
    CHECK(tc_session_input_cp(s, 't', 1500) == TC_OK);
    CHECK(tc_session_problem_done(s));
    CHECK(tc_session_input_cp(s, 'x', 1600) == TC_ERR_STATE); /* 完了後 */

    tc_session_finish(s, 3000);
    st = tc_session_stats(s);
    CHECK(st.elapsed_ms == 2000);
    CHECK(st.correct_chars == 5);
    CHECK(st.attempts == 6);
    CHECK(st.correct_attempts == 5);
    CHECK(st.misses == 1);
    CHECK(st.corrections == 0);
    CHECK(st.completed == 1);
    CHECK(tc_stats_speed_cpm(&st) > 149.9 && tc_stats_speed_cpm(&st) < 150.1);

    CHECK(tc_session_problem_count(s) == 1);
    {
        uint64_t pid = 0;
        const char *t = tc_session_problem_utf8(s, 0, &pid);
        CHECK(t != NULL && strcmp(t, "print") == 0);
        CHECK(pid == tc_problem_id("print", 5));
        CHECK(tc_session_problem_utf8(s, 1, NULL) == NULL);
    }

    ev = tc_session_events(s, &count);
    CHECK(count == 6);
    if (count == 6) {
        CHECK(ev[4].kind == TC_EV_CHAR && ev[4].pos == 4);
        CHECK(ev[4].expected == 't' && ev[4].actual == 'r' && !ev[4].correct);
        CHECK(ev[5].t_ms == 500);
    }
    tc_session_free(s);
}

static void test_free(void)
{
    uint32_t p[256];
    size_t n = cps("abc", p);
    tc_session *s = tc_session_new(TC_MODE_FREE);
    tc_stats st;
    size_t len;

    tc_session_set_problem(s, p, n);
    /* a x b c → 2文字目以降がずれる */
    tc_session_input_utf8(s, "axbc", 4, 0);
    tc_session_typed(s, &len);
    CHECK(len == 4);
    CHECK(tc_session_correct_prefix(s) == 1);
    CHECK(!tc_session_problem_done(s));
    /* 3文字削除して入力し直す */
    tc_session_backspace(s, 100);
    tc_session_backspace(s, 200);
    tc_session_backspace(s, 300);
    tc_session_input_utf8(s, "bc", 2, 400);
    CHECK(tc_session_problem_done(s));

    st = tc_session_stats(s);
    CHECK(st.attempts == 6);
    CHECK(st.correct_attempts == 3);
    CHECK(st.misses == 3);
    CHECK(st.corrections == 3);
    CHECK(st.correct_chars == 3);
    CHECK(tc_stats_accuracy(&st) > 49.9 && tc_stats_accuracy(&st) < 50.1);

    /* 次の問題: 余分な文字（print → printo の例） */
    n = cps("print", p);
    tc_session_set_problem(s, p, n);
    tc_session_input_utf8(s, "printo", 6, 500); /* print で完了し、o は捨てる */
    CHECK(tc_session_problem_done(s));
    st = tc_session_stats(s);
    CHECK(st.completed == 2);
    CHECK(st.correct_chars == 8);
    tc_session_free(s);
}

/* IME で問題と違う語を確定したとき（「七転八起」に「七転び八起き」） */
static void test_ime_wrong_phrase(void)
{
    uint32_t p[32];
    size_t n = cps("七転八起", p), len = 0;
    tc_session *s = tc_session_new(TC_MODE_STRICT);
    tc_stats st;

    tc_session_set_problem(s, p, n);
    CHECK(tc_session_input_utf8(s, "七転び八起き", strlen("七転び八起き"), 1000) == TC_OK);
    st = tc_session_stats(s);
    CHECK(!tc_session_problem_done(s));          /* 完了しない */
    CHECK(tc_session_correct_prefix(s) == 2);   /* 「七転」まで */
    CHECK(st.misses == 1 && st.attempts == 3);  /* 「び」で止まり、残りは捨てる */
    tc_session_typed(s, &len);
    CHECK(len == 2);
    /* 続けて正しく入力すれば完了する */
    CHECK(tc_session_input_utf8(s, "八起", strlen("八起"), 2000) == TC_OK);
    CHECK(tc_session_problem_done(s));
    tc_session_free(s);

    /* 「誤入力も残す」では確定した文字がすべて入力欄に入る */
    s = tc_session_new(TC_MODE_FREE);
    tc_session_set_problem(s, p, n);
    CHECK(tc_session_input_utf8(s, "七転び八起き", strlen("七転び八起き"), 1000) == TC_OK);
    CHECK(!tc_session_problem_done(s));
    tc_session_typed(s, &len);
    CHECK(len == 6);
    tc_session_free(s);
}

/* 問題と問題の間で計測を止める */
static void test_pause_between(void)
{
    uint32_t p[16];
    size_t n = cps("ab", p);
    tc_session *s = tc_session_new(TC_MODE_STRICT);
    tc_stats st;
    const tc_event *ev;
    size_t count = 0;

    tc_session_set_pause_between(s, 1);
    tc_session_set_problem(s, p, n);
    tc_session_input_utf8(s, "ab", 2, 10000);          /* 0 ms で開始、完了 */
    CHECK(tc_session_problem_done(s));
    tc_session_set_problem(s, p, n);
    CHECK(!tc_session_paused(s, 10500));                /* 猶予中 */
    CHECK(tc_session_paused(s, 30000));                 /* 説明を読んでいる */
    CHECK(tc_session_elapsed_ms(s, 30000) == 1000);     /* 止めている間は猶予の 1 秒で止まる */
    tc_session_input_cp(s, 'a', 40000);                 /* 30 秒後に再開 → 1 秒だけ数える */
    CHECK(!tc_session_paused(s, 40000));
    tc_session_input_cp(s, 'b', 40500);
    tc_session_finish(s, 40500);
    st = tc_session_stats(s);
    CHECK(st.elapsed_ms == 1500 && st.completed == 2);
    ev = tc_session_events(s, &count);
    CHECK(count == 4 && ev[2].t_ms == 1000 && ev[3].t_ms == 1500);
    tc_session_free(s);

    /* 完了後に読んでいる間に終了したとき */
    s = tc_session_new(TC_MODE_STRICT);
    tc_session_set_pause_between(s, 1);
    tc_session_set_problem(s, p, n);
    tc_session_input_utf8(s, "ab", 2, 0);
    tc_session_input_cp(s, 'b', 0);                     /* 完了後の入力は受け付けない */
    tc_session_finish(s, 60000);
    CHECK(tc_session_stats(s).elapsed_ms == 1000);
    tc_session_free(s);

    /* 時間制限のある練習では止めない */
    s = tc_session_new(TC_MODE_STRICT);
    tc_session_set_time_limit(s, 60000);
    tc_session_set_pause_between(s, 1);
    tc_session_set_problem(s, p, n);
    tc_session_input_utf8(s, "ab", 2, 0);
    tc_session_set_problem(s, p, n);
    CHECK(!tc_session_paused(s, 20000));
    CHECK(tc_session_elapsed_ms(s, 20000) == 20000);
    tc_session_free(s);

    /* 無効（既定）なら従来どおり */
    s = tc_session_new(TC_MODE_STRICT);
    tc_session_set_problem(s, p, n);
    tc_session_input_utf8(s, "ab", 2, 0);
    tc_session_set_problem(s, p, n);
    tc_session_input_cp(s, 'a', 30000);
    CHECK(tc_session_elapsed_ms(s, 30000) == 30000);
    tc_session_free(s);
}

static void test_ime_and_time_limit(void)
{
    uint32_t p[256];
    size_t n = cps("東京都", p);
    tc_session *s = tc_session_new(TC_MODE_STRICT);
    tc_stats st;

    CHECK(tc_session_set_time_limit(s, 1000) == TC_OK);
    tc_session_set_problem(s, p, n);
    /* IME で「東京」を確定 → 「都」を確定 */
    CHECK(tc_session_input_utf8(s, "東京", strlen("東京"), 5000) == TC_OK);
    CHECK(tc_session_correct_prefix(s) == 2);
    CHECK(tc_session_set_time_limit(s, 2000) == TC_ERR_STATE); /* 開始後は変更不可 */
    CHECK(tc_session_elapsed_ms(s, 5400) == 400);
    CHECK(tc_session_elapsed_ms(s, 9000) == 1000);
    CHECK(!tc_session_finished(s, 5999));
    CHECK(tc_session_finished(s, 6000));
    CHECK(tc_session_input_utf8(s, "都", strlen("都"), 6500) == TC_ERR_STATE); /* 時間切れ */

    st = tc_session_stats(s);
    CHECK(st.elapsed_ms == 1000);
    CHECK(st.correct_chars == 2);
    CHECK(st.completed == 0);
    tc_session_free(s);
}

/* "print" を 1 問だけ、elapsed_ms ミリ秒で入力したセッションを作る */
static tc_session *make_session(tc_input_mode mode, uint32_t elapsed_ms)
{
    uint32_t p[256];
    size_t n = cps("print", p);
    tc_session *s = tc_session_new(mode);
    tc_session_set_problem(s, p, n);
    tc_session_input_utf8(s, "prinx", 5, 1000);  /* x は誤入力 */
    tc_session_input_cp(s, 't', 1000 + elapsed_ms);
    tc_session_finish(s, 1000 + elapsed_ms);
    return s;
}

/* SQL で整数を1つ取り出す（テスト用） */
static long long sql_int(const char *path, const char *sql)
{
    sqlite3 *db;
    sqlite3_stmt *st;
    long long v = -1;
    sqlite3_open(path, &db);
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) {
            v = sqlite3_column_int64(st, 0);
        }
        sqlite3_finalize(st);
    }
    sqlite3_close(db);
    return v;
}

/* 履歴の集計・書き出し（フェーズ2）。test_history で保存した4件を使う */
static void test_history_phase2(tc_history *h)
{
    tc_history_condition *conds = NULL;
    tc_history_row *rows = NULL;
    tc_trend_point *pts = NULL;
    tc_history_totals tot;
    size_t n = 0, i;
    char day[16];
    time_t t0 = (time_t)1796551200;

    /* 期待する日付（地方時） */
    strftime(day, sizeof(day), "%Y-%m-%d", localtime(&t0));

    /* 条件: 最後に練習した「誤入力も残す」が先頭 */
    CHECK(tc_history_conditions(h, &conds, &n) == TC_OK && n == 2);
    if (n == 2) {
        CHECK(strcmp(conds[0].judge, "free") == 0 && conds[0].sessions == 1);
        CHECK(strcmp(conds[1].judge, "strict") == 0 && conds[1].sessions == 3);
        CHECK(strcmp(conds[1].genre, "Python") == 0 && strcmp(conds[1].set_id, "06_Python_100") == 0);
    }

    /* 一覧: 新しい順、条件で絞り込み、件数制限 */
    CHECK(tc_history_list(h, NULL, 0, &rows, &n) == TC_OK && n == 4);
    if (n == 4) {
        CHECK(rows[0].id == 4 && rows[3].id == 1);
        CHECK(rows[3].stats.elapsed_ms == 20000 && rows[3].stats.correct_chars == 5);
        CHECK(strncmp(rows[3].local_time, day, 10) == 0);
    }
    tc_history_free(rows);
    if (conds != NULL) {
        CHECK(tc_history_list(h, &conds[1], 0, &rows, &n) == TC_OK && n == 3);
        tc_history_free(rows);
        CHECK(tc_history_list(h, &conds[1], 2, &rows, &n) == TC_OK && n == 2);
        tc_history_free(rows);

        /* 成長曲線（1回ごと）: 10秒未満の3件目は含めない。移動平均は (15 + 30) / 2 */
        CHECK(tc_history_trend(h, &conds[1], TC_PERIOD_SESSION, &pts, &n) == TC_OK && n == 2);
        if (n == 2) {
            CHECK(pts[0].cpm > 14.9 && pts[0].cpm < 15.1);
            CHECK(pts[1].cpm > 29.9 && pts[1].cpm < 30.1);
            CHECK(pts[1].cpm_average > 22.4 && pts[1].cpm_average < 22.6);
            CHECK(pts[0].label[0] != '\0');
        }
        tc_history_free(pts);

        /* 日別・週別・月別: 2件をまとめて 10文字 / 30秒 = 20文字/分、正確性 10/12 */
        for (i = TC_PERIOD_DAY; i <= TC_PERIOD_MONTH; i++) {
            CHECK(tc_history_trend(h, &conds[1], (tc_period)i, &pts, &n) == TC_OK && n == 1);
            if (n == 1) {
                CHECK(pts[0].cpm > 19.9 && pts[0].cpm < 20.1);
                CHECK(pts[0].accuracy > 83.3 && pts[0].accuracy < 83.4);
                CHECK(pts[0].sessions == 2);
                if (i == TC_PERIOD_DAY) {
                    CHECK(strcmp(pts[0].label, day) == 0);
                }
                if (i == TC_PERIOD_MONTH) {
                    CHECK(strncmp(pts[0].label, day, 7) == 0 && strlen(pts[0].label) == 7);
                }
            }
            tc_history_free(pts);
        }

        CHECK(tc_history_get_totals(h, &conds[1], &tot) == TC_OK && tot.sessions == 3);
    }
    tc_history_free(conds);

    /* 累計（4件目は「誤入力も残す」で x が残ったまま t を入力したので完了せず、正しい文字は4） */
    CHECK(tc_history_get_totals(h, NULL, &tot) == TC_OK);
    CHECK(tot.sessions == 4 && tot.elapsed_ms == 52000 && tot.correct_chars == 19 && tot.attempts == 24);

    /* 書き出し */
    CHECK(tc_history_export_csv(h, "tc_test_export.csv") == TC_OK);
    CHECK(tc_history_export_json(h, "tc_test_export.json") == TC_OK);
    {
        FILE *fp = fopen("tc_test_export.csv", "rb");
        char line[1024];
        int lines = 0, bom = 0;
        if (fp != NULL) {
            while (fgets(line, sizeof(line), fp) != NULL) {
                if (lines == 0) {
                    bom = (memcmp(line, "\xEF\xBB\xBF", 3) == 0);
                }
                lines++;
            }
            fclose(fp);
        }
        CHECK(bom && lines == 5);
    }
    CHECK(tc_history_export_csv(h, "存在しないフォルダ/x.csv") == TC_ERR_IO);
}

static void test_history(void)
{
    const char *path = "tc_test_history.sqlite3";
    tc_history *h = NULL;
    tc_session_info info;
    tc_history_compare cmp;
    tc_session *s;
    int64_t id1 = 0, id2 = 0, id3 = 0, id4 = 0, count = -1;

    remove(path);
    CHECK(tc_history_open(&h, path) == TC_OK);
    if (h == NULL) {
        return;
    }
    CHECK(tc_history_count(h, &count) == TC_OK && count == 0);

    memset(&info, 0, sizeof(info));
    info.started_unix = 1796551200; /* 2026-12-06T10:00:00Z */
    info.set_id = "06_Python_100";
    info.set_version = 0x0123456789abcdefULL;
    info.genre = "Python";
    info.practice = "free";
    info.input_method = "";
    info.platform = "test";
    info.app_version = "0.1.0";

    /* 入力なしは保存しない */
    s = tc_session_new(TC_MODE_STRICT);
    CHECK(tc_history_save(h, &info, s, NULL) == TC_ERR_EMPTY);
    tc_session_free(s);

    /* 1回目: 20秒で5文字 = 15文字/分 */
    s = make_session(TC_MODE_STRICT, 20000);
    CHECK(tc_history_save(h, &info, s, &id1) == TC_OK);
    tc_session_free(s);
    CHECK(tc_history_compare_with_past(h, id1, &cmp) == TC_OK);
    CHECK(cmp.eligible && !cmp.has_best && cmp.is_new_best && !cmp.has_previous);

    /* 2回目: 10秒で5文字 = 30文字/分 → 自己ベスト更新 */
    s = make_session(TC_MODE_STRICT, 10000);
    CHECK(tc_history_save(h, &info, s, &id2) == TC_OK);
    tc_session_free(s);
    CHECK(tc_history_compare_with_past(h, id2, &cmp) == TC_OK);
    CHECK(cmp.has_best && cmp.best_cpm > 14.9 && cmp.best_cpm < 15.1);
    CHECK(cmp.is_new_best);
    CHECK(cmp.has_previous && cmp.prev_cpm > 14.9 && cmp.prev_cpm < 15.1);
    CHECK(cmp.prev_accuracy > 83.3 && cmp.prev_accuracy < 83.4); /* 5/6 */

    /* 3回目: 2秒（短すぎる）→ 比較対象外。過去のベストは 30 */
    s = make_session(TC_MODE_STRICT, 2000);
    CHECK(tc_history_save(h, &info, s, &id3) == TC_OK);
    tc_session_free(s);
    CHECK(tc_history_compare_with_past(h, id3, &cmp) == TC_OK);
    CHECK(!cmp.eligible && !cmp.is_new_best);
    CHECK(cmp.has_best && cmp.best_cpm > 29.9 && cmp.best_cpm < 30.1);

    /* 判定方式が違えば別条件 */
    s = make_session(TC_MODE_FREE, 20000);
    CHECK(tc_history_save(h, &info, s, &id4) == TC_OK);
    tc_session_free(s);
    CHECK(tc_history_compare_with_past(h, id4, &cmp) == TC_OK);
    CHECK(!cmp.has_best && !cmp.has_previous);

    CHECK(tc_history_count(h, &count) == TC_OK && count == 4);
    test_history_phase2(h);
    tc_history_close(h);

    /* 保存内容の確認 */
    CHECK(sql_int(path, "SELECT COUNT(*) FROM events WHERE session_id = 1;") == 6);
    CHECK(sql_int(path, "SELECT COUNT(*) FROM events WHERE session_id = 1 AND correct = 0"
                        " AND expected = 116 AND actual = 120;") == 1); /* t を x と誤入力 */
    CHECK(sql_int(path, "SELECT COUNT(*) FROM session_problems WHERE text = 'print'"
                        " AND problem_id = '2f0792248c7d6068';") == 4);
    CHECK(sql_int(path, "SELECT COUNT(*) FROM sessions WHERE started_at = '2026-12-06T10:00:00Z'"
                        " AND set_version = '0123456789abcdef';") == 4);

    /* 開き直しても版は変わらず、記録も残る */
    CHECK(tc_history_open(&h, path) == TC_OK);
    CHECK(tc_history_count(h, &count) == TC_OK && count == 4);
    tc_history_close(h);

    /* 目標と設定 */
    CHECK(tc_history_open(&h, path) == TC_OK);
    if (h != NULL) {
        tc_goal g, g2;
        tc_stats st;
        tc_goal_state cs, as;
        char buf[16];

        CHECK(tc_history_get_goal(h, "06_Python_100", &g) == TC_OK && !g.has_cpm && !g.has_accuracy);
        tc_goal_evaluate(&g, NULL, &cs, &as);
        CHECK(cs == TC_GOAL_NONE && as == TC_GOAL_NONE);

        memset(&g, 0, sizeof(g));
        g.has_cpm = 1;
        g.cpm = 200.0;
        CHECK(tc_history_set_goal(h, "06_Python_100", &g) == TC_OK);
        CHECK(tc_history_get_goal(h, "06_Python_100", &g2) == TC_OK);
        CHECK(g2.has_cpm && g2.cpm > 199.9 && g2.cpm < 200.1 && !g2.has_accuracy);
        g.has_accuracy = 1;
        g.accuracy = 95.0;
        CHECK(tc_history_set_goal(h, "06_Python_100", &g) == TC_OK);
        CHECK(tc_history_get_goal(h, "06_Python_100", &g2) == TC_OK && g2.has_cpm && g2.has_accuracy);
        CHECK(tc_history_get_goal(h, "01_国語_300", &g2) == TC_OK && !g2.has_cpm);

        /* 判定: 60秒で 210 文字・正確性 210/230 ≒ 91.3% → 速度は達成、正確性は未達成 */
        memset(&st, 0, sizeof(st));
        st.elapsed_ms = 60000;
        st.correct_chars = 210;
        st.attempts = 230;
        st.correct_attempts = 210;
        tc_goal_evaluate(&g, &st, &cs, &as);
        CHECK(cs == TC_GOAL_MET && as == TC_GOAL_NOT_MET);
        st.elapsed_ms = 5000; /* 短すぎる */
        tc_goal_evaluate(&g, &st, &cs, &as);
        CHECK(cs == TC_GOAL_SHORT && as == TC_GOAL_SHORT);

        /* 両方なしで削除 */
        memset(&g, 0, sizeof(g));
        CHECK(tc_history_set_goal(h, "06_Python_100", &g) == TC_OK);
        CHECK(tc_history_get_goal(h, "06_Python_100", &g2) == TC_OK && !g2.has_cpm && !g2.has_accuracy);

        CHECK(tc_history_get_setting(h, "keyboard", "jis", buf, sizeof(buf)) == TC_OK && strcmp(buf, "jis") == 0);
        CHECK(tc_history_set_setting(h, "keyboard", "us") == TC_OK);
        CHECK(tc_history_get_setting(h, "keyboard", "jis", buf, sizeof(buf)) == TC_OK && strcmp(buf, "us") == 0);
        tc_history_close(h);
    }

    /* 版 1 のデータベースを開くと版 2 に移行し、記録は残る */
    {
        sqlite3 *db;
        sqlite3_open(path, &db);
        sqlite3_exec(db, "DROP TABLE goals; DROP TABLE settings;"
                         "UPDATE meta SET value = '1' WHERE key = 'schema_version';", NULL, NULL, NULL);
        sqlite3_close(db);
    }
    CHECK(sql_int(path, "SELECT COUNT(*) FROM sqlite_master WHERE name = 'goals';") == 0);
    CHECK(tc_history_open(&h, path) == TC_OK);
    if (h != NULL) {
        tc_goal g;
        CHECK(tc_history_count(h, &count) == TC_OK && count == 4);
        CHECK(tc_history_get_goal(h, "06_Python_100", &g) == TC_OK && !g.has_cpm);
        tc_history_close(h);
    }
    CHECK(sql_int(path, "SELECT value FROM meta WHERE key = 'schema_version';") == 2);
    CHECK(sql_int(path, "SELECT COUNT(*) FROM sqlite_master WHERE name IN ('goals', 'settings');") == 2);

    /* 新しい版のアプリで作られたデータベースは開かない */
    {
        sqlite3 *db;
        sqlite3_open(path, &db);
        sqlite3_exec(db, "UPDATE meta SET value = '99' WHERE key = 'schema_version';", NULL, NULL, NULL);
        sqlite3_close(db);
    }
    h = NULL;
    CHECK(tc_history_open(&h, path) == TC_ERR_VERSION && h == NULL);
    remove(path);
}

/* 苦手分析用の練習を1回保存する */
static void save_weak_session(tc_history *h, int64_t started, tc_input_mode mode,
                              const char *problem, const char *keys)
{
    tc_session_info info;
    uint32_t p[256];
    size_t n = cps(problem, p);
    tc_session *s = tc_session_new(mode);
    uint64_t t = 1000;
    const char *k;

    memset(&info, 0, sizeof(info));
    info.started_unix = started;
    info.set_id = "weak";
    info.genre = "weak";
    info.practice = "free";
    info.input_method = "";
    info.platform = "test";
    info.app_version = "0";
    tc_session_set_problem(s, p, n);
    for (k = keys; *k; k++, t += 200) {
        if (*k == '<') {
            tc_session_backspace(s, t);   /* '<' は Backspace */
        } else {
            tc_session_input_cp(s, (uint32_t)(unsigned char)*k, t);
        }
    }
    tc_session_finish(s, t + 20000);
    CHECK(tc_history_save(h, &info, s, NULL) == TC_OK);
    tc_session_free(s);
}

static void test_weak(void)
{
    const char *path = "tc_test_weak.sqlite3";
    const int64_t now = 1796551200;
    tc_history *h = NULL;
    tc_weak_report r;
    const tc_weak_char *c;

    /* 誤入力の種類 */
    CHECK(tc_weak_classify('a', 'A', 0, 0) == TC_ERR_KIND_CASE);
    CHECK(tc_weak_classify('(', 0xFF08, 0, 0) == TC_ERR_KIND_WIDTH);  /* （ */
    CHECK(tc_weak_classify(' ', 0x3000, 0, 0) == TC_ERR_KIND_WIDTH);
    CHECK(tc_weak_classify('i', 'n', 'r', 'n') == TC_ERR_KIND_SKIP);
    CHECK(tc_weak_classify('n', 'i', 'i', 't') == TC_ERR_KIND_REPEAT);
    CHECK(tc_weak_classify('b', 'd', 'a', 'c') == TC_ERR_KIND_OTHER);
    CHECK(tc_weak_level_of(9, 0) == TC_LEVEL_NODATA);
    CHECK(tc_weak_level_of(100, 2) == TC_LEVEL_GOOD);
    CHECK(tc_weak_level_of(100, 5) == TC_LEVEL_PRACTICE);
    CHECK(tc_weak_level_of(100, 8) == TC_LEVEL_WEAK);

    remove(path);
    CHECK(tc_history_open(&h, path) == TC_OK);
    if (h == NULL) {
        return;
    }
    /* 1日前: 「abc」で b を x と打ち間違え（STRICT） */
    save_weak_session(h, now - 86400, TC_MODE_STRICT, "abc", "axbc");
    /*
     * 1日前: 「print」で i を重ねて打ち（FREE）、誤りが残ったまま n を入力、2回消して打ち直す。
     * 誤りが残っている間の n は数えない
     */
    save_weak_session(h, now - 86400, TC_MODE_FREE, "print", "priin<<nt");
    /* 40日前: 「abc」で a を A と打ち間違え */
    save_weak_session(h, now - 40 * 86400, TC_MODE_STRICT, "abc", "Aabc");

    /* 40日前だけに出た問題 */
    save_weak_session(h, now - 40 * 86400, TC_MODE_STRICT, "zz", "zz");

    /* 直近30日（40日前の「zz」は比較期間なので問題の一覧には出ない） */
    CHECK(tc_weak_analyze(h, NULL, 30, now, &r) == TC_OK);
    CHECK(r.sessions == 2 && r.attempts == 10 && r.misses == 2);
    CHECK(r.char_count == 9 && r.problem_count == 2);  /* z は比較期間だけの文字 */
    CHECK(r.error_kinds[TC_ERR_KIND_OTHER] == 1 && r.error_kinds[TC_ERR_KIND_REPEAT] == 1);
    CHECK(r.error_kinds[TC_ERR_KIND_CASE] == 0);
    c = tc_weak_find_char(&r, 'b');
    CHECK(c != NULL && c->attempts == 2 && c->misses == 1 && c->confused_with == 'x');
    c = tc_weak_find_char(&r, 'n');
    CHECK(c != NULL && c->attempts == 2 && c->misses == 1 && c->confused_with == 'i');
    c = tc_weak_find_char(&r, 'a');
    CHECK(c != NULL && c->attempts == 1 && c->misses == 0 && c->prev_attempts == 2 && c->prev_misses == 1);
    c = tc_weak_find_char(&r, 'z');
    CHECK(c != NULL && c->attempts == 0 && c->prev_attempts == 2);
    CHECK(tc_weak_find_char(&r, 'q') == NULL);
    if (r.problem_count == 2) {
        /* 「abc」は 1/4、「print」は 1/6 */
        CHECK(strcmp(r.problems[0].text, "abc") == 0 && r.problems[0].shown == 1);
        CHECK(r.problems[0].attempts == 4 && r.problems[0].misses == 1);
        CHECK(r.problems[0].id == tc_problem_id("abc", 3));
        CHECK(strcmp(r.problems[1].text, "print") == 0 && r.problems[1].attempts == 6);
    }
    tc_weak_report_free(&r);

    /* 全期間 */
    CHECK(tc_weak_analyze(h, NULL, 0, now, &r) == TC_OK);
    CHECK(r.sessions == 4 && r.attempts == 16 && r.misses == 3 && r.problem_count == 3);
    CHECK(r.error_kinds[TC_ERR_KIND_CASE] == 1);
    c = tc_weak_find_char(&r, 'a');
    CHECK(c != NULL && c->attempts == 3 && c->misses == 1 && c->prev_attempts == 0);
    CHECK(c != NULL && c->confused_with == 'A');
    tc_weak_report_free(&r);

    /* 問題セットで絞り込み */
    CHECK(tc_weak_analyze(h, "other", 0, now, &r) == TC_OK);
    CHECK(r.sessions == 0 && r.char_count == 0 && r.problem_count == 0);
    tc_weak_report_free(&r);
    tc_history_close(h);
    remove(path);

    /* 出題の重み */
    {
        tc_weak_char wc[2];
        tc_weak_report wr;
        tc_problemset ps;
        double w[3];
        const char *buf = "abc\nxyz\nbbb\n";

        memset(&wr, 0, sizeof(wr));
        memset(wc, 0, sizeof(wc));
        wc[0].cp = 'a';
        wc[0].attempts = 100;
        wc[0].misses = 1;     /* 得意: 重みは増えない */
        wc[1].cp = 'b';
        wc[1].attempts = 100;
        wc[1].misses = 13;    /* 13% → 基準超過 10% → 20 × 0.1 = 2 */
        wr.chars = wc;
        wr.char_count = 2;
        CHECK(tc_problemset_load_buffer(&ps, buf, strlen(buf)) == TC_OK);
        tc_weak_weights(&wr, &ps, w);
        CHECK(w[0] > 2.99 && w[0] < 3.01);
        CHECK(w[1] > 0.99 && w[1] < 1.01);
        CHECK(w[2] > 2.99 && w[2] < 3.01);   /* 同じ文字は1回だけ数える */
        tc_weak_weights(NULL, &ps, w);
        CHECK(w[0] > 0.99 && w[0] < 1.01);
        tc_problemset_free(&ps);

        w[0] = 1.0;
        w[1] = 3.0;
        CHECK(tc_weak_pick(w, 2, 0.0) == 0);
        CHECK(tc_weak_pick(w, 2, 0.2) == 0);
        CHECK(tc_weak_pick(w, 2, 0.3) == 1);
        CHECK(tc_weak_pick(w, 2, 0.9999) == 1);
    }
}

static void test_keyboard(void)
{
    const tc_keyboard *jis = tc_keyboard_get(TC_KB_JIS);
    const tc_keyboard *us = tc_keyboard_get(TC_KB_US);
    size_t k, i;
    int shift;

    CHECK(jis != NULL && us != NULL && tc_keyboard_get(TC_KB_COUNT) == NULL);
    if (jis == NULL || us == NULL) {
        return;
    }
    CHECK(jis->width > 14.99f && jis->width < 15.01f && us->width > 14.99f && us->width < 15.01f);

    /* 英字: 同じ位置・同じ指 */
    CHECK(tc_keyboard_lookup(jis, 'f', &k, &shift) && !shift && jis->keys[k].home);
    CHECK(jis->keys[k].finger == TC_FINGER_L_INDEX && strcmp(jis->keys[k].label, "F") == 0);
    CHECK(tc_keyboard_lookup(us, 'P', &k, &shift) && shift && us->keys[k].finger == TC_FINGER_R_PINKY);
    CHECK(tc_keyboard_lookup(us, ' ', &k, &shift) && !shift && us->keys[k].role == TC_KEY_SPACE);

    /* 記号: 配列で位置が違う */
    CHECK(tc_keyboard_lookup(jis, '(', &k, &shift) && shift && jis->keys[k].base == '8');
    CHECK(tc_keyboard_lookup(us, '(', &k, &shift) && shift && us->keys[k].base == '9');
    CHECK(tc_keyboard_lookup(jis, '@', &k, &shift) && !shift && jis->keys[k].finger == TC_FINGER_R_PINKY);
    CHECK(tc_keyboard_lookup(us, '@', &k, &shift) && shift && us->keys[k].base == '2');
    CHECK(tc_keyboard_lookup(jis, ':', &k, &shift) && !shift);
    CHECK(tc_keyboard_lookup(us, ':', &k, &shift) && shift && us->keys[k].base == ';');
    CHECK(tc_keyboard_lookup(jis, '_', &k, &shift) && shift && jis->keys[k].base == 0);
    CHECK(tc_keyboard_lookup(jis, '\\', &k, &shift) && !shift && strcmp(jis->keys[k].label, "\xC2\xA5") == 0);
    CHECK(tc_keyboard_lookup(jis, 0xA5, &k, &shift) && !shift);
    CHECK(tc_keyboard_lookup(jis, '"', &k, &shift) && shift && jis->keys[k].base == '2');

    /* 直接入力できない文字 */
    CHECK(!tc_keyboard_lookup(jis, 0x3042, &k, &shift));   /* あ */
    CHECK(!tc_keyboard_lookup(us, 0xFF08, &k, &shift));    /* （ */
    CHECK(!tc_keyboard_lookup(us, 0xA5, &k, &shift));

    /* 印字できる ASCII はすべて両方の配列で打てる */
    for (i = 0x20; i < 0x7F; i++) {
        CHECK(tc_keyboard_lookup(jis, (uint32_t)i, NULL, NULL) && tc_keyboard_lookup(us, (uint32_t)i, NULL, NULL));
    }

    /* Shift は反対の手 */
    k = tc_keyboard_shift_key(jis, TC_FINGER_L_INDEX);
    CHECK(k != (size_t)-1 && jis->keys[k].role == TC_KEY_SHIFT_R);
    k = tc_keyboard_shift_key(us, TC_FINGER_R_PINKY);
    CHECK(k != (size_t)-1 && us->keys[k].role == TC_KEY_SHIFT_L);

    CHECK(tc_keyboard_from_name("us") == TC_KB_US && tc_keyboard_from_name("xx") == TC_KB_JIS);
    CHECK(strcmp(tc_keyboard_setting_name(TC_KB_US), "us") == 0);
    CHECK(strcmp(tc_finger_name(TC_FINGER_R_INDEX), "右手人差し指") == 0);
}

static void load_files(int argc, char **argv)
{
    int i;
    for (i = 1; i < argc; i++) {
        tc_problemset ps;
        tc_status st = tc_problemset_load_file(&ps, argv[i]);
        if (st == TC_OK) {
            char hex[17];
            tc_problem_id_hex(ps.items[0].id, hex);
            printf("%s: %lu 問（1問目 ID=%s 「%s」）\n",
                   argv[i], (unsigned long)ps.count, hex, ps.items[0].utf8);
            tc_problemset_free(&ps);
        } else {
            printf("%s: %s\n", argv[i], tc_status_message(st));
        }
    }
}

/*
 * 書式指定子（%d・%.1f・%s など）を順に取り出して out に並べる（%% は含めない）。
 * 例: "残り %.1f 秒（%s）" → "%.1f|%s|"
 */
static void lang_specs(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    out[0] = '\0';
    while (*s != '\0') {
        const char *st;
        if (*s != '%') {
            s++;
            continue;
        }
        if (s[1] == '%') {
            s += 2;
            continue;
        }
        st = s++;
        /* フラグ・幅・精度・長さ修飾子を読み飛ばし、変換文字で止める */
        while (*s != '\0' && strchr("-+ #0123456789.hlLzjt", *s) != NULL) {
            s++;
        }
        if (*s != '\0') {
            s++;
        }
        while (st < s && n + 2 < cap) {
            out[n++] = *st++;
        }
        if (n + 1 < cap) {
            out[n++] = '|';
        }
        out[n] = '\0';
    }
}

static void test_lang(void)
{
    int id, lang, bad = 0;

    /* 言語コードの判定 */
    CHECK(tc_lang_from_code("ja") == TC_LANG_JA);
    CHECK(tc_lang_from_code("ja-JP") == TC_LANG_JA);
    CHECK(tc_lang_from_code("ja_JP") == TC_LANG_JA);
    CHECK(tc_lang_from_code("JA") == TC_LANG_JA);
    CHECK(tc_lang_from_code(NULL) == TC_LANG_JA);
    CHECK(tc_lang_from_code("") == TC_LANG_JA);
    CHECK(tc_lang_from_code("en") == TC_LANG_EN);
    CHECK(tc_lang_from_code("en-US") == TC_LANG_EN);
    CHECK(tc_lang_from_code("fr-FR") == TC_LANG_EN);
    CHECK(tc_lang_from_code("jv") == TC_LANG_EN);
    CHECK(tc_lang_from_code("jav") == TC_LANG_EN);

    /* 全項目に両方の言語があり、書式指定子の並びが一致していること */
    for (id = 0; id < TS_COUNT; id++) {
        char ja[128], other[128];
        for (lang = 0; lang < TC_LANG_COUNT; lang++) {
            if (tc_str_in((tc_lang)lang, (tc_str_id)id)[0] == '\0') {
                printf("  文字列がありません: ID %d 言語 %d\n", id, lang);
                bad++;
            }
        }
        lang_specs(tc_str_in(TC_LANG_JA, (tc_str_id)id), ja, sizeof(ja));
        for (lang = 1; lang < TC_LANG_COUNT; lang++) {
            lang_specs(tc_str_in((tc_lang)lang, (tc_str_id)id), other, sizeof(other));
            if (strcmp(ja, other) != 0) {
                printf("  書式指定子が一致しません: ID %d 言語 %d（%s と %s）\n", id, lang, ja, other);
                bad++;
            }
        }
    }
    CHECK(bad == 0);

    /* 範囲外は空文字列 */
    CHECK(strcmp(tc_str_in(TC_LANG_JA, TS_COUNT), "") == 0);

    /* 切り替え */
    tc_lang_set(TC_LANG_EN);
    CHECK(tc_lang_get() == TC_LANG_EN);
    CHECK(strcmp(tc_status_message(TC_ERR_IO), "Could not read the file") == 0);
    tc_lang_set(TC_LANG_JA);
    CHECK(strcmp(tc_status_message(TC_ERR_IO), "ファイルを読み込めませんでした") == 0);
    CHECK(strcmp(tc_str(TS_START), "開始") == 0);
}

int main(int argc, char **argv)
{
#ifdef _WIN32
    /* 結果を UTF-8 で表示し、引数を UTF-8 で受け取る */
    char **wargv = utf8_argv(&argc);
    if (wargv != NULL) {
        argv = wargv;
    }
    SetConsoleOutputCP(CP_UTF8);
#endif
    test_byte_order();
    test_utf8();
    test_problemset();
    test_strict();
    test_free();
    test_ime_and_time_limit();
    test_ime_wrong_phrase();
    test_pause_between();
    test_history();
    test_weak();
    test_keyboard();
    test_lang();
    load_files(argc, argv);

    printf("テスト %d 件中 %d 件失敗\n", g_count, g_fail);
    return g_fail == 0 ? 0 : 1;
}
