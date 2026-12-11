/*
 * tc_win_windows.h - 補助ウィンドウ（履歴・苦手分析・問題の追加）
 *
 * 画面の構成と動きは Mac 版（TCHistoryController / TCChartView / TCWeakController /
 * TCAddProblemController）に合わせる。集計はすべて共通コアで行う。
 * ウィンドウは最初に表示するときに作り、閉じても隠すだけにする。
 */
#ifndef TC_WIN_WINDOWS_H
#define TC_WIN_WINDOWS_H

#include "tc_win_util.h"
#include "tc_history.h"
#include "tc_keyboard.h"

/* ---- 履歴 ---- */
void tw_history_init(HINSTANCE inst, HWND owner, tc_history *h, HFONT ui, HFONT small);
void tw_history_show(void);
/* 練習が終わったときに、表示中なら読み直す */
void tw_history_reload_if_visible(void);

/* ---- 苦手分析 ---- */
void tw_weak_init(HINSTANCE inst, HWND owner, tc_history *h, HFONT ui, HFONT small);
/* ジャンル（問題セットIDと表示名、UTF-8）の一覧を渡す。選択はできるだけ保つ */
void tw_weak_set_sets(char *const *ids, char *const *names, int n);
void tw_weak_set_keyboard(const tc_keyboard *kb);
/* set_id のジャンルを選んで表示する（すでに表示中なら選択は変えない） */
void tw_weak_show(const char *set_id);
void tw_weak_reload_if_visible(void);

/* ---- 問題の追加 ---- */
/*
 * user_dir は自作の問題を置くフォルダ。added は問題を追加したとき、
 * open_folder は「問題のフォルダを開く」を押したときに呼ばれる。
 */
void tw_add_init(HINSTANCE inst, HWND owner, HFONT ui, HFONT small, const wchar_t *user_dir,
                 void (*added)(void), void (*open_folder)(void));
void tw_add_show(void);
/* 練習中は追加できないようにする（表示中なら隠す） */
void tw_add_hide(void);

/* 補助ウィンドウの Tab・Enter・Esc の処理（処理したら 1） */
int tw_windows_message(MSG *m);

#endif
