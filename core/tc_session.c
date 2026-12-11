/*
 * tc_session.c - 入力判定・計測・入力イベント記録
 */
#include "tc_session.h"
#include "tc_lang.h"
#include "tc_problemset.h"
#include "tc_utf8.h"

#include <stdlib.h>
#include <string.h>

struct tc_session {
    tc_input_mode mode;
    uint32_t limit_ms;        /* 時間制限（0 は制限なし） */

    /* 時間 */
    int      started;         /* 最初の入力があったか */
    uint64_t start_ms;        /* 最初の入力の時刻（UI 側の時計） */
    uint32_t last_ms;         /* 最後に受け付けた入力の経過時間 */
    int      finished;
    uint32_t end_ms;          /* 終了時の経過時間 */
    int      pause_between;   /* 問題と問題の間で計測を止めるか */
    int      paused;          /* 問題を完了し、次の入力を待っている */
    uint64_t pause_at;        /* 完了した時刻（UI 側の時計） */

    /* 現在の問題 */
    uint32_t *expected;
    size_t    exp_len;
    int       has_problem;
    int       done;
    uint32_t  problems_set;   /* 設定された問題数（出題順の算出用） */

    /* 出題した問題の一覧（履歴保存・苦手分析用） */
    char    **shown_utf8;
    uint64_t *shown_id;
    size_t    shown_cap;

    /* 入力欄 */
    uint32_t *typed;
    size_t    typed_len;
    size_t    typed_cap;

    /* 入力イベント */
    tc_event *events;
    size_t    ev_count;
    size_t    ev_cap;

    /* 集計 */
    uint32_t attempts;
    uint32_t correct_attempts;
    uint32_t misses;
    uint32_t corrections;
    uint32_t completed;
    uint32_t completed_chars;
};

tc_session *tc_session_new(tc_input_mode mode)
{
    tc_session *s = (tc_session *)calloc(1, sizeof(tc_session));
    if (s != NULL) {
        s->mode = mode;
    }
    return s;
}

void tc_session_free(tc_session *s)
{
    if (s == NULL) {
        return;
    }
    {
        size_t i;
        for (i = 0; i < s->problems_set; i++) {
            free(s->shown_utf8[i]);
        }
    }
    free(s->shown_utf8);
    free(s->shown_id);
    free(s->expected);
    free(s->typed);
    free(s->events);
    free(s);
}

tc_status tc_session_set_time_limit(tc_session *s, uint32_t limit_ms)
{
    if (s == NULL) {
        return TC_ERR_ARG;
    }
    if (s->started) {
        return TC_ERR_STATE;
    }
    s->limit_ms = limit_ms;
    return TC_OK;
}

tc_status tc_session_set_pause_between(tc_session *s, int on)
{
    if (s == NULL) {
        return TC_ERR_ARG;
    }
    s->pause_between = (on != 0);
    return TC_OK;
}

int tc_session_paused(const tc_session *s, uint64_t now_ms)
{
    return s != NULL && s->paused && !s->finished && now_ms >= s->pause_at &&
           now_ms - s->pause_at > TC_SESSION_PAUSE_GRACE_MS;
}

/* 止めている間の経過時間（完了時刻からの猶予分だけ進める） */
static uint64_t paused_diff(const tc_session *s, uint64_t now_ms)
{
    uint64_t gap = (now_ms > s->pause_at) ? now_ms - s->pause_at : 0;
    uint64_t base = (s->pause_at > s->start_ms) ? s->pause_at - s->start_ms : 0;
    if (gap > TC_SESSION_PAUSE_GRACE_MS) {
        gap = TC_SESSION_PAUSE_GRACE_MS;
    }
    return base + gap;
}

