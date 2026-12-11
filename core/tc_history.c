/*
 * tc_history.c - 練習履歴の保存（SQLite）
 */
#include "tc_history_internal.h"
#include "tc_problemset.h"
#include "tc_utf8.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* 版 1 のテーブル定義 */
static const char *SCHEMA_V1 =
    "CREATE TABLE sessions("
    "  id INTEGER PRIMARY KEY,"
    "  started_at TEXT NOT NULL,"         /* 開始日時（UTC、ISO 8601） */
    "  set_id TEXT NOT NULL,"             /* 問題セットID */
    "  set_version TEXT NOT NULL,"        /* 問題セットの版（16進） */
    "  genre TEXT NOT NULL,"
    "  practice TEXT NOT NULL,"           /* free / timed */
    "  judge TEXT NOT NULL,"              /* strict / free */
    "  input_method TEXT NOT NULL,"
    "  time_limit_ms INTEGER NOT NULL,"   /* 0 は制限なし */
    "  elapsed_ms INTEGER NOT NULL,"
    "  correct_chars INTEGER NOT NULL,"
    "  attempts INTEGER NOT NULL,"
    "  correct_attempts INTEGER NOT NULL,"
    "  misses INTEGER NOT NULL,"
    "  corrections INTEGER NOT NULL,"
    "  completed INTEGER NOT NULL,"
    "  platform TEXT NOT NULL,"
    "  app_version TEXT NOT NULL"
    ");"
    "CREATE INDEX sessions_condition ON sessions"
    "  (set_id, practice, judge, input_method, time_limit_ms);"
    "CREATE TABLE session_problems("
    "  session_id INTEGER NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,"
    "  seq INTEGER NOT NULL,"             /* 出題順（events.problem_seq と対応） */
    "  problem_id TEXT NOT NULL,"         /* 問題ID（16進） */
    "  text TEXT NOT NULL,"
    "  PRIMARY KEY (session_id, seq)"
    ");"
    "CREATE TABLE events("
    "  session_id INTEGER NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,"
    "  seq INTEGER NOT NULL,"
    "  t_ms INTEGER NOT NULL,"            /* 最初の入力からの経過ミリ秒 */
    "  problem_seq INTEGER NOT NULL,"
    "  pos INTEGER NOT NULL,"             /* 問題文中の位置 */
    "  expected INTEGER NOT NULL,"        /* 入力すべき文字（Unicode コードポイント、範囲外は 0） */
    "  actual INTEGER NOT NULL,"          /* 入力された文字（Backspace は削除された文字） */
    "  kind INTEGER NOT NULL,"            /* 0: 文字 1: Backspace */
    "  correct INTEGER NOT NULL,"
    "  PRIMARY KEY (session_id, seq)"
    ");";

/* 版 2: 目標と設定 */
static const char *SCHEMA_V2 =
    "CREATE TABLE goals("
    "  set_id TEXT PRIMARY KEY,"          /* 問題セットID（ジャンルごとに目標を持つ） */
    "  target_cpm REAL,"                  /* 入力速度の目標（NULL は未設定） */
    "  target_accuracy REAL,"             /* 正確性の目標（%、NULL は未設定） */
    "  updated_at TEXT NOT NULL"
    ");"
    "CREATE TABLE settings("
    "  key TEXT PRIMARY KEY,"
    "  value TEXT NOT NULL"
    ");";

/* 比較条件が同じ記録を絞り込む WHERE 句（?1 は基準となる記録の id） */
#define SAME_CONDITION \
    " FROM sessions AS p, sessions AS c" \
    " WHERE c.id = ?1 AND p.id <> c.id" \
    "   AND p.set_id = c.set_id AND p.practice = c.practice AND p.judge = c.judge" \
    "   AND p.input_method = c.input_method AND p.time_limit_ms = c.time_limit_ms" \
    "   AND p.elapsed_ms >= ?2"

#define TC_STR2(x) #x
#define TC_STR(x) TC_STR2(x)

static tc_status exec_sql(sqlite3 *db, const char *sql)
{
    return (sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK) ? TC_OK : TC_ERR_DB;
}

/* 1つの整数を返す SQL を実行する（行がなければ found = 0） */
static tc_status query_int(sqlite3 *db, const char *sql, int64_t *out, int *found)
{
    sqlite3_stmt *st = NULL;
    int rc;

    *found = 0;
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        *out = sqlite3_column_int64(st, 0);
        *found = 1;
    }
    sqlite3_finalize(st);
    return (rc == SQLITE_ROW || rc == SQLITE_DONE) ? TC_OK : TC_ERR_DB;
}

