/*
 * tc_session.h - 入力判定・計測・入力イベント記録
 *
 * UI 側の役割:
 *   - IME が確定した文字列を tc_session_input_utf8() に渡す（変換中の文字列は渡さない）
 *   - Backspace を tc_session_backspace() に渡す
 *   - 時刻は単調増加するミリ秒値（起点は任意）を毎回渡す
 *   - 問題が完了したら（tc_session_problem_done()）次の問題を設定する
 *
 * 指標の定義（設計書 5.1）:
 *   入力速度 = 正しく入力された文字数 / 経過分
 *   正確性   = 正しい入力試行数 / 全入力試行数 × 100
 *   経過時間 = 最初の入力から終了まで（時間制限がある場合は制限時間で打ち切る）
 *   Backspace は入力試行に含めず、訂正回数として別に数える。
 *   訂正しても過去の誤入力の記録は消さない。
 */
#ifndef TC_SESSION_H
#define TC_SESSION_H

#include "tc_common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    /* 誤入力は入力欄に残さず、カーソルも進めない（一般的なタイピング練習の方式） */
    TC_MODE_STRICT = 0,
    /* 誤入力も入力欄に残り、Backspace で訂正する（実際の文書・コード入力に近い方式） */
    TC_MODE_FREE = 1
} tc_input_mode;

typedef enum {
    TC_EV_CHAR = 0,       /* 文字の入力 */
    TC_EV_BACKSPACE = 1   /* 1文字削除 */
} tc_event_kind;

/* 入力イベント1件。苦手分析（フェーズ3）のため、フェーズ1から全件記録する */
typedef struct {
    uint32_t t_ms;      /* 最初の入力からの経過ミリ秒 */
    uint32_t problem;   /* セッション内での出題順（0始まり） */
    uint32_t pos;       /* 問題文中の位置（0始まり） */
    uint32_t expected;  /* 入力すべき文字（問題文の範囲外なら 0） */
    uint32_t actual;    /* 入力された文字（Backspace の場合は削除された文字） */
    uint8_t  kind;      /* tc_event_kind */
    uint8_t  correct;   /* 正しい入力なら 1 */
} tc_event;

/* 集計結果 */
typedef struct {
    uint32_t elapsed_ms;        /* 経過時間 */
    uint32_t correct_chars;     /* 正しく入力された文字数 */
    uint32_t attempts;          /* 全入力試行数（Backspace を除く） */
    uint32_t correct_attempts;  /* 正しい入力試行数 */
    uint32_t misses;            /* 誤入力回数 */
    uint32_t corrections;       /* 訂正回数（Backspace の回数） */
    uint32_t completed;         /* 完了問題数 */
} tc_stats;

typedef struct tc_session tc_session;

tc_session *tc_session_new(tc_input_mode mode);
void tc_session_free(tc_session *s);

/* 時間制限（ミリ秒）。0 は制限なし。最初の入力より前に設定する */
tc_status tc_session_set_time_limit(tc_session *s, uint32_t limit_ms);

/*
 * 問題と問題の間で計測を止める（説明を読む時間を計測に含めないため）。
 * 有効にすると、問題を完了してから次の入力までの時間のうち TC_SESSION_PAUSE_GRACE_MS を超えた分を
 * 経過時間に含めない。時間制限のある練習では使わない（設定しても無視する）。
 */
#define TC_SESSION_PAUSE_GRACE_MS 1000u
tc_status tc_session_set_pause_between(tc_session *s, int on);
/* 問題と問題の間で計測を止めている最中なら 1（表示用） */
int tc_session_paused(const tc_session *s, uint64_t now_ms);

/* 次の問題を設定する（text は内部にコピーされる） */
tc_status tc_session_set_problem(tc_session *s, const uint32_t *text, size_t len);

/* IME などで確定した文字列を渡す */
tc_status tc_session_input_utf8(tc_session *s, const char *utf8, size_t len, uint64_t now_ms);

/* 1文字を渡す */
tc_status tc_session_input_cp(tc_session *s, uint32_t cp, uint64_t now_ms);

/* Backspace（STRICT モードでは何もしない） */
tc_status tc_session_backspace(tc_session *s, uint64_t now_ms);

/* セッションを終了する。以後の入力は TC_ERR_STATE になる */
void tc_session_finish(tc_session *s, uint64_t now_ms);

/* 現在の経過時間（表示用）。開始前は 0、時間制限がある場合は制限時間で打ち切る */
uint32_t tc_session_elapsed_ms(const tc_session *s, uint64_t now_ms);

/* 時間切れなどで終了済みなら 1 */
int tc_session_finished(const tc_session *s, uint64_t now_ms);

/* 現在の問題が完了していれば 1 */
int tc_session_problem_done(const tc_session *s);

/* 現在の問題で、先頭から正しく入力できている文字数 */
size_t tc_session_correct_prefix(const tc_session *s);

/* 入力欄の内容（FREE モードでは誤入力を含む） */
const uint32_t *tc_session_typed(const tc_session *s, size_t *len);

/* 集計結果 */
tc_stats tc_session_stats(const tc_session *s);

/* 入力イベントの一覧 */
const tc_event *tc_session_events(const tc_session *s, size_t *count);

/* 出題した問題の数（tc_event.problem の範囲） */
size_t tc_session_problem_count(const tc_session *s);

/* index 番目に出題した問題の UTF-8 文字列と問題ID（範囲外なら NULL） */
const char *tc_session_problem_utf8(const tc_session *s, size_t index, uint64_t *id);

/* 判定方式と時間制限 */
tc_input_mode tc_session_mode(const tc_session *s);
uint32_t tc_session_time_limit(const tc_session *s);

/* 入力速度（文字/分）と正確性（%）。データがない場合は負の値を返す */
double tc_stats_speed_cpm(const tc_stats *st);
double tc_stats_accuracy(const tc_stats *st);

#ifdef __cplusplus
}
#endif

#endif /* TC_SESSION_H */
