/*
 * tc_win_util.h - Windows 版の共通の小道具（文字列の変換・フォント・画面の拡大率）
 */
#ifndef TC_WIN_UTIL_H
#define TC_WIN_UTIL_H

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601   /* Windows 7 以降 */
#endif
#include <windows.h>

#include <stddef.h>
#include <stdint.h>

/* 画面の拡大率（96 が 100%） */
extern int g_dpi;
/* 96dpi で考えた長さを、今の画面の画素数にする */
int tw_px(int v);

/* UTF-8 → UTF-16（呼び出し側で free する。失敗なら NULL） */
wchar_t *tw_u2w(const char *s);
/* UTF-16 → UTF-8（len が負なら NUL まで。呼び出し側で free する） */
char *tw_w2u(const wchar_t *s, int len);
/* コードポイント列 → UTF-16（*out_len に長さ。呼び出し側で free する） */
wchar_t *tw_cps2w(const uint32_t *cps, size_t n, int *out_len);

/* UTF-8 の文字列を部品に表示する */
void tw_set_text(HWND h, const char *utf8);

/* faces の中で最初に見つかったフォントを作る（なければ最後の名前で作る）。px は 96dpi での大きさ */
HFONT tw_font(const wchar_t *const *faces, int px, int bold);

/*
 * 調査用の記録。%APPDATA%\TypingApp\debug.txt があるときだけ、同じ場所の debug.log に追記する。
 * 利用者には関係しない（ファイルを置かなければ何もしない）。
 */
void tw_log_open(const wchar_t *dir);
void tw_log(const char *fmt, ...);

/* 単調増加するミリ秒時計 */
uint64_t tw_now_ms(void);

/* ---- 補助ウィンドウ（履歴・苦手分析・問題の追加）の部品 ---- */

/*
 * 大きさを変えられない補助ウィンドウを作る。cw, ch は中身の大きさ（96dpi）。
 * クラスは初回に登録する。背景はボタンの色。閉じるボタンでは隠すだけにするのは proc 側で行う。
 */
HWND tw_tool_window(HINSTANCE inst, const wchar_t *cls, WNDPROC proc, HWND owner,
                    const char *title, int cw, int ch);
/* 中身の部品を作る（座標は 96dpi） */
HWND tw_child(HWND parent, const wchar_t *cls, const char *text, DWORD style, int id,
              HFONT font, int x, int y, int w, int h);
/* 表形式のリスト。titles と widths（96dpi）と right（右寄せなら 1）を n 列 */
HWND tw_list(HWND parent, HFONT font, int x, int y, int w, int h,
             const char *const *titles, const int *widths, const int *right, int n);
/* 表のセルに UTF-8 の文字列を入れる（col が 0 なら行を足す） */
void tw_list_set(HWND list, int row, int col, const char *utf8);
/* 部品の文字列を UTF-8 で取り出す（呼び出し側で free する） */
char *tw_get_text(HWND h);
/* ウィンドウを持ち主の中央に置く */
void tw_center_on(HWND w, HWND owner);

#endif