/* データベースを最新の版にする */
static tc_status migrate(sqlite3 *db)
{
    int64_t version = 0;
    int found;
    tc_status st;

    st = exec_sql(db, "CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT NOT NULL);");
    if (st != TC_OK) {
        return st;
    }
    st = query_int(db, "SELECT CAST(value AS INTEGER) FROM meta WHERE key = 'schema_version';",
                   &version, &found);
    if (st != TC_OK) {
        return st;
    }
    if (version > TC_HISTORY_SCHEMA_VERSION) {
        return TC_ERR_VERSION;
    }
    if (version == TC_HISTORY_SCHEMA_VERSION) {
        return TC_OK;
    }

    if (exec_sql(db, "BEGIN;") != TC_OK) {
        return TC_ERR_DB;
    }
    if (version < 1) {
        if (exec_sql(db, SCHEMA_V1) != TC_OK) {
            exec_sql(db, "ROLLBACK;");
            return TC_ERR_DB;
        }
    }
    if (version < 2) {
        if (exec_sql(db, SCHEMA_V2) != TC_OK) {
            exec_sql(db, "ROLLBACK;");
            return TC_ERR_DB;
        }
    }
    /* 版 3 以降を追加するときは、ここに if (version < 3) { ... } を足していく */
    if (exec_sql(db, "INSERT OR REPLACE INTO meta(key, value) VALUES('schema_version', '" TC_STR(TC_HISTORY_SCHEMA_VERSION) "');") != TC_OK ||
        exec_sql(db, "COMMIT;") != TC_OK) {
        exec_sql(db, "ROLLBACK;");
        return TC_ERR_DB;
    }
    return TC_OK;
}

tc_status tc_history_open(tc_history **out, const char *path)
{
    tc_history *h;
    tc_status st;

    if (out == NULL || path == NULL) {
        return TC_ERR_ARG;
    }
    *out = NULL;
    h = (tc_history *)calloc(1, sizeof(tc_history));
    if (h == NULL) {
        return TC_ERR_NOMEM;
    }
    if (sqlite3_open_v2(path, &h->db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL) != SQLITE_OK) {
        tc_history_close(h);
        return TC_ERR_DB;
    }
    sqlite3_busy_timeout(h->db, 2000);
    st = exec_sql(h->db, "PRAGMA foreign_keys = ON;");
    if (st == TC_OK) {
        st = migrate(h->db);
    }
    if (st != TC_OK) {
        tc_history_close(h);
        return st;
    }
    *out = h;
    return TC_OK;
}

void tc_history_close(tc_history *h)
{
    if (h == NULL) {
        return;
    }
    if (h->db != NULL) {
        sqlite3_close(h->db);
    }
    free(h);
}

/* UNIX 時間を「2026-12-06T10:00:00Z」の形式にする */
static void format_utc(int64_t unix_sec, char *buf, size_t size)
{
    time_t t = (time_t)unix_sec;
    struct tm *tm = gmtime(&t);

    if (tm == NULL || strftime(buf, size, "%Y-%m-%dT%H:%M:%SZ", tm) == 0) {
        buf[0] = '\0';
    }
}

static const char *nz(const char *s)
{
    return (s == NULL) ? "" : s;
}