tc_status tc_session_set_problem(tc_session *s, const uint32_t *text, size_t len)
{
    uint32_t *copy;
    char *utf8;
    size_t i, n;

    if (s == NULL || text == NULL || len == 0) {
        return TC_ERR_ARG;
    }
    if (s->finished) {
        return TC_ERR_STATE;
    }
    /* 出題一覧の領域を確保 */
    if (s->problems_set == s->shown_cap) {
        size_t new_cap = (s->shown_cap == 0) ? 32 : s->shown_cap * 2;
        char **pu = (char **)realloc(s->shown_utf8, new_cap * sizeof(char *));
        uint64_t *pi;
        if (pu == NULL) {
            return TC_ERR_NOMEM;
        }
        s->shown_utf8 = pu;
        pi = (uint64_t *)realloc(s->shown_id, new_cap * sizeof(uint64_t));
        if (pi == NULL) {
            return TC_ERR_NOMEM;
        }
        s->shown_id = pi;
        s->shown_cap = new_cap;
    }
    /* 問題文を UTF-8 で保存し、問題IDを計算する（問題セットの ID と同じ計算方法） */
    utf8 = (char *)malloc(len * 4 + 1);
    if (utf8 == NULL) {
        return TC_ERR_NOMEM;
    }
    n = 0;
    for (i = 0; i < len; i++) {
        n += tc_utf8_encode(text[i], utf8 + n);
    }
    utf8[n] = '\0';

    copy = (uint32_t *)malloc(len * sizeof(uint32_t));
    if (copy == NULL) {
        free(utf8);
        return TC_ERR_NOMEM;
    }
    memcpy(copy, text, len * sizeof(uint32_t));
    s->shown_utf8[s->problems_set] = utf8;
    s->shown_id[s->problems_set] = tc_problem_id(utf8, n);
    free(s->expected);
    s->expected = copy;
    s->exp_len = len;
    s->has_problem = 1;
    s->done = 0;
    s->typed_len = 0;
    s->problems_set++;
    return TC_OK;
}

/*
 * 入力時刻を確認し、経過時間を rel に入れる。
 * 終了済み・時間切れなら 0 を返す（時間切れの場合はここで終了状態にする）。
 */
static int accept_time(tc_session *s, uint64_t now_ms, uint32_t *rel)
{
    uint64_t diff;

    if (s->finished) {
        return 0;
    }
    if (!s->started) {
        s->started = 1;
        s->start_ms = now_ms;
        *rel = 0;
        return 1;
    }
    /* 計測を止めていた分（猶予を超えた分）だけ開始時刻を後ろにずらす */
    if (s->paused) {
        uint64_t gap = (now_ms > s->pause_at) ? now_ms - s->pause_at : 0;
        if (gap > TC_SESSION_PAUSE_GRACE_MS) {
            s->start_ms += gap - TC_SESSION_PAUSE_GRACE_MS;
        }
        s->paused = 0;
    }
    diff = (now_ms > s->start_ms) ? now_ms - s->start_ms : 0;
    if (diff > 0xFFFFFFFFu) {
        diff = 0xFFFFFFFFu;
    }
    if (s->limit_ms != 0 && diff >= s->limit_ms) {
        s->finished = 1;
        s->end_ms = s->limit_ms;
        return 0;
    }
    *rel = (uint32_t)diff;
    return 1;
}

static tc_status push_event(tc_session *s, const tc_event *ev)
{
    if (s->ev_count == s->ev_cap) {
        size_t new_cap = (s->ev_cap == 0) ? 256 : s->ev_cap * 2;
        tc_event *p = (tc_event *)realloc(s->events, new_cap * sizeof(tc_event));
        if (p == NULL) {
            return TC_ERR_NOMEM;
        }
        s->events = p;
        s->ev_cap = new_cap;
    }
    s->events[s->ev_count++] = *ev;
    return TC_OK;
}

static tc_status push_typed(tc_session *s, uint32_t cp)
{
    if (s->typed_len == s->typed_cap) {
        size_t new_cap = (s->typed_cap == 0) ? 64 : s->typed_cap * 2;
        uint32_t *p = (uint32_t *)realloc(s->typed, new_cap * sizeof(uint32_t));
        if (p == NULL) {
            return TC_ERR_NOMEM;
        }
        s->typed = p;
        s->typed_cap = new_cap;
    }
    s->typed[s->typed_len++] = cp;
    return TC_OK;
}

size_t tc_session_correct_prefix(const tc_session *s)
{
    size_t i, n;

    if (s == NULL || !s->has_problem) {
        return 0;
    }
    n = (s->typed_len < s->exp_len) ? s->typed_len : s->exp_len;
    for (i = 0; i < n; i++) {
        if (s->typed[i] != s->expected[i]) {
            break;
        }
    }
    return i;
}

