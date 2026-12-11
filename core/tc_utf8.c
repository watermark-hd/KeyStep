/*
 * tc_utf8.c - UTF-8 とコードポイント列の相互変換
 */
#include "tc_utf8.h"

#ifdef _WIN32
#include <windows.h>
#include <stdlib.h>
#include <wchar.h>
#endif

/* 先頭の1文字を解析し、消費したバイト数（1以上）を返す */
static size_t decode_one(const unsigned char *s, size_t len, uint32_t *cp)
{
    unsigned char c = s[0];
    size_t n, i;
    uint32_t v, min;

    if (c < 0x80) {
        *cp = c;
        return 1;
    }
    if ((c & 0xE0) == 0xC0) {
        n = 2; v = c & 0x1F; min = 0x80;
    } else if ((c & 0xF0) == 0xE0) {
        n = 3; v = c & 0x0F; min = 0x800;
    } else if ((c & 0xF8) == 0xF0) {
        n = 4; v = c & 0x07; min = 0x10000;
    } else {
        /* 継続バイトが単独で現れた、または未定義の先頭バイト */
        *cp = TC_REPLACEMENT_CHAR;
        return 1;
    }
    if (n > len) {
        *cp = TC_REPLACEMENT_CHAR;
        return 1;
    }
    for (i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            *cp = TC_REPLACEMENT_CHAR;
            return 1;
        }
        v = (v << 6) | (uint32_t)(s[i] & 0x3F);
    }
    /* 冗長表現・範囲外・サロゲートは不正とする */
    if (v < min || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) {
        *cp = TC_REPLACEMENT_CHAR;
        return n;
    }
    *cp = v;
    return n;
}

size_t tc_utf8_decode(const char *s, size_t len, uint32_t *out, size_t out_cap)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t count = 0;

    if (s == NULL) {
        return 0;
    }
    while (len > 0) {
        uint32_t cp;
        size_t used = decode_one(p, len, &cp);
        if (out != NULL && count < out_cap) {
            out[count] = cp;
        }
        count++;
        p += used;
        len -= used;
    }
    return count;
}

size_t tc_utf8_encode(uint32_t cp, char *buf)
{
    unsigned char *b = (unsigned char *)buf;

    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        cp = TC_REPLACEMENT_CHAR;
    }
    if (cp < 0x80) {
        b[0] = (unsigned char)cp;
        return 1;
    }
    if (cp < 0x800) {
        b[0] = (unsigned char)(0xC0 | (cp >> 6));
        b[1] = (unsigned char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        b[0] = (unsigned char)(0xE0 | (cp >> 12));
        b[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
        b[2] = (unsigned char)(0x80 | (cp & 0x3F));
        return 3;
    }
    b[0] = (unsigned char)(0xF0 | (cp >> 18));
    b[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F));
    b[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
    b[3] = (unsigned char)(0x80 | (cp & 0x3F));
    return 4;
}

#ifdef _WIN32
/* UTF-8 を UTF-16 に変換する（呼び出し側で free する。失敗なら NULL） */
static wchar_t *to_wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) {
        return NULL;
    }
    w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (w == NULL) {
        return NULL;
    }
    if (MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) <= 0) {
        free(w);
        return NULL;
    }
    return w;
}
#endif

FILE *tc_fopen(const char *path, const char *mode)
{
#ifdef _WIN32
    wchar_t *wpath = to_wide(path);
    wchar_t *wmode = to_wide(mode);
    FILE *fp = NULL;
    if (wpath != NULL && wmode != NULL) {
        fp = _wfopen(wpath, wmode);
    }
    free(wpath);
    free(wmode);
    return fp;
#else
    return fopen(path, mode);
#endif
}

int tc_remove(const char *path)
{
#ifdef _WIN32
    wchar_t *wpath = to_wide(path);
    int r = -1;
    if (wpath != NULL) {
        r = _wremove(wpath);
    }
    free(wpath);
    return r;
#else
    return remove(path);
#endif
}
