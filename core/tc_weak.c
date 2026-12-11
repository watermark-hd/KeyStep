/*
 * tc_weak.c - 苦手分析
 */
#include "tc_weak.h"
#include "tc_history_internal.h"
#include "tc_utf8.h"

#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------
 * 小さなハッシュ表（開番地法）。キーは 64 ビット整数
 * --------------------------------------------------------------------- */

typedef struct {
    uint64_t key;
    int      used;
    size_t   index;   /* 値の配列での位置 */
} slot;

typedef struct {
    slot  *slots;
    size_t cap;       /* 2 のべき乗 */
    size_t count;
} table;

static uint64_t mix(uint64_t k)
{
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return k;
}

static void table_free(table *t)
{
    free(t->slots);
    t->slots = NULL;
    t->cap = t->count = 0;
}

static int table_grow(table *t)
{
    size_t ncap = (t->cap == 0) ? 256 : t->cap * 2;
    slot *ns = (slot *)calloc(ncap, sizeof(slot));
    size_t i;

    if (ns == NULL) {
        return 0;
    }
    for (i = 0; i < t->cap; i++) {
        if (t->slots[i].used) {
            size_t j = (size_t)mix(t->slots[i].key) & (ncap - 1);
            while (ns[j].used) {
                j = (j + 1) & (ncap - 1);
            }
            ns[j] = t->slots[i];
        }
    }
    free(t->slots);
    t->slots = ns;
    t->cap = ncap;
    return 1;
}

/*
 * key を探す。見つかれば *index に値の位置を入れて 1 を返す。
 * なければ next_index で登録して 0 を返す（*index = next_index）。メモリ不足なら -1。
 */
static int table_get(table *t, uint64_t key, size_t next_index, size_t *index)
{
    size_t j;

    if ((t->count + 1) * 2 > t->cap && !table_grow(t)) {
        return -1;
    }
    j = (size_t)mix(key) & (t->cap - 1);
    while (t->slots[j].used) {
        if (t->slots[j].key == key) {
            *index = t->slots[j].index;
            return 1;
        }
        j = (j + 1) & (t->cap - 1);
    }
    t->slots[j].used = 1;
    t->slots[j].key = key;
    t->slots[j].index = next_index;
    t->count++;
    *index = next_index;
    return 0;
}

/* 配列を必要に応じて広げる */
static int ensure(void **p, size_t *cap, size_t need, size_t elem)
{
    if (need > *cap) {
        size_t ncap = (*cap == 0) ? 64 : *cap * 2;
        void *np;
        while (ncap < need) {
            ncap *= 2;
        }
        np = realloc(*p, ncap * elem);
        if (np == NULL) {
            return 0;
        }
        *p = np;
        *cap = ncap;
    }
    return 1;
}

/* ---------------------------------------------------------------------
 * 判定
 * --------------------------------------------------------------------- */

double tc_weak_rate(int64_t attempts, int64_t misses)
{
    if (attempts <= 0) {
        return -1.0;
    }
    return 100.0 * (double)misses / (double)attempts;
}

tc_weak_level tc_weak_level_of(int64_t attempts, int64_t misses)
{
    double rate;

    if (attempts < TC_WEAK_MIN_ATTEMPTS) {
        return TC_LEVEL_NODATA;
    }
    rate = tc_weak_rate(attempts, misses);
    if (rate < TC_WEAK_GOOD_RATE) {
        return TC_LEVEL_GOOD;
    }
    if (rate < TC_WEAK_BAD_RATE) {
        return TC_LEVEL_PRACTICE;
    }
    return TC_LEVEL_WEAK;
}

