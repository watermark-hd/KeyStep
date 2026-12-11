/*
 * tc_win_keyboard.h - キーボードの絵（次のキーの案内・ヒートマップ）
 *
 * Mac 版（platform/macos/TCKeyboardView.m）と同じ見た目にする。
 * キーは実物に近い明るい色で描き、ウィンドウの高さが足りないときは上から見える分だけ描く
 * （出し入れのときに引き出しのように見える）。
 */
#ifndef TC_WIN_KEYBOARD_H
#define TC_WIN_KEYBOARD_H

#include "tc_win_util.h"
#include "tc_keyboard.h"

#define TW_KEYBOARD_CLASS L"TCKeyboard"

/* 絵の高さ（96dpi）。入れ物がこれより低いときは下が切れる */
#define TW_KEYBOARD_H 206

void tw_keyboard_register(HINSTANCE inst);

void tw_keyboard_set(HWND h, const tc_keyboard *kb);
/* 運指の案内。cp が 0 またはキーボードで打てない文字なら、指の色分けだけを表示する */
void tw_keyboard_guide(HWND h, uint32_t cp);
/* ヒートマップ。lv はキーの数だけの tc_weak_level、texts はキーごとの補足（UTF-8、NULL 可） */
void tw_keyboard_levels(HWND h, const unsigned char *lv, const char *const *texts, int legend);
/* 下に表示する説明（UTF-8） */
void tw_keyboard_caption(HWND h, const char *utf8);

#endif
