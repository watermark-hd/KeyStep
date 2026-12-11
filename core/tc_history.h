/*
 * tc_history.h - 練習履歴の保存（SQLite）
 *
 * 1回の練習（セッション）ごとに、次の3種類を1つのトランザクションで保存する。
 *   sessions         条件と集計結果（設計書 9章の最小項目）
 *   session_problems 出題した問題（問題IDと問題文）
 *   events           入力イベント全件（苦手分析用。後から復元できないため必ず保存する）
 *
 * データベースはすべてのプラットフォームで同じ形式。
 * SQLite のファイル形式はバイト順に依存しないため、PowerPC と Intel の間でそのまま持ち運べる。
 */
#ifndef TC_HISTORY_H
#define TC_HISTORY_H

#include "tc_common.h"
#include "tc_session.h"

#ifdef __cplusplus
extern "C" {
#endif

/* このアプリが扱うデータベースの版 */
#define TC_HISTORY_SCHEMA_VERSION 2

/* 自己ベスト・前回比較の対象にする最低練習時間（短すぎる記録は速度が不安定なため除外） */
#define TC_HISTORY_MIN_ELAPSED_MS 10000u

typedef struct tc_history tc_history;

/* 練習の条件。文字列はすべて UTF-8 */
typedef struct {
    int64_t     started_unix;  /* 練習開始日時（UNIX 時間、秒） */
    const char *set_id;        /* 問題セットID（ファイル名から拡張子を除いたもの。NFC に正規化して渡す） */
    uint64_t    set_version;   /* 問題セットの版（tc_problemset.version） */
    const char *genre;         /* ジャンル名（表示用） */
    const char *practice;      /* 練習方式: "free"（自由練習）/ "timed"（時間測定） */
    const char *input_method;  /* 入力方式（未判定の場合は空文字列） */
    const char *platform;      /* 例: "macos-ppc", "macos-x86_64", "windows-x64" */
    const char *app_version;   /* 例: "0.1.0" */
} tc_session_info;

/* 自己ベスト・前回との比較結果 */
typedef struct {
    int    eligible;       /* 今回の記録が比較対象になる長さか */
    int    has_best;       /* 同じ条件の過去の記録があるか（今回を除く） */
    double best_cpm;       /* 過去の自己ベスト（文字/分） */
    int    is_new_best;    /* 今回が自己ベスト更新か */
    int    has_previous;   /* 前回の記録があるか */
    double prev_cpm;       /* 前回の入力速度 */
    double prev_accuracy;  /* 前回の正確性（%） */
} tc_history_compare;

/* データベースを開く（なければ作成する）。path は UTF-8 */
tc_status tc_history_open(tc_history **out, const char *path);
void tc_history_close(tc_history *h);

/*
 * 練習結果を保存する。保存した記録の番号を out_id に返す（NULL 可）。
 * 1文字も入力していない練習は保存せず TC_ERR_EMPTY を返す。
 */
tc_status tc_history_save(tc_history *h, const tc_session_info *info,
                          const tc_session *s, int64_t *out_id);

/*
 * 保存済みの記録 id について、同じ条件（問題セット・練習方式・判定方式・入力方式・時間制限）の
 * 過去の記録と比較する。
 */
tc_status tc_history_compare_with_past(tc_history *h, int64_t id, tc_history_compare *out);

/* 保存されている練習の件数 */
tc_status tc_history_count(tc_history *h, int64_t *out_count);

/* ---- 成長の可視化（フェーズ2） ---- */

/* 比較の単位となる条件（設計書 5.2: 条件の違う記録は直接比較しない） */
typedef struct {
    char     set_id[128];
    char     genre[128];
    char     practice[16];
    char     judge[16];
    char     input_method[32];
    uint32_t time_limit_ms;
    int64_t  sessions;          /* この条件の練習回数 */
} tc_history_condition;

/* 履歴一覧の1行 */
typedef struct {
    int64_t  id;
    char     local_time[20];    /* 開始日時（地方時 "YYYY-MM-DD HH:MM"） */
    char     set_id[128];
    char     genre[128];
    char     practice[16];
    char     judge[16];
    uint32_t time_limit_ms;
    tc_stats stats;
} tc_history_row;

typedef enum {
    TC_PERIOD_SESSION = 0,  /* 1回ごと */
    TC_PERIOD_DAY,          /* 日別（地方時） */
    TC_PERIOD_WEEK,         /* 週別（月曜始まり） */
    TC_PERIOD_MONTH         /* 月別 */
} tc_period;

/* 成長曲線の1点 */
typedef struct {
    char    label[24];      /* 1回ごと "12/07 18:40"、日別 "2026-12-07"、週別は週の月曜日、月別 "2026-12" */
    double  cpm;            /* 入力速度（期間内は合計文字数 / 合計時間で計算） */
    double  accuracy;       /* 正確性（%）。入力試行がなければ負の値 */
    double  cpm_average;    /* 直近 TC_TREND_AVERAGE_POINTS 点の入力速度の移動平均 */
    int64_t sessions;       /* この点に含まれる練習回数 */
} tc_trend_point;

#define TC_TREND_AVERAGE_POINTS 7

/* 累計（設計書 5.2: 練習量と技能向上は区別して表示する） */
typedef struct {
    int64_t sessions;
    int64_t elapsed_ms;
    int64_t correct_chars;
    int64_t attempts;
} tc_history_totals;

/* 条件の一覧（最近練習した順）。*out は tc_history_free で解放する */
tc_status tc_history_conditions(tc_history *h, tc_history_condition **out, size_t *count);

/* 履歴一覧（新しい順）。filter が NULL なら全件。limit が 0 なら件数制限なし */
tc_status tc_history_list(tc_history *h, const tc_history_condition *filter, size_t limit,
                          tc_history_row **out, size_t *count);

/* 成長曲線。比較対象外の短い練習（TC_HISTORY_MIN_ELAPSED_MS 未満）は含めない */
tc_status tc_history_trend(tc_history *h, const tc_history_condition *cond, tc_period period,
                           tc_trend_point **out, size_t *count);

/* 累計。filter が NULL なら全件 */
tc_status tc_history_get_totals(tc_history *h, const tc_history_condition *filter, tc_history_totals *out);

/*
 * 書き出し（path は UTF-8）。
 *   CSV : 練習ごとの集計（表計算ソフト向け。Excel で文字化けしないよう BOM 付き UTF-8）
 *   JSON: 出題した問題と入力イベントを含む全データ（バックアップ・他のアプリでの分析向け）
 */
tc_status tc_history_export_csv(tc_history *h, const char *path);
tc_status tc_history_export_json(tc_history *h, const char *path);

/* tc_history_conditions / list / trend が返した配列を解放する */
void tc_history_free(void *p);

/* ---- 目標（設計書 5.3） ---- */

typedef struct {
    int    has_cpm;       /* 入力速度の目標があるか */
    double cpm;
    int    has_accuracy;  /* 正確性の目標があるか */
    double accuracy;      /* % */
} tc_goal;

/* 目標の判定結果 */
typedef enum {
    TC_GOAL_NONE = 0,     /* 目標が設定されていない */
    TC_GOAL_SHORT,        /* 練習が短すぎて判定しない（TC_HISTORY_MIN_ELAPSED_MS 未満） */
    TC_GOAL_NOT_MET,      /* 未達成 */
    TC_GOAL_MET           /* 達成 */
} tc_goal_state;

/* 問題セットごとの目標を読む（未設定なら has_* が 0） */
tc_status tc_history_get_goal(tc_history *h, const char *set_id, tc_goal *out);
/* 目標を保存する（has_* が両方 0 なら削除） */
tc_status tc_history_set_goal(tc_history *h, const char *set_id, const tc_goal *goal);
/* 練習結果を目標と比べる */
void tc_goal_evaluate(const tc_goal *goal, const tc_stats *stats,
                      tc_goal_state *cpm_state, tc_goal_state *accuracy_state);

/* ---- 設定（キーボード配列など。全プラットフォームで同じ保存場所） ---- */

/* 設定を読む。なければ default_value を buf にコピーする */
tc_status tc_history_get_setting(tc_history *h, const char *key, const char *default_value,
                                 char *buf, size_t size);
tc_status tc_history_set_setting(tc_history *h, const char *key, const char *value);

#ifdef __cplusplus
}
#endif

#endif /* TC_HISTORY_H */
