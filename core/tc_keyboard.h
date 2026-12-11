/*
 * tc_keyboard.h - キーボード配列（JIS / US）と運指
 *
 * 次に押すキーの案内とヒートマップに使う。
 * 設計書 7章: JIS と US で記号の位置が違うため、配列ごとに文字とキーを対応させる。
 * 文字の統計（苦手分析）と物理キーの対応は、この表示用モジュールで変換する。
 *
 * 座標はキー1個分を 1.0 とする単位。左上が (0, 0)、y は下向きに増える。
 */
#ifndef TC_KEYBOARD_H
#define TC_KEYBOARD_H

#include "tc_common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TC_KB_JIS = 0,
    TC_KB_US  = 1,
    TC_KB_COUNT
} tc_kb_layout;

/* 指（左手の小指から右手の小指まで） */
typedef enum {
    TC_FINGER_L_PINKY = 0,
    TC_FINGER_L_RING,
    TC_FINGER_L_MIDDLE,
    TC_FINGER_L_INDEX,
    TC_FINGER_THUMB,
    TC_FINGER_R_INDEX,
    TC_FINGER_R_MIDDLE,
    TC_FINGER_R_RING,
    TC_FINGER_R_PINKY,
    TC_FINGER_COUNT
} tc_finger;

typedef enum {
    TC_KEY_CHAR = 0,   /* 文字キー */
    TC_KEY_SPACE,
    TC_KEY_SHIFT_L,
    TC_KEY_SHIFT_R,
    TC_KEY_OTHER       /* Tab・Enter など（案内には使わない） */
} tc_key_role;

typedef struct {
    float       x, y, w;         /* 位置と幅（キー単位）。高さは 1 */
    tc_key_role role;
    uint8_t     finger;          /* tc_finger */
    uint8_t     home;            /* ホームポジションの目印（F・J） */
    uint32_t    base;            /* そのまま押したときの文字（なければ 0） */
    uint32_t    shift;           /* Shift と押したときの文字（なければ 0） */
    char        label[12];       /* キーの表示（UTF-8） */
    char        shift_label[8];  /* Shift 側の表示（文字キーで英字以外のとき） */
} tc_key;

typedef struct {
    const char   *name;          /* "JIS" / "US" */
    const tc_key *keys;
    size_t        count;
    float         width, height; /* 全体の大きさ（キー単位） */
} tc_keyboard;

/* 配列を得る（範囲外なら NULL） */
const tc_keyboard *tc_keyboard_get(tc_kb_layout id);

/* 設定の文字列 "jis" / "us" と相互変換する（不明なら JIS） */
tc_kb_layout tc_keyboard_from_name(const char *name);
const char  *tc_keyboard_setting_name(tc_kb_layout id);

/*
 * 文字を入力するキーを探す。見つかれば 1 を返し、キーの番号と Shift の要否を入れる。
 * キーボードで直接入力できない文字（かな・漢字・全角文字など）は 0。
 */
int tc_keyboard_lookup(const tc_keyboard *kb, uint32_t cp, size_t *key, int *shift);

/* finger の指で打つキーと組み合わせる Shift キー（反対の手）。なければ (size_t)-1 */
size_t tc_keyboard_shift_key(const tc_keyboard *kb, tc_finger finger);

/* 指の名前（"左手小指" など、UTF-8） */
const char *tc_finger_name(tc_finger finger);

#ifdef __cplusplus
}
#endif

#endif /* TC_KEYBOARD_H */
