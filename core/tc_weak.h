/*
 * tc_weak.h - 苦手分析（設計書 6章）
 *
 * 保存済みの入力イベントから、文字別・問題別の誤入力率と誤入力の傾向を集計する。
 *
 * 集計の考え方
 *   - 誤入力率 = 誤入力回数 / 入力試行回数（出現回数を分母にする）。
 *   - 「誤入力も残す」判定では、入力欄に誤った文字が残っている間の入力は数えない。
 *     先行する誤りに引きずられた入力まで苦手と数えないため（クリーンな試行だけを数える）。
 *   - 試行回数が TC_WEAK_MIN_ATTEMPTS 未満の文字はデータ不足として扱い、苦手と断定しない。
 */
#ifndef TC_WEAK_H
#define TC_WEAK_H

#include "tc_common.h"
#include "tc_history.h"
#include "tc_problemset.h"

#ifdef __cplusplus
extern "C" {
#endif

/* これ未満の試行回数はデータ不足 */
#define TC_WEAK_MIN_ATTEMPTS 10
/* 判定の境目（誤入力率 %） */
#define TC_WEAK_GOOD_RATE     3.0   /* 未満なら得意 */
#define TC_WEAK_BAD_RATE      8.0   /* 以上なら苦手。その間は要練習 */

typedef enum {
    TC_LEVEL_NODATA = 0,  /* データ不足 */
    TC_LEVEL_GOOD,        /* 得意 */
    TC_LEVEL_PRACTICE,    /* 要練習 */
    TC_LEVEL_WEAK         /* 苦手 */
} tc_weak_level;

/* 誤入力の種類（設計書 6.2） */
typedef enum {
    TC_ERR_KIND_CASE = 0,   /* 大文字・小文字の違い（a ↔ A） */
    TC_ERR_KIND_WIDTH,      /* 全角・半角の違い（( ↔ （） */
    TC_ERR_KIND_SKIP,       /* 欠落: 次の文字を先に入力した（print → prnt） */
    TC_ERR_KIND_REPEAT,     /* 余分: 直前の文字を重ねて入力した（print → priint） */
    TC_ERR_KIND_OTHER,      /* 置換: その他の打ち間違い */
    TC_ERR_KIND_COUNT
} tc_error_kind;

/* 文字別の集計 */
typedef struct {
    uint32_t cp;              /* 入力すべき文字 */
    int64_t  attempts;        /* 試行回数（対象期間） */
    int64_t  misses;          /* 誤入力回数（対象期間） */
    int64_t  prev_attempts;   /* 直前の同じ長さの期間（改善状況の比較用。期間指定なしなら 0） */
    int64_t  prev_misses;
    uint32_t confused_with;   /* 最も多く打ち間違えた文字（なければ 0） */
    int64_t  confused_count;
} tc_weak_char;

/* 問題別の集計 */
typedef struct {
    uint64_t id;              /* 問題ID */
    char    *text;            /* 問題文（UTF-8） */
    int64_t  shown;           /* 出題回数 */
    int64_t  attempts;
    int64_t  misses;
} tc_weak_problem;

typedef struct {
    tc_weak_char    *chars;          /* 文字コード順 */
    size_t           char_count;
    tc_weak_problem *problems;       /* 誤入力率の高い順（データ不足のものは後ろ） */
    size_t           problem_count;
    int64_t          error_kinds[TC_ERR_KIND_COUNT];
    int64_t          sessions;       /* 対象期間の練習回数 */
    int64_t          attempts;       /* 対象期間の試行回数の合計 */
    int64_t          misses;
} tc_weak_report;

/*
 * 苦手分析を行う。
 *   set_id   問題セットで絞り込む（NULL ならすべて）
 *   days     直近何日を対象にするか（0 ならすべて）
 *   now_unix 現在時刻（UNIX 時間、秒）
 * 結果は tc_weak_report_free で解放する。
 */
tc_status tc_weak_analyze(tc_history *h, const char *set_id, int days, int64_t now_unix,
                          tc_weak_report *out);
void tc_weak_report_free(tc_weak_report *r);

/* 文字の集計を探す（なければ NULL） */
const tc_weak_char *tc_weak_find_char(const tc_weak_report *r, uint32_t cp);

/* 誤入力率（%）。試行がなければ負の値 */
double tc_weak_rate(int64_t attempts, int64_t misses);
/* 試行回数と誤入力回数から判定する */
tc_weak_level tc_weak_level_of(int64_t attempts, int64_t misses);

/* 誤入力の種類を判定する（prev / next は問題文の前後の文字。なければ 0） */
tc_error_kind tc_weak_classify(uint32_t expected, uint32_t actual, uint32_t prev, uint32_t next);

/*
 * 苦手克服モードの出題の重み（設計書 6.3）。
 * 問題ごとに weights[i] を計算する。どの問題も 1 以上の重みを持つため、通常問題も混ざる。
 * 苦手な文字を含む問題・誤入力率の高い問題ほど重くなる。改善すれば誤入力率が下がり、
 * 重みも自然に下がる（直近の期間で分析した結果を渡す）。
 */
void tc_weak_weights(const tc_weak_report *r, const tc_problemset *ps, double *weights);

/* 重みに従って 1 問選ぶ。r01 は [0, 1) の乱数 */
size_t tc_weak_pick(const double *weights, size_t count, double r01);

#ifdef __cplusplus
}
#endif

#endif /* TC_WEAK_H */
