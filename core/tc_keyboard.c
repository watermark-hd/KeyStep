/*
 * tc_keyboard.c - キーボード配列（JIS / US）と運指
 */
#include "tc_keyboard.h"
#include "tc_utf8.h"
#include "tc_lang.h"

#include <string.h>

/* 「なし」を表す印（配列の定義文字列の中だけで使う） */
#define NONE '\x01'

#define MAX_KEYS 64

/* 1段分の定義 */
typedef struct {
    const char *lead_label;  /* 段の左端の特殊キー（NULL ならなし） */
    float       lead_w;
    tc_key_role lead_role;
    const char *base;        /* 文字キー（そのまま） */
    const char *shift;       /* 文字キー（Shift） */
    const char *tail_label;  /* 段の右端の特殊キー（NULL ならなし） */
    float       tail_w;
    tc_key_role tail_role;
} row_def;

static const row_def US_ROWS[4] = {
    { NULL,    0.0f,  TC_KEY_OTHER,   "`1234567890-=",   "~!@#$%^&*()_+",  "BS",    2.0f,  TC_KEY_OTHER },
    { "Tab",   1.5f,  TC_KEY_OTHER,   "qwertyuiop[]\\",  "QWERTYUIOP{}|",  NULL,    0.0f,  TC_KEY_OTHER },
    { "Caps",  1.75f, TC_KEY_OTHER,   "asdfghjkl;'",     "ASDFGHJKL:\"",   "Enter", 2.25f, TC_KEY_OTHER },
    { "Shift", 2.25f, TC_KEY_SHIFT_L, "zxcvbnm,./",      "ZXCVBNM<>?",     "Shift", 2.75f, TC_KEY_SHIFT_R }
};

/*
 * JIS: 0 の Shift はなし。¥ キーは \（Mac は「¥キーで入力する文字」の設定、Windows は既定）。
 * ろキーは Shift で _（そのままの \ は ¥ キーで案内する）。
 */
static const row_def JIS_ROWS[4] = {
    { "",      1.0f,  TC_KEY_OTHER,   "1234567890-^\\",  "!\"#$%&'()\x01=~|", "BS",    1.0f,  TC_KEY_OTHER },
    { "Tab",   1.5f,  TC_KEY_OTHER,   "qwertyuiop@[",    "QWERTYUIOP`{",   "Enter", 1.5f,  TC_KEY_OTHER },
    { "Caps",  1.75f, TC_KEY_OTHER,   "asdfghjkl;:]",    "ASDFGHJKL+*}",   "",      1.25f, TC_KEY_OTHER },
    { "Shift", 2.25f, TC_KEY_SHIFT_L, "zxcvbnm,./\x01",  "ZXCVBNM<>?_",    "Shift", 1.75f, TC_KEY_SHIFT_R }
};

static tc_key     g_keys[TC_KB_COUNT][MAX_KEYS];
static tc_keyboard g_kb[TC_KB_COUNT];
static int        g_built = 0;

/* そのまま押したときの文字から指を決める（左右の端は小指） */
static tc_finger finger_for(uint32_t c, int left_half)
{
    static const char *const sets[] = {
        "`1qaz", "2wsx", "3edc", "45rtfgvb", "", "67yuhjnm", "8ik,", "9ol."
    };
    int f;
    if (c >= 'A' && c <= 'Z') {
        c += 32;
    }
    for (f = 0; f < 8; f++) {
        if (c != 0 && c < 0x80 && strchr(sets[f], (int)c) != NULL) {
            return (tc_finger)f;
        }
    }
    return left_half ? TC_FINGER_L_PINKY : TC_FINGER_R_PINKY;
}

static void set_label(char *dst, size_t size, uint32_t c)
{
    char buf[4];
    size_t n;
    if (c == 0) {
        dst[0] = '\0';
        return;
    }
    n = tc_utf8_encode(c, buf);
    if (n >= size) {
        n = size - 1;
    }
    memcpy(dst, buf, n);
    dst[n] = '\0';
}

static size_t add_key(tc_key *keys, size_t n, float x, float y, float w, tc_key_role role,
                      tc_finger finger, const char *label)
{
    tc_key *k;
    if (n >= MAX_KEYS) {
        return n;
    }
    k = &keys[n];
    memset(k, 0, sizeof(*k));
    k->x = x;
    k->y = y;
    k->w = w;
    k->role = role;
    k->finger = (uint8_t)finger;
    if (label != NULL) {
        strncpy(k->label, label, sizeof(k->label) - 1);
    }
    return n + 1;
}