tc_status tc_session_input_cp(tc_session *s, uint32_t cp, uint64_t now_ms)
{
    tc_event ev;
    uint32_t rel;
    size_t pos;
    int correct;
    tc_status st;

    if (s == NULL) {
        return TC_ERR_ARG;
    }
    if (!s->has_problem || s->done) {
        return TC_ERR_STATE;
    }
    if (!accept_time(s, now_ms, &rel)) {
        return TC_ERR_STATE;
    }

    pos = s->typed_len;
    correct = (pos < s->exp_len && s->expected[pos] == cp);

    ev.t_ms = rel;
    ev.problem = s->problems_set - 1;
    ev.pos = (uint32_t)pos;
    ev.expected = (pos < s->exp_len) ? s->expected[pos] : 0;
    ev.actual = cp;
    ev.kind = TC_EV_CHAR;
    ev.correct = (uint8_t)correct;
    st = push_event(s, &ev);
    if (st != TC_OK) {
        return st;
    }
    s->last_ms = rel;
    s->attempts++;
    if (correct) {
        s->correct_attempts++;
    } else {
        s->misses++;
    }

    /* STRICT モードでは誤入力を入力欄に残さない */
    if (correct || s->mode == TC_MODE_FREE) {
        st = push_typed(s, cp);
        if (st != TC_OK) {
            return st;
        }
    }

    if (s->typed_len == s->exp_len && tc_session_correct_prefix(s) == s->exp_len) {
        s->done = 1;
        s->completed++;
        s->completed_chars += (uint32_t)s->exp_len;
        if (s->pause_between && s->limit_ms == 0) {
            s->paused = 1;
            s->pause_at = now_ms;
        }
    }
    return TC_OK;
}

tc_status tc_session_input_utf8(tc_session *s, const char *utf8, size_t len, uint64_t now_ms)
{
    uint32_t *cps;
    size_t n, i;
    tc_status st = TC_OK;

    if (s == NULL || (utf8 == NULL && len > 0)) {
        return TC_ERR_ARG;
    }
    n = tc_utf8_decode(utf8, len, NULL, 0);
    if (n == 0) {
        return TC_OK;
    }
    cps = (uint32_t *)malloc(n * sizeof(uint32_t));
    if (cps == NULL) {
        return TC_ERR_NOMEM;
    }
    tc_utf8_decode(utf8, len, cps, n);
    for (i = 0; i < n; i++) {
        if (s->done && i > 0) {
            /* 確定文字列の途中で問題が完了した場合、残りは次の問題に持ち越さず捨てる */
            break;
        }
        {
            uint32_t misses = s->misses;
            st = tc_session_input_cp(s, cps[i], now_ms);
            if (st != TC_OK) {
                break;
            }
            /*
             * 「誤入力で止める」では、確定文字列の途中で誤りがあれば残りも受け付けない。
             * 例:「七転八起」に「七転び八起き」と確定すると、「び」で止まり「八起き」は捨てる
             * （捨てないと、後ろの文字が偶然一致して問題が完了してしまう）。
             */
            if (s->mode == TC_MODE_STRICT && s->misses != misses) {
                break;
            }
        }
    }
    free(cps);
    return st;
}

tc_status tc_session_backspace(tc_session *s, uint64_t now_ms)
{
    tc_event ev;
    uint32_t rel;
    size_t pos;
    tc_status st;

    if (s == NULL) {
        return TC_ERR_ARG;
    }
    if (s->mode == TC_MODE_STRICT) {
        return TC_OK; /* 誤入力が残らないため訂正の対象がない */
    }
    if (!s->has_problem || s->done) {
        return TC_ERR_STATE;
    }
    if (s->typed_len == 0) {
        return TC_OK; /* 削除する文字がない */
    }
    if (!accept_time(s, now_ms, &rel)) {
        return TC_ERR_STATE;
    }

    pos = s->typed_len - 1;
    ev.t_ms = rel;
    ev.problem = s->problems_set - 1;
    ev.pos = (uint32_t)pos;
    ev.expected = (pos < s->exp_len) ? s->expected[pos] : 0;
    ev.actual = s->typed[pos];
    ev.kind = TC_EV_BACKSPACE;
    ev.correct = 0;
    st = push_event(s, &ev);
    if (st != TC_OK) {
        return st;
    }
    s->last_ms = rel;
    s->corrections++;
    s->typed_len--;
    return TC_OK;
}

void tc_session_finish(tc_session *s, uint64_t now_ms)
{
    uint64_t diff;

    if (s == NULL || s->finished) {
        return;
    }
    s->finished = 1;
    if (!s->started) {
        s->end_ms = 0;
        return;
    }
    diff = s->paused ? paused_diff(s, now_ms) : ((now_ms > s->start_ms) ? now_ms - s->start_ms : 0);
    if (s->limit_ms != 0 && diff > s->limit_ms) {
        diff = s->limit_ms;
    }
    if (diff > 0xFFFFFFFFu) {
        diff = 0xFFFFFFFFu;
    }
    s->end_ms = (uint32_t)diff;
}