tc_status tc_history_save(tc_history *h, const tc_session_info *info,
                          const tc_session *s, int64_t *out_id)
{
    static const char *SQL_SESSION =
        "INSERT INTO sessions(started_at, set_id, set_version, genre, practice, judge,"
        " input_method, time_limit_ms, elapsed_ms, correct_chars, attempts, correct_attempts,"
        " misses, corrections, completed, platform, app_version)"
        " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?);";
    static const char *SQL_PROBLEM =
        "INSERT INTO session_problems(session_id, seq, problem_id, text) VALUES(?,?,?,?);";
    static const char *SQL_EVENT =
        "INSERT INTO events(session_id, seq, t_ms, problem_seq, pos, expected, actual, kind, correct)"
        " VALUES(?,?,?,?,?,?,?,?,?);";

    sqlite3_stmt *st = NULL;
    tc_stats stats;
    char started[32];
    char version_hex[17];
    const tc_event *ev;
    size_t ev_count, i, nprob;
    sqlite3_int64 id;
    int ok = 1;

    if (h == NULL || info == NULL || s == NULL || info->set_id == NULL) {
        return TC_ERR_ARG;
    }
    stats = tc_session_stats(s);
    if (stats.attempts == 0 && stats.corrections == 0) {
        return TC_ERR_EMPTY;
    }
    format_utc(info->started_unix, started, sizeof(started));
    tc_problem_id_hex(info->set_version, version_hex);

    if (exec_sql(h->db, "BEGIN;") != TC_OK) {
        return TC_ERR_DB;
    }

    /* セッション */
    if (sqlite3_prepare_v2(h->db, SQL_SESSION, -1, &st, NULL) != SQLITE_OK) {
        ok = 0;
    } else {
        sqlite3_bind_text(st, 1, started, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, info->set_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, version_hex, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 4, nz(info->genre), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 5, nz(info->practice), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 6, tc_session_mode(s) == TC_MODE_FREE ? "free" : "strict", -1, SQLITE_STATIC);
        sqlite3_bind_text(st, 7, nz(info->input_method), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 8, tc_session_time_limit(s));
        sqlite3_bind_int64(st, 9, stats.elapsed_ms);
        sqlite3_bind_int64(st, 10, stats.correct_chars);
        sqlite3_bind_int64(st, 11, stats.attempts);
        sqlite3_bind_int64(st, 12, stats.correct_attempts);
        sqlite3_bind_int64(st, 13, stats.misses);
        sqlite3_bind_int64(st, 14, stats.corrections);
        sqlite3_bind_int64(st, 15, stats.completed);
        sqlite3_bind_text(st, 16, nz(info->platform), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 17, nz(info->app_version), -1, SQLITE_TRANSIENT);
        ok = (sqlite3_step(st) == SQLITE_DONE);
        sqlite3_finalize(st);
        st = NULL;
    }
    id = sqlite3_last_insert_rowid(h->db);

    /* 出題した問題 */
    nprob = tc_session_problem_count(s);
    if (ok && sqlite3_prepare_v2(h->db, SQL_PROBLEM, -1, &st, NULL) != SQLITE_OK) {
        ok = 0;
    }
    for (i = 0; ok && i < nprob; i++) {
        uint64_t pid;
        char pid_hex[17];
        const char *text = tc_session_problem_utf8(s, i, &pid);

        tc_problem_id_hex(pid, pid_hex);
        sqlite3_reset(st);
        sqlite3_bind_int64(st, 1, id);
        sqlite3_bind_int64(st, 2, (sqlite3_int64)i);
        sqlite3_bind_text(st, 3, pid_hex, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 4, text, -1, SQLITE_TRANSIENT);
        ok = (sqlite3_step(st) == SQLITE_DONE);
    }
    sqlite3_finalize(st);
    st = NULL;

    /* 入力イベント */
    ev = tc_session_events(s, &ev_count);
    if (ok && sqlite3_prepare_v2(h->db, SQL_EVENT, -1, &st, NULL) != SQLITE_OK) {
        ok = 0;
    }
    for (i = 0; ok && i < ev_count; i++) {
        sqlite3_reset(st);
        sqlite3_bind_int64(st, 1, id);
        sqlite3_bind_int64(st, 2, (sqlite3_int64)i);
        sqlite3_bind_int64(st, 3, ev[i].t_ms);
        sqlite3_bind_int64(st, 4, ev[i].problem);
        sqlite3_bind_int64(st, 5, ev[i].pos);
        sqlite3_bind_int64(st, 6, ev[i].expected);
        sqlite3_bind_int64(st, 7, ev[i].actual);
        sqlite3_bind_int64(st, 8, ev[i].kind);
        sqlite3_bind_int64(st, 9, ev[i].correct);
        ok = (sqlite3_step(st) == SQLITE_DONE);
    }
    sqlite3_finalize(st);

    if (!ok || exec_sql(h->db, "COMMIT;") != TC_OK) {
        exec_sql(h->db, "ROLLBACK;");
        return TC_ERR_DB;
    }
    if (out_id != NULL) {
        *out_id = (int64_t)id;
    }
    return TC_OK;
}