static void build_one(tc_kb_layout id, const row_def *rows, const char *name)
{
    tc_key *keys = g_keys[id];
    size_t n = 0;
    float width = 15.0f;
    int r;

    for (r = 0; r < 4; r++) {
        const row_def *d = &rows[r];
        float x = 0.0f, y = (float)r;
        size_t i, len = strlen(d->base);

        if (d->lead_label != NULL) {
            n = add_key(keys, n, x, y, d->lead_w, d->lead_role, TC_FINGER_L_PINKY, d->lead_label);
            x += d->lead_w;
        }
        for (i = 0; i < len; i++) {
            uint32_t b = (unsigned char)d->base[i];
            uint32_t s = (unsigned char)d->shift[i];
            tc_key *k;
            float w = 1.0f;

            /* US の \ キーは幅 1.5 */
            if (id == TC_KB_US && b == '\\') {
                w = 1.5f;
            }
            if (b == (uint32_t)NONE) {
                b = 0;
            }
            if (s == (uint32_t)NONE) {
                s = 0;
            }
            n = add_key(keys, n, x, y, w, TC_KEY_CHAR, finger_for(b != 0 ? b : s, x < 7.0f), NULL);
            k = &keys[n - 1];
            k->base = b;
            k->shift = s;
            k->home = (b == 'f' || b == 'j');
            if (b >= 'a' && b <= 'z') {
                set_label(k->label, sizeof(k->label), s); /* 英字は大文字で表示 */
            } else {
                set_label(k->label, sizeof(k->label), b);
                set_label(k->shift_label, sizeof(k->shift_label), s);
            }
            /* JIS の ¥ キー・ろキーの表示 */
            if (id == TC_KB_JIS && b == '\\') {
                strcpy(k->label, "\xC2\xA5");      /* ¥ */
            }
            if (id == TC_KB_JIS && b == 0 && s == '_') {
                strcpy(k->label, "\\");
            }
            x += w;
        }
        if (d->tail_label != NULL) {
            n = add_key(keys, n, x, y, d->tail_w, d->tail_role, TC_FINGER_R_PINKY, d->tail_label);
            x += d->tail_w;
        }
        if (x > width) {
            width = x;
        }
    }
    /* スペースキー */
    n = add_key(keys, n, (id == TC_KB_JIS) ? 4.5f : 3.75f, 4.0f, (id == TC_KB_JIS) ? 5.0f : 6.25f,
                TC_KEY_SPACE, TC_FINGER_THUMB, "");
    keys[n - 1].base = ' ';

    g_kb[id].name = name;
    g_kb[id].keys = keys;
    g_kb[id].count = n;
    g_kb[id].width = width;
    g_kb[id].height = 5.0f;
}

static void build(void)
{
    if (!g_built) {
        build_one(TC_KB_JIS, JIS_ROWS, "JIS");
        build_one(TC_KB_US, US_ROWS, "US");
        g_built = 1;
    }
}

const tc_keyboard *tc_keyboard_get(tc_kb_layout id)
{
    if ((int)id < 0 || id >= TC_KB_COUNT) {
        return NULL;
    }
    build();
    return &g_kb[id];
}

tc_kb_layout tc_keyboard_from_name(const char *name)
{
    if (name != NULL && strcmp(name, "us") == 0) {
        return TC_KB_US;
    }
    return TC_KB_JIS;
}

const char *tc_keyboard_setting_name(tc_kb_layout id)
{
    return (id == TC_KB_US) ? "us" : "jis";
}

int tc_keyboard_lookup(const tc_keyboard *kb, uint32_t cp, size_t *key, int *shift)
{
    size_t i;

    if (kb == NULL || cp == 0) {
        return 0;
    }
    if (cp == 0xA5) {
        /* ¥ は JIS の ¥ キー。US 配列には ¥ キーがない */
        if (kb != &g_kb[TC_KB_JIS]) {
            return 0;
        }
        cp = '\\';
    }
    for (i = 0; i < kb->count; i++) {
        const tc_key *k = &kb->keys[i];
        if (k->role != TC_KEY_CHAR && k->role != TC_KEY_SPACE) {
            continue;
        }
        if (k->base == cp || k->shift == cp) {
            if (key != NULL) {
                *key = i;
            }
            if (shift != NULL) {
                *shift = (k->base != cp);
            }
            return 1;
        }
    }
    return 0;
}

size_t tc_keyboard_shift_key(const tc_keyboard *kb, tc_finger finger)
{
    tc_key_role want;
    size_t i;

    if (kb == NULL) {
        return (size_t)-1;
    }
    /* 左手で打つ文字は右の Shift、右手（と親指）は左の Shift */
    want = (finger <= TC_FINGER_L_INDEX) ? TC_KEY_SHIFT_R : TC_KEY_SHIFT_L;
    for (i = 0; i < kb->count; i++) {
        if (kb->keys[i].role == want) {
            return i;
        }
    }
    return (size_t)-1;
}

const char *tc_finger_name(tc_finger finger)
{
    /* 表示言語に合わせる（tc_lang.c の表） */
    static const tc_str_id names[TC_FINGER_COUNT] = {
        TS_FINGER_L_PINKY, TS_FINGER_L_RING, TS_FINGER_L_MIDDLE, TS_FINGER_L_INDEX, TS_FINGER_THUMB,
        TS_FINGER_R_INDEX, TS_FINGER_R_MIDDLE, TS_FINGER_R_RING, TS_FINGER_R_PINKY
    };
    if ((int)finger < 0 || finger >= TC_FINGER_COUNT) {
        return "";
    }
    return tc_str(names[finger]);
}