static uint32_t ascii_lower(uint32_t c)
{
    return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

/* 全角英数記号を半角にする（それ以外はそのまま） */
static uint32_t to_half(uint32_t c)
{
    if (c >= 0xFF01 && c <= 0xFF5E) {
        return c - 0xFEE0;
    }
    if (c == 0x3000) {
        return ' ';
    }
    return c;
}

static int is_ascii_letter(uint32_t c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

tc_error_kind tc_weak_classify(uint32_t expected, uint32_t actual, uint32_t prev, uint32_t next)
{
    if (is_ascii_letter(expected) && is_ascii_letter(actual) &&
        ascii_lower(expected) == ascii_lower(actual)) {
        return TC_ERR_KIND_CASE;
    }
    if (expected != actual && to_half(expected) == to_half(actual)) {
        return TC_ERR_KIND_WIDTH;
    }
    if (next != 0 && actual == next) {
        return TC_ERR_KIND_SKIP;
    }
    if (prev != 0 && actual == prev) {
        return TC_ERR_KIND_REPEAT;
    }
    return TC_ERR_KIND_OTHER;
}

/* ---------------------------------------------------------------------
 * 集計
 * --------------------------------------------------------------------- */

/* 打ち間違えの組（混同）の集計 */
typedef struct {
    uint32_t expected;
    uint32_t actual;
    int64_t  count;
} confusion;

static int cmp_char(const void *a, const void *b)
{
    const tc_weak_char *x = (const tc_weak_char *)a, *y = (const tc_weak_char *)b;
    return (x->cp < y->cp) ? -1 : (x->cp > y->cp);
}

static int cmp_problem(const void *a, const void *b)
{
    const tc_weak_problem *x = (const tc_weak_problem *)a, *y = (const tc_weak_problem *)b;
    int xd = (x->attempts >= TC_WEAK_MIN_ATTEMPTS), yd = (y->attempts >= TC_WEAK_MIN_ATTEMPTS);
    double xr, yr;

    if (xd != yd) {
        return yd - xd;                  /* データ不足は後ろ */
    }
    xr = tc_weak_rate(x->attempts, x->misses);
    yr = tc_weak_rate(y->attempts, y->misses);
    if (xr != yr) {
        return (xr > yr) ? -1 : 1;       /* 誤入力率の高い順 */
    }
    if (x->misses != y->misses) {
        return (x->misses > y->misses) ? -1 : 1;
    }
    return (x->id < y->id) ? -1 : (x->id > y->id);
}

static uint64_t parse_hex(const char *s)
{
    uint64_t v = 0;
    if (s == NULL) {
        return 0;
    }
    for (; *s; s++) {
        int d;
        if (*s >= '0' && *s <= '9') {
            d = *s - '0';
        } else if (*s >= 'a' && *s <= 'f') {
            d = *s - 'a' + 10;
        } else if (*s >= 'A' && *s <= 'F') {
            d = *s - 'A' + 10;
        } else {
            break;
        }
        v = (v << 4) | (uint64_t)d;
    }
    return v;
}

void tc_weak_report_free(tc_weak_report *r)
{
    size_t i;
    if (r == NULL) {
        return;
    }
    for (i = 0; i < r->problem_count; i++) {
        free(r->problems[i].text);
    }
    free(r->problems);
    free(r->chars);
    memset(r, 0, sizeof(*r));
}

tc_status tc_weak_analyze(tc_history *h, const char *set_id, int days, int64_t now_unix,
                          tc_weak_report *out)
{
    /*
     * ?1 対象期間の始まり、?2 比較期間の始まり（期間指定なしなら両方とも空文字列で全件）、
     * ?3 問題セット（NULL なら全件）
     */
    static const char *SQL =
        "SELECT e.session_id, e.problem_seq, e.pos, e.expected, e.actual, e.kind, e.correct,"
        "       s.judge, s.started_at >= ?1, sp.problem_id, sp.text"
        " FROM events AS e"
        " JOIN sessions AS s ON s.id = e.session_id"
        " JOIN session_problems AS sp ON sp.session_id = e.session_id AND sp.seq = e.problem_seq"
        " WHERE s.started_at >= ?2 AND (?3 IS NULL OR s.set_id = ?3)"
        " ORDER BY e.session_id, e.seq;";
    static const char *SQL_SESSIONS =
        "SELECT COUNT(*) FROM sessions WHERE started_at >= ?1 AND (?2 IS NULL OR set_id = ?2);";

    sqlite3_stmt *st = NULL;
    table ctab, ftab, ptab;
    tc_weak_char *chars = NULL;
    confusion *conf = NULL;
    tc_weak_problem *probs = NULL;
    size_t nchars = 0, cap_chars = 0, nconf = 0, cap_conf = 0, nprobs = 0, cap_probs = 0;
    uint32_t *text = NULL;
    size_t text_len = 0, text_cap = 0;
    int64_t cur_session = -1, cur_seq = -1;
    size_t cur_prob = 0;
    int wrong_in_buffer = 0;
    int track_problem = 0;
    char from_cur[32] = "", from_prev[32] = "";
    tc_status status = TC_OK;
    int rc;
    size_t i;

    if (h == NULL || out == NULL || days < 0) {
        return TC_ERR_ARG;
    }
    memset(out, 0, sizeof(*out));
    memset(&ctab, 0, sizeof(ctab));
    memset(&ftab, 0, sizeof(ftab));
    memset(&ptab, 0, sizeof(ptab));

    /* 期間の境目を保存形式（UTC の ISO 8601）の文字列にする。文字列の大小で比較できる */
    if (days > 0) {
        sqlite3_stmt *ts = NULL;
        if (sqlite3_prepare_v2(h->db,
                "SELECT strftime('%Y-%m-%dT%H:%M:%SZ', ?1, 'unixepoch'),"
                "       strftime('%Y-%m-%dT%H:%M:%SZ', ?2, 'unixepoch');",
                -1, &ts, NULL) != SQLITE_OK) {
            return TC_ERR_DB;
        }
        sqlite3_bind_int64(ts, 1, now_unix - (int64_t)days * 86400);
        sqlite3_bind_int64(ts, 2, now_unix - (int64_t)days * 2 * 86400);
        if (sqlite3_step(ts) == SQLITE_ROW) {
            strncpy(from_cur, (const char *)sqlite3_column_text(ts, 0), sizeof(from_cur) - 1);
            strncpy(from_prev, (const char *)sqlite3_column_text(ts, 1), sizeof(from_prev) - 1);
        }
        sqlite3_finalize(ts);
    }

    /* 練習回数 */
    if (sqlite3_prepare_v2(h->db, SQL_SESSIONS, -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    sqlite3_bind_text(st, 1, from_cur, -1, SQLITE_TRANSIENT);
    if (set_id != NULL) {
        sqlite3_bind_text(st, 2, set_id, -1, SQLITE_TRANSIENT);
    }
    if (sqlite3_step(st) == SQLITE_ROW) {
        out->sessions = sqlite3_column_int64(st, 0);
    }
    sqlite3_finalize(st);
    st = NULL;

    if (sqlite3_prepare_v2(h->db, SQL, -1, &st, NULL) != SQLITE_OK) {
        return TC_ERR_DB;
    }
    sqlite3_bind_text(st, 1, from_cur, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, from_prev, -1, SQLITE_TRANSIENT);
    if (set_id != NULL) {
        sqlite3_bind_text(st, 3, set_id, -1, SQLITE_TRANSIENT);
    }

    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        int64_t session = sqlite3_column_int64(st, 0);
        int64_t seq = sqlite3_column_int64(st, 1);
        uint32_t pos = (uint32_t)sqlite3_column_int64(st, 2);
        uint32_t expected = (uint32_t)sqlite3_column_int64(st, 3);
        uint32_t actual = (uint32_t)sqlite3_column_int64(st, 4);
        int kind = sqlite3_column_int(st, 5);
        int correct = sqlite3_column_int(st, 6);
        const char *judge = (const char *)sqlite3_column_text(st, 7);
        int current = sqlite3_column_int(st, 8);
        int free_mode = (judge != NULL && strcmp(judge, "free") == 0);
        size_t idx;
        int found;

        /* 問題が変わったら入力欄の状態を戻し、問題文を読み直す */
        if (session != cur_session || seq != cur_seq) {
            const char *utf8 = (const char *)sqlite3_column_text(st, 10);
            size_t blen = (utf8 != NULL) ? strlen(utf8) : 0;
            uint64_t pid = parse_hex((const char *)sqlite3_column_text(st, 9));

            cur_session = session;
            cur_seq = seq;
            wrong_in_buffer = 0;

            text_len = tc_utf8_decode(utf8 != NULL ? utf8 : "", blen, NULL, 0);
            if (!ensure((void **)&text, &text_cap, text_len + 1, sizeof(uint32_t))) {
                status = TC_ERR_NOMEM;
                break;
            }
            tc_utf8_decode(utf8 != NULL ? utf8 : "", blen, text, text_len + 1);

            /* 問題別の集計は対象期間だけ（比較期間の問題は一覧に出さない） */
            track_problem = current;
            found = track_problem ? table_get(&ptab, pid, nprobs, &idx) : 1;
            if (found < 0 || (!found && !ensure((void **)&probs, &cap_probs, nprobs + 1,
                                                 sizeof(tc_weak_problem)))) {
                status = TC_ERR_NOMEM;
                break;
            }
            if (track_problem && !found) {
                memset(&probs[nprobs], 0, sizeof(tc_weak_problem));
                probs[nprobs].id = pid;
                probs[nprobs].text = (char *)malloc(blen + 1);
                if (probs[nprobs].text == NULL) {
                    status = TC_ERR_NOMEM;
                    break;
                }
                memcpy(probs[nprobs].text, utf8 != NULL ? utf8 : "", blen + 1);
                nprobs++;
            }
            if (track_problem) {
                cur_prob = idx;
                probs[cur_prob].shown++;
            }
        }

        if (kind == TC_EV_BACKSPACE) {
            /* 誤った文字を消したら、入力欄の誤りが1つ減る */
            if (free_mode && actual != expected && wrong_in_buffer > 0) {
                wrong_in_buffer--;
            }
            continue;
        }

        /* 入力欄に誤りが残っている間の入力は数えない（クリーンな試行だけ） */
        if (wrong_in_buffer == 0 && expected != 0) {
            found = table_get(&ctab, expected, nchars, &idx);
            if (found < 0 || (!found && !ensure((void **)&chars, &cap_chars, nchars + 1,
                                                 sizeof(tc_weak_char)))) {
                status = TC_ERR_NOMEM;
                break;
            }
            if (!found) {
                memset(&chars[nchars], 0, sizeof(tc_weak_char));
                chars[nchars].cp = expected;
                nchars++;
            }
            if (current) {
                chars[idx].attempts++;
                probs[cur_prob].attempts++;
                out->attempts++;
                if (!correct) {
                    uint32_t prev = (pos > 0 && pos - 1 < text_len) ? text[pos - 1] : 0;
                    uint32_t next = (pos + 1 < text_len) ? text[pos + 1] : 0;
                    uint64_t key = ((uint64_t)expected << 32) | actual;
                    size_t ci;

                    chars[idx].misses++;
                    probs[cur_prob].misses++;
                    out->misses++;
                    out->error_kinds[tc_weak_classify(expected, actual, prev, next)]++;

                    found = table_get(&ftab, key, nconf, &ci);
                    if (found < 0 || (!found && !ensure((void **)&conf, &cap_conf, nconf + 1,
                                                         sizeof(confusion)))) {
                        status = TC_ERR_NOMEM;
                        break;
                    }
                    if (!found) {
                        conf[nconf].expected = expected;
                        conf[nconf].actual = actual;
                        conf[nconf].count = 0;
                        nconf++;
                    }
                    conf[ci].count++;
                }
            } else {
                chars[idx].prev_attempts++;
                if (!correct) {
                    chars[idx].prev_misses++;
                }
            }
        }
        /* 「誤入力も残す」では誤った文字が入力欄に残る */
        if (free_mode && !correct) {
            wrong_in_buffer++;
        }
    }
    if (status == TC_OK && rc != SQLITE_DONE) {
        status = TC_ERR_DB;
    }
    sqlite3_finalize(st);

    /* 文字ごとに最も多い打ち間違えを選ぶ */
    if (status == TC_OK) {
        for (i = 0; i < nconf; i++) {
            size_t idx;
            if (table_get(&ctab, conf[i].expected, nchars, &idx) == 1) {
                tc_weak_char *c = &chars[idx];
                if (conf[i].count > c->confused_count ||
                    (conf[i].count == c->confused_count && conf[i].actual < c->confused_with)) {
                    c->confused_with = conf[i].actual;
                    c->confused_count = conf[i].count;
                }
            }
        }
    }

    table_free(&ctab);
    table_free(&ftab);
    table_free(&ptab);
    free(conf);
    free(text);

    if (status != TC_OK) {
        for (i = 0; i < nprobs; i++) {
            free(probs[i].text);
        }
        free(probs);
        free(chars);
        memset(out, 0, sizeof(*out));
        return status;
    }

    if (nchars > 1) {
        qsort(chars, nchars, sizeof(tc_weak_char), cmp_char);
    }
    if (nprobs > 1) {
        qsort(probs, nprobs, sizeof(tc_weak_problem), cmp_problem);
    }
    out->chars = chars;
    out->char_count = nchars;
    out->problems = probs;
    out->problem_count = nprobs;
    return TC_OK;
}

const tc_weak_char *tc_weak_find_char(const tc_weak_report *r, uint32_t cp)
{
    size_t lo = 0, hi;

    if (r == NULL || r->chars == NULL) {
        return NULL;
    }
    hi = r->char_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (r->chars[mid].cp == cp) {
            return &r->chars[mid];
        }
        if (r->chars[mid].cp < cp) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

/* 誤入力率のうち「得意」の基準を超えた分（0〜1） */
static double excess(int64_t attempts, int64_t misses)
{
    double rate;
    if (attempts < TC_WEAK_MIN_ATTEMPTS) {
        return 0.0;
    }
    rate = tc_weak_rate(attempts, misses) - TC_WEAK_GOOD_RATE;
    return (rate > 0.0) ? rate / 100.0 : 0.0;
}

/* 重みの上限（特定の問題ばかり出て丸暗記にならないよう抑える） */
#define TC_WEAK_MAX_WEIGHT 8.0

void tc_weak_weights(const tc_weak_report *r, const tc_problemset *ps, double *weights)
{
    size_t i, j;

    if (ps == NULL || weights == NULL) {
        return;
    }
    for (i = 0; i < ps->count; i++) {
        const tc_problem *p = &ps->items[i];
        double worst = 0.0, total = 0.0, w;

        /* 問題に含まれる苦手な文字（同じ文字は1回だけ数える） */
        for (j = 0; r != NULL && j < p->len; j++) {
            const tc_weak_char *c;
            size_t k;
            int dup = 0;
            for (k = 0; k < j; k++) {
                if (p->text[k] == p->text[j]) {
                    dup = 1;
                    break;
                }
            }
            if (dup) {
                continue;
            }
            c = tc_weak_find_char(r, p->text[j]);
            if (c != NULL) {
                double e = excess(c->attempts, c->misses);
                total += e;
                if (e > worst) {
                    worst = e;
                }
            }
        }
        w = 1.0 + 20.0 * worst + 5.0 * (total - worst);

        /* 問題そのものの誤入力率 */
        for (j = 0; r != NULL && j < r->problem_count; j++) {
            if (r->problems[j].id == p->id) {
                w += 20.0 * excess(r->problems[j].attempts, r->problems[j].misses);
                break;
            }
        }
        weights[i] = (w > TC_WEAK_MAX_WEIGHT) ? TC_WEAK_MAX_WEIGHT : w;
    }
}

size_t tc_weak_pick(const double *weights, size_t count, double r01)
{
    double sum = 0.0, x;
    size_t i;

    if (weights == NULL || count == 0) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        sum += weights[i];
    }
    if (r01 < 0.0) {
        r01 = 0.0;
    }
    x = r01 * sum;
    for (i = 0; i < count; i++) {
        if (x < weights[i]) {
            return i;
        }
        x -= weights[i];
    }
    return count - 1;
}