tc_status tc_history_compare_with_past(tc_history *h, int64_t id, tc_history_compare *out)
{
    static const char *SQL_SELF =
        "SELECT elapsed_ms, correct_chars FROM sessions WHERE id = ?1;";
    static const char *SQL_BEST =
        "SELECT MAX(p.correct_chars * 60000.0 / p.elapsed_ms)" SAME_CONDITION ";";
    static const char *SQL_PREV =
        "SELECT p.correct_chars * 60000.0 / p.elapsed_ms,"
        "       CASE WHEN p.attempts > 0 THEN p.correct_attempts * 100.0 / p.attempts ELSE -1 END"
        SAME_CONDITION " AND p.id < c.id ORDER BY p.id DESC LIMIT 1;";

    sqlite3_stmt *st = NULL;
    double cur_cpm = -1.0;
    int rc;

    if (h == NULL || out == NULL) {
        return TC_ERR_ARG;
    }
    memset(out, 0, sizeof(*out));

    /* 今回の記録 */
    if (sqlite3_prepare_v2(h->db, SQL_SELF, -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    sqlite3_bind_int64(st, 1, id);
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        sqlite3_int64 elapsed = sqlite3_column_int64(st, 0);
        out->eligible = (elapsed >= (sqlite3_int64)TC_HISTORY_MIN_ELAPSED_MS);
        if (elapsed > 0) {
            cur_cpm = (double)sqlite3_column_int64(st, 1) * 60000.0 / (double)elapsed;
        }
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_ROW) {
        return (rc == SQLITE_DONE) ? TC_ERR_ARG : TC_ERR_DB;
    }

    /* 自己ベスト（今回を除く） */
    if (sqlite3_prepare_v2(h->db, SQL_BEST, -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    sqlite3_bind_int64(st, 1, id);
    sqlite3_bind_int64(st, 2, TC_HISTORY_MIN_ELAPSED_MS);
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW && sqlite3_column_type(st, 0) != SQLITE_NULL) {
        out->has_best = 1;
        out->best_cpm = sqlite3_column_double(st, 0);
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
        return TC_ERR_DB;
    }
    out->is_new_best = out->eligible && (!out->has_best || cur_cpm > out->best_cpm);

    /* 前回 */
    if (sqlite3_prepare_v2(h->db, SQL_PREV, -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    sqlite3_bind_int64(st, 1, id);
    sqlite3_bind_int64(st, 2, TC_HISTORY_MIN_ELAPSED_MS);
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        out->has_previous = 1;
        out->prev_cpm = sqlite3_column_double(st, 0);
        out->prev_accuracy = sqlite3_column_double(st, 1);
    }
    sqlite3_finalize(st);
    return (rc == SQLITE_ROW || rc == SQLITE_DONE) ? TC_OK : TC_ERR_DB;
}

tc_status tc_history_count(tc_history *h, int64_t *out_count)
{
    int found;

    if (h == NULL || out_count == NULL) {
        return TC_ERR_ARG;
    }
    return query_int(h->db, "SELECT COUNT(*) FROM sessions;", out_count, &found);
}

/* ======================================================================
 * 成長の可視化（フェーズ2）
 * ====================================================================== */

void tc_history_free(void *p)
{
    free(p);
}

/* 列の文字列を固定長の領域に安全にコピーする */
static void copy_text(char *dst, size_t size, sqlite3_stmt *st, int col)
{
    const unsigned char *s = sqlite3_column_text(st, col);
    size_t n;

    if (s == NULL) {
        dst[0] = '\0';
        return;
    }
    n = strlen((const char *)s);
    if (n >= size) {
        n = size - 1;
        /* UTF-8 の文字の途中で切らない */
        while (n > 0 && (s[n] & 0xC0) == 0x80) {
            n--;
        }
    }
    memcpy(dst, s, n);
    dst[n] = '\0';
}

/* 条件で絞り込む WHERE 句（?1〜?5） */
#define CONDITION_WHERE \
    " set_id = ?1 AND practice = ?2 AND judge = ?3 AND input_method = ?4 AND time_limit_ms = ?5"

static void bind_condition(sqlite3_stmt *st, const tc_history_condition *c)
{
    sqlite3_bind_text(st, 1, c->set_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, c->practice, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 3, c->judge, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 4, c->input_method, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(st, 5, c->time_limit_ms);
}

/* 可変長配列に1要素分の領域を確保する */
static void *grow(void *arr, size_t *cap, size_t count, size_t elem)
{
    if (count < *cap) {
        return arr;
    }
    *cap = (*cap == 0) ? 32 : *cap * 2;
    return realloc(arr, *cap * elem);
}

tc_status tc_history_conditions(tc_history *h, tc_history_condition **out, size_t *count)
{
    static const char *SQL =
        "SELECT set_id, MAX(genre), practice, judge, input_method, time_limit_ms, COUNT(*), MAX(id) AS last"
        " FROM sessions GROUP BY set_id, practice, judge, input_method, time_limit_ms"
        " ORDER BY last DESC;";
    sqlite3_stmt *st = NULL;
    tc_history_condition *arr = NULL;
    size_t n = 0, cap = 0;
    int rc;

    if (h == NULL || out == NULL || count == NULL) {
        return TC_ERR_ARG;
    }
    *out = NULL;
    *count = 0;
    if (sqlite3_prepare_v2(h->db, SQL, -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        tc_history_condition *c;
        void *p = grow(arr, &cap, n, sizeof(*arr));
        if (p == NULL) {
            free(arr);
            sqlite3_finalize(st);
            return TC_ERR_NOMEM;
        }
        arr = (tc_history_condition *)p;
        c = &arr[n++];
        copy_text(c->set_id, sizeof(c->set_id), st, 0);
        copy_text(c->genre, sizeof(c->genre), st, 1);
        copy_text(c->practice, sizeof(c->practice), st, 2);
        copy_text(c->judge, sizeof(c->judge), st, 3);
        copy_text(c->input_method, sizeof(c->input_method), st, 4);
        c->time_limit_ms = (uint32_t)sqlite3_column_int64(st, 5);
        c->sessions = sqlite3_column_int64(st, 6);
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        free(arr);
        return TC_ERR_DB;
    }
    *out = arr;
    *count = n;
    return TC_OK;
}

tc_status tc_history_list(tc_history *h, const tc_history_condition *filter, size_t limit,
                          tc_history_row **out, size_t *count)
{
    static const char *SQL_ALL =
        "SELECT id, strftime('%Y-%m-%d %H:%M', started_at, 'localtime'), set_id, genre, practice, judge,"
        " time_limit_ms, elapsed_ms, correct_chars, attempts, correct_attempts, misses, corrections, completed"
        " FROM sessions ORDER BY started_at DESC, id DESC LIMIT ?6;";
    static const char *SQL_COND =
        "SELECT id, strftime('%Y-%m-%d %H:%M', started_at, 'localtime'), set_id, genre, practice, judge,"
        " time_limit_ms, elapsed_ms, correct_chars, attempts, correct_attempts, misses, corrections, completed"
        " FROM sessions WHERE" CONDITION_WHERE " ORDER BY started_at DESC, id DESC LIMIT ?6;";
    sqlite3_stmt *st = NULL;
    tc_history_row *arr = NULL;
    size_t n = 0, cap = 0;
    int rc;

    if (h == NULL || out == NULL || count == NULL) {
        return TC_ERR_ARG;
    }
    *out = NULL;
    *count = 0;
    if (sqlite3_prepare_v2(h->db, filter ? SQL_COND : SQL_ALL, -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    if (filter != NULL) {
        bind_condition(st, filter);
    }
    sqlite3_bind_int64(st, 6, limit == 0 ? (sqlite3_int64)-1 : (sqlite3_int64)limit);
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        tc_history_row *r;
        void *p = grow(arr, &cap, n, sizeof(*arr));
        if (p == NULL) {
            free(arr);
            sqlite3_finalize(st);
            return TC_ERR_NOMEM;
        }
        arr = (tc_history_row *)p;
        r = &arr[n++];
        r->id = sqlite3_column_int64(st, 0);
        copy_text(r->local_time, sizeof(r->local_time), st, 1);
        copy_text(r->set_id, sizeof(r->set_id), st, 2);
        copy_text(r->genre, sizeof(r->genre), st, 3);
        copy_text(r->practice, sizeof(r->practice), st, 4);
        copy_text(r->judge, sizeof(r->judge), st, 5);
        r->time_limit_ms = (uint32_t)sqlite3_column_int64(st, 6);
        r->stats.elapsed_ms = (uint32_t)sqlite3_column_int64(st, 7);
        r->stats.correct_chars = (uint32_t)sqlite3_column_int64(st, 8);
        r->stats.attempts = (uint32_t)sqlite3_column_int64(st, 9);
        r->stats.correct_attempts = (uint32_t)sqlite3_column_int64(st, 10);
        r->stats.misses = (uint32_t)sqlite3_column_int64(st, 11);
        r->stats.corrections = (uint32_t)sqlite3_column_int64(st, 12);
        r->stats.completed = (uint32_t)sqlite3_column_int64(st, 13);
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        free(arr);
        return TC_ERR_DB;
    }
    *out = arr;
    *count = n;
    return TC_OK;
}

tc_status tc_history_trend(tc_history *h, const tc_history_condition *cond, tc_period period,
                           tc_trend_point **out, size_t *count)
{
    /* 期間ごとの集計キー（地方時） */
    static const char *KEYS[] = {
        "started_at || printf('%012d', id)",                             /* 1回ごと（開始日時順） */
        "date(started_at, 'localtime')",                                 /* 日別 */
        "date(started_at, 'localtime', 'weekday 0', '-6 days')",         /* 週別（月曜日） */
        "strftime('%Y-%m', started_at, 'localtime')"                     /* 月別 */
    };
    /* 表示用ラベル（同じ SELECT 内の別名 k は参照できないため式を書く） */
    static const char *LABELS[] = {
        "strftime('%m/%d %H:%M', MIN(started_at), 'localtime')",
        "date(MIN(started_at), 'localtime')",
        "date(MIN(started_at), 'localtime', 'weekday 0', '-6 days')",
        "strftime('%Y-%m', MIN(started_at), 'localtime')"
    };
    char sql[1024];
    sqlite3_stmt *st = NULL;
    tc_trend_point *arr = NULL;
    size_t n = 0, cap = 0, i;
    int rc;

    if (h == NULL || cond == NULL || out == NULL || count == NULL ||
        (int)period < (int)TC_PERIOD_SESSION || (int)period > (int)TC_PERIOD_MONTH) {
        return TC_ERR_ARG;
    }
    *out = NULL;
    *count = 0;
    /* 期間内の速度は「合計文字数 / 合計時間」で求める（短い練習の影響を大きくしないため） */
    sprintf(sql,
            "SELECT %s AS k, %s, SUM(correct_chars) * 60000.0 / SUM(elapsed_ms),"
            " CASE WHEN SUM(attempts) > 0 THEN SUM(correct_attempts) * 100.0 / SUM(attempts) ELSE -1 END,"
            " COUNT(*)"
            " FROM sessions WHERE" CONDITION_WHERE " AND elapsed_ms >= ?6"
            " GROUP BY k ORDER BY k;",
            KEYS[period], LABELS[period]);
    if (sqlite3_prepare_v2(h->db, sql, -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    bind_condition(st, cond);
    sqlite3_bind_int64(st, 6, TC_HISTORY_MIN_ELAPSED_MS);
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        tc_trend_point *pt;
        void *p = grow(arr, &cap, n, sizeof(*arr));
        if (p == NULL) {
            free(arr);
            sqlite3_finalize(st);
            return TC_ERR_NOMEM;
        }
        arr = (tc_trend_point *)p;
        pt = &arr[n++];
        copy_text(pt->label, sizeof(pt->label), st, 1);
        pt->cpm = sqlite3_column_double(st, 2);
        pt->accuracy = sqlite3_column_double(st, 3);
        pt->sessions = sqlite3_column_int64(st, 4);
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        free(arr);
        return TC_ERR_DB;
    }
    /* 移動平均（点が少ない最初のうちは、ある分だけで平均する） */
    for (i = 0; i < n; i++) {
        size_t from = (i + 1 >= TC_TREND_AVERAGE_POINTS) ? i + 1 - TC_TREND_AVERAGE_POINTS : 0;
        size_t j;
        double sum = 0.0;
        for (j = from; j <= i; j++) {
            sum += arr[j].cpm;
        }
        arr[i].cpm_average = sum / (double)(i - from + 1);
    }
    *out = arr;
    *count = n;
    return TC_OK;
}

tc_status tc_history_get_totals(tc_history *h, const tc_history_condition *filter, tc_history_totals *out)
{
    static const char *SQL_ALL =
        "SELECT COUNT(*), TOTAL(elapsed_ms), TOTAL(correct_chars), TOTAL(attempts) FROM sessions;";
    static const char *SQL_COND =
        "SELECT COUNT(*), TOTAL(elapsed_ms), TOTAL(correct_chars), TOTAL(attempts) FROM sessions"
        " WHERE" CONDITION_WHERE ";";
    sqlite3_stmt *st = NULL;
    int rc;

    if (h == NULL || out == NULL) {
        return TC_ERR_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (sqlite3_prepare_v2(h->db, filter ? SQL_COND : SQL_ALL, -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    if (filter != NULL) {
        bind_condition(st, filter);
    }
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        out->sessions = sqlite3_column_int64(st, 0);
        out->elapsed_ms = (int64_t)sqlite3_column_double(st, 1);
        out->correct_chars = (int64_t)sqlite3_column_double(st, 2);
        out->attempts = (int64_t)sqlite3_column_double(st, 3);
    }
    sqlite3_finalize(st);
    return (rc == SQLITE_ROW) ? TC_OK : TC_ERR_DB;
}

/* ---- 書き出し ---- */

/* CSV の1項目を書く（, " 改行を含む場合は "" で囲む） */
static void csv_field(FILE *fp, const char *s)
{
    if (s == NULL) {
        s = "";
    }
    if (strpbrk(s, ",\"\r\n") == NULL) {
        fputs(s, fp);
        return;
    }
    fputc('"', fp);
    for (; *s != '\0'; s++) {
        if (*s == '"') {
            fputc('"', fp);
        }
        fputc(*s, fp);
    }
    fputc('"', fp);
}

/* JSON の文字列を書く（UTF-8 はそのまま、制御文字はエスケープ） */
static void json_string(FILE *fp, const char *s)
{
    const unsigned char *p = (const unsigned char *)(s ? s : "");

    fputc('"', fp);
    for (; *p != '\0'; p++) {
        switch (*p) {
        case '"':  fputs("\\\"", fp); break;
        case '\\': fputs("\\\\", fp); break;
        case '\n': fputs("\\n", fp); break;
        case '\r': fputs("\\r", fp); break;
        case '\t': fputs("\\t", fp); break;
        default:
            if (*p < 0x20) {
                fprintf(fp, "\\u%04x", (unsigned)*p);
            } else {
                fputc(*p, fp);
            }
        }
    }
    fputc('"', fp);
}

/* 書き出しに使う列（CSV と JSON で共通） */
#define EXPORT_COLUMNS \
    "id, strftime('%Y-%m-%d %H:%M:%S', started_at, 'localtime'), started_at, set_id, set_version, genre," \
    " practice, judge, input_method, time_limit_ms, elapsed_ms, correct_chars, attempts, correct_attempts," \
    " misses, corrections, completed," \
    " CASE WHEN elapsed_ms > 0 THEN printf('%.1f', correct_chars * 60000.0 / elapsed_ms) ELSE '' END," \
    " CASE WHEN attempts > 0 THEN printf('%.1f', correct_attempts * 100.0 / attempts) ELSE '' END," \
    " platform, app_version"

/* ファイルを書き込み用に開く（UTF-8 のパス） */
static FILE *open_for_write(const char *path)
{
    return tc_fopen(path, "wb");
}

tc_status tc_history_export_csv(tc_history *h, const char *path)
{
    static const char *HEADER =
        "id,開始日時,開始日時(UTC),問題セットID,問題セットの版,ジャンル,練習方式,判定方式,入力方式,"
        "時間制限(ミリ秒),経過時間(ミリ秒),正しく入力した文字数,入力試行数,正しい入力試行数,"
        "誤入力数,訂正数,完了問題数,入力速度(文字/分),正確性(%),実行環境,アプリの版\r\n";
    sqlite3_stmt *st = NULL;
    FILE *fp;
    int rc, col, ncol;

    if (h == NULL || path == NULL) {
        return TC_ERR_ARG;
    }
    if (sqlite3_prepare_v2(h->db, "SELECT " EXPORT_COLUMNS " FROM sessions ORDER BY id;",
                           -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    fp = open_for_write(path);
    if (fp == NULL) {
        sqlite3_finalize(st);
        return TC_ERR_IO;
    }
    fputs("\xEF\xBB\xBF", fp);  /* BOM（Excel 向け） */
    fputs(HEADER, fp);
    ncol = sqlite3_column_count(st);
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        for (col = 0; col < ncol; col++) {
            if (col > 0) {
                fputc(',', fp);
            }
            csv_field(fp, (const char *)sqlite3_column_text(st, col));
        }
        fputs("\r\n", fp);
    }
    sqlite3_finalize(st);
    if (fclose(fp) != 0) {
        return TC_ERR_IO;
    }
    return (rc == SQLITE_DONE) ? TC_OK : TC_ERR_DB;
}

tc_status tc_history_export_json(tc_history *h, const char *path)
{
    static const char *NAMES[] = {
        "id", "started_local", "started_utc", "set_id", "set_version", "genre",
        "practice", "judge", "input_method", "time_limit_ms", "elapsed_ms", "correct_chars", "attempts",
        "correct_attempts", "misses", "corrections", "completed", "speed_cpm", "accuracy",
        "platform", "app_version"
    };
    sqlite3_stmt *st = NULL, *sp = NULL, *se = NULL;
    FILE *fp;
    int rc = SQLITE_DONE, first = 1;
    char now[32];

    if (h == NULL || path == NULL) {
        return TC_ERR_ARG;
    }
    if (sqlite3_prepare_v2(h->db, "SELECT " EXPORT_COLUMNS " FROM sessions ORDER BY id;", -1, &st, NULL) != SQLITE_OK ||
        sqlite3_prepare_v2(h->db, "SELECT seq, problem_id, text FROM session_problems WHERE session_id = ? ORDER BY seq;",
                           -1, &sp, NULL) != SQLITE_OK ||
        sqlite3_prepare_v2(h->db, "SELECT t_ms, problem_seq, pos, expected, actual, kind, correct FROM events"
                                  " WHERE session_id = ? ORDER BY seq;", -1, &se, NULL) != SQLITE_OK) {
        sqlite3_finalize(st);
        sqlite3_finalize(sp);
        sqlite3_finalize(se);
        return TC_ERR_DB;
    }
    fp = open_for_write(path);
    if (fp == NULL) {
        sqlite3_finalize(st);
        sqlite3_finalize(sp);
        sqlite3_finalize(se);
        return TC_ERR_IO;
    }

    format_utc((int64_t)time(NULL), now, sizeof(now));
    fprintf(fp, "{\n  \"format\": \"typingapp-history\",\n  \"schema_version\": %d,\n  \"exported_at\": ",
            TC_HISTORY_SCHEMA_VERSION);
    json_string(fp, now);
    fputs(",\n  \"event_fields\": [\"t_ms\", \"problem_seq\", \"pos\", \"expected\", \"actual\", \"kind\", \"correct\"],\n"
          "  \"event_notes\": \"expected/actual are Unicode code points; kind 0 = character, 1 = backspace\",\n"
          "  \"sessions\": [", fp);

    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        sqlite3_int64 id = sqlite3_column_int64(st, 0);
        int col, ncol = sqlite3_column_count(st), r2, firstp = 1;

        fputs(first ? "\n    {" : ",\n    {", fp);
        first = 0;
        for (col = 0; col < ncol; col++) {
            if (col > 0) {
                fputs(", ", fp);
            }
            fprintf(fp, "\"%s\": ", NAMES[col]);
            switch (sqlite3_column_type(st, col)) {
            case SQLITE_INTEGER:
                fprintf(fp, "%s", (const char *)sqlite3_column_text(st, col));
                break;
            case SQLITE_NULL:
                fputs("null", fp);
                break;
            default:
                if ((col == 17 || col == 18)) {
                    /* 速度・正確性は数値として書く（値がなければ null） */
                    const char *v = (const char *)sqlite3_column_text(st, col);
                    fputs((v != NULL && v[0] != '\0') ? v : "null", fp);
                } else {
                    json_string(fp, (const char *)sqlite3_column_text(st, col));
                }
            }
        }

        /* 出題した問題 */
        fputs(",\n      \"problems\": [", fp);
        sqlite3_reset(sp);
        sqlite3_bind_int64(sp, 1, id);
        while ((r2 = sqlite3_step(sp)) == SQLITE_ROW) {
            fprintf(fp, "%s{\"seq\": %lld, \"problem_id\": ", firstp ? "" : ", ",
                    (long long)sqlite3_column_int64(sp, 0));
            json_string(fp, (const char *)sqlite3_column_text(sp, 1));
            fputs(", \"text\": ", fp);
            json_string(fp, (const char *)sqlite3_column_text(sp, 2));
            fputc('}', fp);
            firstp = 0;
        }

        /* 入力イベント（容量を抑えるため配列で書く） */
        fputs("],\n      \"events\": [", fp);
        firstp = 1;
        sqlite3_reset(se);
        sqlite3_bind_int64(se, 1, id);
        while ((r2 = sqlite3_step(se)) == SQLITE_ROW) {
            fprintf(fp, "%s[%lld,%lld,%lld,%lld,%lld,%lld,%lld]", firstp ? "" : ",",
                    (long long)sqlite3_column_int64(se, 0), (long long)sqlite3_column_int64(se, 1),
                    (long long)sqlite3_column_int64(se, 2), (long long)sqlite3_column_int64(se, 3),
                    (long long)sqlite3_column_int64(se, 4), (long long)sqlite3_column_int64(se, 5),
                    (long long)sqlite3_column_int64(se, 6));
            firstp = 0;
        }
        fputs("]}", fp);
    }
    fputs("\n  ]\n}\n", fp);

    sqlite3_finalize(st);
    sqlite3_finalize(sp);
    sqlite3_finalize(se);
    if (fclose(fp) != 0) {
        return TC_ERR_IO;
    }
    return (rc == SQLITE_DONE) ? TC_OK : TC_ERR_DB;
}

/* ======================================================================
 * 目標・設定
 * ====================================================================== */

tc_status tc_history_get_goal(tc_history *h, const char *set_id, tc_goal *out)
{
    sqlite3_stmt *st = NULL;
    int rc;

    if (h == NULL || set_id == NULL || out == NULL) {
        return TC_ERR_ARG;
    }
    memset(out, 0, sizeof(*out));
    if (sqlite3_prepare_v2(h->db, "SELECT target_cpm, target_accuracy FROM goals WHERE set_id = ?;",
                           -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    sqlite3_bind_text(st, 1, set_id, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        if (sqlite3_column_type(st, 0) != SQLITE_NULL) {
            out->has_cpm = 1;
            out->cpm = sqlite3_column_double(st, 0);
        }
        if (sqlite3_column_type(st, 1) != SQLITE_NULL) {
            out->has_accuracy = 1;
            out->accuracy = sqlite3_column_double(st, 1);
        }
    }
    sqlite3_finalize(st);
    return (rc == SQLITE_ROW || rc == SQLITE_DONE) ? TC_OK : TC_ERR_DB;
}

tc_status tc_history_set_goal(tc_history *h, const char *set_id, const tc_goal *goal)
{
    sqlite3_stmt *st = NULL;
    char now[32];
    int rc;

    if (h == NULL || set_id == NULL || goal == NULL) {
        return TC_ERR_ARG;
    }
    if (!goal->has_cpm && !goal->has_accuracy) {
        if (sqlite3_prepare_v2(h->db, "DELETE FROM goals WHERE set_id = ?;", -1, &st, NULL) != SQLITE_OK) {
            return TC_ERR_DB;
        }
        sqlite3_bind_text(st, 1, set_id, -1, SQLITE_TRANSIENT);
    } else {
        if (sqlite3_prepare_v2(h->db,
                "INSERT OR REPLACE INTO goals(set_id, target_cpm, target_accuracy, updated_at) VALUES(?,?,?,?);",
                -1, &st, NULL) != SQLITE_OK) {
            return TC_ERR_DB;
        }
        format_utc((int64_t)time(NULL), now, sizeof(now));
        sqlite3_bind_text(st, 1, set_id, -1, SQLITE_TRANSIENT);
        if (goal->has_cpm) {
            sqlite3_bind_double(st, 2, goal->cpm);
        } else {
            sqlite3_bind_null(st, 2);
        }
        if (goal->has_accuracy) {
            sqlite3_bind_double(st, 3, goal->accuracy);
        } else {
            sqlite3_bind_null(st, 3);
        }
        sqlite3_bind_text(st, 4, now, -1, SQLITE_TRANSIENT);
    }
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return (rc == SQLITE_DONE) ? TC_OK : TC_ERR_DB;
}

void tc_goal_evaluate(const tc_goal *goal, const tc_stats *stats,
                      tc_goal_state *cpm_state, tc_goal_state *accuracy_state)
{
    int short_session = (stats == NULL || stats->elapsed_ms < TC_HISTORY_MIN_ELAPSED_MS);

    if (cpm_state != NULL) {
        if (goal == NULL || !goal->has_cpm) {
            *cpm_state = TC_GOAL_NONE;
        } else if (short_session) {
            *cpm_state = TC_GOAL_SHORT;
        } else {
            *cpm_state = (tc_stats_speed_cpm(stats) >= goal->cpm) ? TC_GOAL_MET : TC_GOAL_NOT_MET;
        }
    }
    if (accuracy_state != NULL) {
        if (goal == NULL || !goal->has_accuracy) {
            *accuracy_state = TC_GOAL_NONE;
        } else if (short_session) {
            *accuracy_state = TC_GOAL_SHORT;
        } else {
            *accuracy_state = (tc_stats_accuracy(stats) >= goal->accuracy) ? TC_GOAL_MET : TC_GOAL_NOT_MET;
        }
    }
}

tc_status tc_history_get_setting(tc_history *h, const char *key, const char *default_value,
                                 char *buf, size_t size)
{
    sqlite3_stmt *st = NULL;
    const char *v = default_value;
    int rc;

    if (h == NULL || key == NULL || buf == NULL || size == 0) {
        return TC_ERR_ARG;
    }
    if (sqlite3_prepare_v2(h->db, "SELECT value FROM settings WHERE key = ?;", -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        v = (const char *)sqlite3_column_text(st, 0);
    }
    if (v == NULL) {
        v = "";
    }
    strncpy(buf, v, size - 1);
    buf[size - 1] = '\0';
    sqlite3_finalize(st);
    return (rc == SQLITE_ROW || rc == SQLITE_DONE) ? TC_OK : TC_ERR_DB;
}

tc_status tc_history_set_setting(tc_history *h, const char *key, const char *value)
{
    sqlite3_stmt *st = NULL;
    int rc;

    if (h == NULL || key == NULL || value == NULL) {
        return TC_ERR_ARG;
    }
    if (sqlite3_prepare_v2(h->db, "INSERT OR REPLACE INTO settings(key, value) VALUES(?, ?);",
                           -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, value, -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return (rc == SQLITE_DONE) ? TC_OK : TC_ERR_DB;
}
