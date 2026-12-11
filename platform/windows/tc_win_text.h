/*
 * tc_win_text.h - 色や書体の混ざった文字の折り返し表示と、練習用の入力欄
 *
 * 問題文（入力済みは灰色、次の文字は強調）や入力欄（誤りは赤）を描くため、
 * 標準の部品ではなく自前で折り返して描く。
 */
#ifndef TC_WIN_TEXT_H
#define TC_WIN_TEXT_H

#include "tc_win_util.h"

/* 文字の書式 */
typedef struct {
    HFONT    font;
    COLORREF color;
    COLORREF bg;        /* has_bg のときの背景色 */
    int      has_bg;
    int      underline;
} tw_style;

#define TW_MAX_STYLES 4

/*
 * 文字列 s（len 文字、各文字の書式番号 sty）を幅 width で折り返し、(x, y) から描く。
 * draw が 0 なら測るだけ。'\n' で改行する。半角の語は空白の位置で、日本語は文字の間で折り返す。
 * 戻り値は全体の高さ。end には最後の文字の直後の位置（行の上端）、end_h にはその行の高さを返す。
 */
int tw_flow(HDC dc, const wchar_t *s, const unsigned char *sty, int len,
            const tw_style *st, int nst, int x, int y, int width, int draw,
            POINT *end, int *end_h);

/* 部品の種類を登録する */
void tw_register_classes(HINSTANCE inst);

/* 表示だけの欄（背景はウィンドウと同じ色） */
#define TW_PANEL_CLASS L"TCTextPanel"
/* 練習用の入力欄（白地に枠） */
#define TW_INPUT_CLASS L"TCInputBox"

/* 欄の内容を設定する（内容と書式はコピーされる） */
void tw_text_set(HWND h, const wchar_t *s, const unsigned char *sty, int len,
                 const tw_style *st, int nst);

/* 入力欄から呼ばれる処理 */
typedef struct {
    /* 確定した文字列（日本語入力の確定、または1文字の入力） */
    void (*commit)(void *ctx, const wchar_t *s, int len);
    /* Backspace（変換中の文字の削除は日本語入力側で処理されるので来ない） */
    void (*backspace)(void *ctx);
    void *ctx;
} tw_input_cb;

void tw_input_set_callbacks(HWND h, const tw_input_cb *cb);
/* 入力を受け付けるか（練習中だけ受け付ける） */
void tw_input_set_enabled(HWND h, int on);

#endif