uint32_t tc_session_elapsed_ms(const tc_session *s, uint64_t now_ms)
{
    uint64_t diff;

    if (s == NULL || !s->started) {
        return 0;
    }
    if (s->finished) {
        return s->end_ms;
    }
    diff = s->paused ? paused_diff(s, now_ms) : ((now_ms > s->start_ms) ? now_ms - s->start_ms : 0);
    if (s->limit_ms != 0 && diff > s->limit_ms) {
        diff = s->limit_ms;
    }
    if (diff > 0xFFFFFFFFu) {
        diff = 0xFFFFFFFFu;
    }
    return (uint32_t)diff;
}

int tc_session_finished(const tc_session *s, uint64_t now_ms)
{
    if (s == NULL) {
        return 1;
    }
    if (s->finished) {
        return 1;
    }
    return s->started && s->limit_ms != 0 &&
           now_ms >= s->start_ms && now_ms - s->start_ms >= s->limit_ms;
}

int tc_session_problem_done(const tc_session *s)
{
    return (s != NULL && s->done);
}

const uint32_t *tc_session_typed(const tc_session *s, size_t *len)
{
    if (s == NULL) {
        if (len != NULL) {
            *len = 0;
        }
        return NULL;
    }
    if (len != NULL) {
        *len = s->typed_len;
    }
    return s->typed;
}

tc_stats tc_session_stats(const tc_session *s)
{
    tc_stats st;

    memset(&st, 0, sizeof(st));
    if (s == NULL) {
        return st;
    }
    if (s->finished) {
        st.elapsed_ms = s->end_ms;
    } else if (s->started) {
        st.elapsed_ms = s->last_ms;
    }
    st.correct_chars = s->completed_chars;
    if (s->has_problem && !s->done) {
        st.correct_chars += (uint32_t)tc_session_correct_prefix(s);
    }
    st.attempts = s->attempts;
    st.correct_attempts = s->correct_attempts;
    st.misses = s->misses;
    st.corrections = s->corrections;
    st.completed = s->completed;
    return st;
}

const tc_event *tc_session_events(const tc_session *s, size_t *count)
{
    if (s == NULL) {
        if (count != NULL) {
            *count = 0;
        }
        return NULL;
    }
    if (count != NULL) {
        *count = s->ev_count;
    }
    return s->events;
}

size_t tc_session_problem_count(const tc_session *s)
{
    return (s == NULL) ? 0 : s->problems_set;
}

const char *tc_session_problem_utf8(const tc_session *s, size_t index, uint64_t *id)
{
    if (s == NULL || index >= s->problems_set) {
        return NULL;
    }
    if (id != NULL) {
        *id = s->shown_id[index];
    }
    return s->shown_utf8[index];
}

tc_input_mode tc_session_mode(const tc_session *s)
{
    return (s == NULL) ? TC_MODE_STRICT : s->mode;
}

uint32_t tc_session_time_limit(const tc_session *s)
{
    return (s == NULL) ? 0 : s->limit_ms;
}

double tc_stats_speed_cpm(const tc_stats *st)
{
    if (st == NULL || st->elapsed_ms == 0) {
        return -1.0;
    }
    return (double)st->correct_chars * 60000.0 / (double)st->elapsed_ms;
}

double tc_stats_accuracy(const tc_stats *st)
{
    if (st == NULL || st->attempts == 0) {
        return -1.0;
    }
    return (double)st->correct_attempts * 100.0 / (double)st->attempts;
}

const char *tc_status_message(tc_status st)
{
    switch (st) {
    case TC_OK:          return tc_str(TS_ST_OK);
    case TC_ERR_ARG:     return tc_str(TS_ST_ARG);
    case TC_ERR_NOMEM:   return tc_str(TS_ST_NOMEM);
    case TC_ERR_IO:      return tc_str(TS_ST_IO);
    case TC_ERR_EMPTY:   return tc_str(TS_ST_EMPTY);
    case TC_ERR_STATE:   return tc_str(TS_ST_STATE);
    case TC_ERR_DB:      return tc_str(TS_ST_DB);
    case TC_ERR_VERSION: return tc_str(TS_ST_VERSION);
    }
    return tc_str(TS_ST_UNKNOWN);
}
