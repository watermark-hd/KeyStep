/*
 * tc_lang.h - 表示言語（日本語・英語）と画面の文字列
 *
 * 画面に出す文章は、すべてここの表から ID で取り出す。Mac 版と Windows 版で同じ表を使う。
 * 文字列は UTF-8。書式付きのもの（%d・%s など）は printf の書式で書く。
 *
 * 決まりごと:
 *   - 同じ ID の日本語と英語は、書式指定子（%d・%.1f・%s など）の種類と並びを必ず同じにする。
 *     （テスト test_lang で確かめている。違うと実行時に落ちる）
 *   - 文字列の引数は %s（UTF-8）で渡す。Mac の %@ は使わない。
 *   - 新しい ID は enum の最後（TS_COUNT の前）でなくてもよいが、表（tc_lang.c）にも必ず足す。
 */
#ifndef TC_LANG_H
#define TC_LANG_H

#include "tc_common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TC_LANG_JA = 0,
    TC_LANG_EN = 1,
    TC_LANG_COUNT
} tc_lang;

typedef enum {
    /* ---- 処理結果（tc_status_message） ---- */
    TS_ST_OK = 0,
    TS_ST_ARG,
    TS_ST_NOMEM,
    TS_ST_IO,
    TS_ST_EMPTY,
    TS_ST_STATE,
    TS_ST_DB,
    TS_ST_VERSION,
    TS_ST_UNKNOWN,

    /* ---- メニュー ---- */
    TS_MENU_ABOUT,              /* %s: アプリ名 */
    TS_MENU_HIDE,               /* %s: アプリ名 */
    TS_MENU_QUIT,               /* %s: アプリ名 */
    TS_MENU_EDIT,
    TS_MENU_COPY,
    TS_MENU_SELECT_ALL,
    TS_MENU_PRACTICE,
    TS_MENU_SHOW_HISTORY,
    TS_MENU_SHOW_WEAK,
    TS_MENU_SHOW_KEYBOARD,
    TS_MENU_JIS,
    TS_MENU_US,
    TS_MENU_ADD_PROBLEM,
    TS_MENU_OPEN_USER_FOLDER,
    TS_ABOUT_AUTHOR,            /* %s: 作者名 */

    /* ---- メイン画面 ---- */
    TS_HISTORY_NO_DIR,
    TS_HISTORY_OPEN_FAILED,     /* %s: 理由 */
    TS_GOAL_SHORT,              /* %u: 秒 */
    TS_GOAL_HEAD,
    TS_GOAL_CPM_MET,            /* %.0f: 目標の速度 */
    TS_GOAL_CPM_LEFT,           /* %.0f: 目標の速度, %.1f: 残り */
    TS_GOAL_ACC_MET,            /* %.1f: 目標の正確性 */
    TS_GOAL_ACC_LEFT,           /* %.1f: 目標の正確性, %.1f: 残り */
    TS_SAVE_EMPTY,
    TS_SAVE_FAILED,             /* %s: 理由 */
    TS_SAVE_SHORT,              /* %u: 秒 */
    TS_BEST_NEW,                /* %.1f: これまでの自己ベスト */
    TS_BEST_FIRST,
    TS_BEST,                    /* %.1f: 自己ベスト */
    TS_PREV,                    /* %.1f: 前回, %+.1f: 差 */
    TS_GENRE_USER,              /* %s: ジャンル名 */
    TS_NO_PROBLEMS,
    TS_LABEL_GENRE,
    TS_LABEL_PRACTICE,
    TS_PRACTICE_FREE,
    TS_PRACTICE_ONE_MINUTE,
    TS_PRACTICE_WEAK,
    TS_LABEL_JUDGE,
    TS_JUDGE_STRICT,
    TS_JUDGE_FREE,
    TS_START,
    TS_STOP,
    TS_PROMPT_START,
    TS_REVIEW_BUTTON,
    TS_HISTORY_BUTTON,
    TS_WEAK_BUTTON,
    TS_NO_BUNDLED_PROBLEMS,
    TS_KEYBOARD_SHOWN,
    TS_KEYBOARD_HIDDEN,
    TS_SPACE,
    TS_WEAK_NONE,               /* %d: 日数 */
    TS_WEAK_INTRO,              /* %d: 日数, %s: 苦手な文字 */
    TS_LOAD_FAILED,             /* %s: 理由 */
    TS_PREVIOUS,
    TS_KB_CAPTION_JAPANESE,
    TS_KB_CAPTION_ERROR,
    TS_KB_CAPTION_IDLE,
    TS_KB_CAPTION_MISSES,
    TS_KB_CAPTION_NO_MISSES,
    TS_TIME_WAITING,
    TS_TIME_PAUSED,             /* %.1f: 秒 */
    TS_TIME_LEFT,               /* %.1f: 秒 */
    TS_TIME_ELAPSED,            /* %.1f: 秒 */
    TS_STATUS_LINE,             /* %s: 時間の表示, %u: 完了数, %u: 誤入力数 */
    TS_NOT_ENOUGH_DATA,
    TS_SPEED_CPM,               /* %.1f: 速度 */
    TS_RESULT,                  /* 結果の3行（引数は tc_lang.c の表を参照） */
    TS_FINISHED,

    /* ---- 表示言語 ---- */
    TS_MENU_LANGUAGE,
    TS_LANG_AUTO,
    TS_LANG_JA,
    TS_LANG_EN,
    TS_LANG_RESTART,
    TS_OK,

    /* ---- 指・キーボード ---- */
    TS_FINGER_L_PINKY,
    TS_FINGER_L_RING,
    TS_FINGER_L_MIDDLE,
    TS_FINGER_L_INDEX,
    TS_FINGER_THUMB,
    TS_FINGER_R_INDEX,
    TS_FINGER_R_MIDDLE,
    TS_FINGER_R_RING,
    TS_FINGER_R_PINKY,
    TS_SHIFT_LEFT,
    TS_SHIFT_RIGHT,
    TS_NEXT_KEY_SHIFT,
    TS_NEXT_KEY,
    TS_LEVEL_GOOD,
    TS_LEVEL_PRACTICE,
    TS_LEVEL_WEAK,
    TS_LEVEL_NODATA,

    /* ---- 履歴 ---- */
    TS_HIST_TITLE,
    TS_HIST_CONDITION,
    TS_HIST_PERIOD,
    TS_PERIOD_EACH,
    TS_PERIOD_DAY,
    TS_PERIOD_WEEK,
    TS_PERIOD_MONTH,
    TS_HIST_GOAL_SPEED,
    TS_ACCURACY,
    TS_HIST_GOAL_SET,
    TS_COL_TIME,
    TS_COL_SPEED,
    TS_COL_ELAPSED,
    TS_COL_COMPLETED,
    TS_COL_MISSES,
    TS_EXPORT_CSV,
    TS_EXPORT_JSON,
    TS_HIST_ALL_RECORDS,
    TS_HIST_CONDITION_ITEM,
    TS_HIST_TIMED_MIN,
    TS_HIST_TIMED_SEC,
    TS_DUR_HM,
    TS_DUR_M,
    TS_DUR_S,
    TS_SECONDS_0,
    TS_HIST_CANNOT_OPEN,
    TS_HIST_TOTALS,
    TS_HIST_THIS_CONDITION,
    TS_HIST_ALL,
    TS_HIST_CHART_PICK,
    TS_HIST_CHART_EMPTY,
    TS_GOAL_INVALID,
    TS_GOAL_SAVED,
    TS_GOAL_SAVE_FAILED,
    TS_EXPORTED,
    TS_EXPORT_FAILED,
    TS_FILTER_CSV,
    TS_FILTER_JSON,
    TS_FILTER_TXT,
    TS_CHART_LEGEND,
    TS_CHART_GOAL,
    TS_CHART_SPEED,
    TS_CSV_HEADER,

    /* ---- 苦手分析 ---- */
    TS_FULLWIDTH_SPACE,
    TS_WEAK_TITLE,
    TS_WEAK_ALL_GENRES,
    TS_WEAK_LAST14,
    TS_WEAK_LAST30,
    TS_WEAK_ALL_TIME,
    TS_WEAK_CHARS_HEAD,
    TS_WEAK_PROBLEMS_HEAD,
    TS_COL_CHAR,
    TS_COL_RATE,
    TS_COL_ATTEMPTS,
    TS_COL_CONFUSED,
    TS_COL_PREV,
    TS_COL_PROBLEM,
    TS_COL_SHOWN,
    TS_NOTE,
    TS_WEAK_NOTE,
    TS_WEAK_LAYOUT,
    TS_WEAK_KB_CAPTION,
    TS_WEAK_CANNOT_OPEN,
    TS_WEAK_FAILED,
    TS_KIND_CASE,
    TS_KIND_WIDTH,
    TS_KIND_SKIP,
    TS_KIND_EXTRA,
    TS_KIND_OTHER,
    TS_WEAK_SUM_COUNTS,
    TS_WEAK_SUM_RATE,
    TS_WEAK_SUM_TREND,
    TS_TREND_BETTER,
    TS_TREND_WORSE,
    TS_TREND_FLAT,
    TS_WEAK_SUM_KINDS_HEAD,
    TS_WEAK_SUM_KIND_LINE,
    TS_WEAK_SUM_EMPTY,
    TS_LOW_DATA,
    TS_CONFUSED_ITEM,
    TS_PREV_ITEM,
    TS_CMP_BETTER,
    TS_CMP_WORSE,
    TS_CMP_SAME,

    /* ---- 問題の追加 ---- */
    TS_ADD_TITLE,
    TS_ADD_NAME,
    TS_ADD_TEXT,
    TS_ADD_NOTE_HINT,
    TS_ADD_BUTTON,
    TS_ADD_HELP_MAC,
    TS_ADD_HELP_WIN,
    TS_ADD_IMPORT,
    TS_ADD_IMPORT_TITLE,
    TS_ADD_OPEN_FOLDER,
    TS_ADD_NEW_GENRE,
    TS_ADD_NO_DIR,
    TS_ADD_NEED_NAME,
    TS_ADD_NEED_TEXT,
    TS_ADD_NO_TAB,
    TS_ADD_EXISTS,
    TS_ADD_FAILED,
    TS_ADD_DONE,
    TS_ADD_READ_FAILED,
    TS_ADD_TOO_BIG,
    TS_ADD_ENCODING,
    TS_ADD_GENRE_EXISTS,
    TS_ADD_GENRE_EXISTS_INFO,
    TS_ADD_GENRE_EXISTS_ASK,
    TS_ADD_DO_ADD,
    TS_CANCEL,
    TS_IMPORT_DONE_SKIP,
    TS_IMPORT_DONE,
    TS_IMPORT_NONE_DUP,
    TS_IMPORT_NONE_EMPTY,
    TS_IMPORT_FAILED,

    /* ---- おさらい ---- */
    TS_REVIEW_TITLE,

    /* ---- Windows 版だけのもの ---- */
    TS_NO_PROBLEM_FILES_WIN,
    TS_ABOUT_WIN,
    TS_WMENU_FILE,
    TS_WMENU_EXIT,
    TS_WMENU_PRACTICE,
    TS_WMENU_HISTORY,
    TS_WMENU_WEAK,
    TS_WMENU_KEYBOARD,
    TS_WMENU_JIS,
    TS_WMENU_US,
    TS_WMENU_ADD,
    TS_WMENU_FOLDER,
    TS_WMENU_LANGUAGE,
    TS_WMENU_HELP,
    TS_WMENU_ABOUT,

    TS_COUNT
} tc_str_id;

/* 表示言語を決める（起動時に1回。決めるまでは日本語） */
void tc_lang_set(tc_lang lang);
tc_lang tc_lang_get(void);

/*
 * 言語コード（"ja"・"ja-JP"・"ja_JP"・"en-US" など）から表示言語を選ぶ。
 * 日本語なら TC_LANG_JA、それ以外はすべて TC_LANG_EN。NULL や空なら TC_LANG_JA。
 */
tc_lang tc_lang_from_code(const char *code);

/* 今の表示言語の文字列（UTF-8）。範囲外の ID なら "" */
const char *tc_str(tc_str_id id);
/* 言語を指定して取り出す（テスト用） */
const char *tc_str_in(tc_lang lang, tc_str_id id);

#ifdef __cplusplus
}
#endif

#endif /* TC_LANG_H */
