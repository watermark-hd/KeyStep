/*
 * tc_utf8.h - UTF-8 とコードポイント列の相互変換
 */
#ifndef TC_UTF8_H
#define TC_UTF8_H

#include "tc_common.h"

#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 不正なバイト列を置き換える文字 */
#define TC_REPLACEMENT_CHAR 0xFFFDu

/*
 * UTF-8 文字列 s（len バイト）をコードポイント列に変換し out に書き込む。
 * 不正なバイト列は U+FFFD に置き換える。
 * 戻り値は変換後の要素数（out_cap を超える分は書き込まない）。
 * out に NULL を渡すと、必要な要素数だけを数えて返す。
 */
size_t tc_utf8_decode(const char *s, size_t len, uint32_t *out, size_t out_cap);

/*
 * コードポイント cp を UTF-8 で buf に書き込む（buf は4バイト以上）。
 * 戻り値は書き込んだバイト数（1〜4）。範囲外の値は U+FFFD として書き込む。
 */
size_t tc_utf8_encode(uint32_t cp, char *buf);

/*
 * UTF-8 のパスでファイルを開く（mode は fopen と同じ）。
 * Windows の fopen は UTF-8 のパスを扱えないため、内部で UTF-16 に変換して _wfopen を使う。
 */
FILE *tc_fopen(const char *path, const char *mode);

/* UTF-8 のパスのファイルを削除する（成功なら 0） */
int tc_remove(const char *path);

#ifdef __cplusplus
}
#endif

#endif /* TC_UTF8_H */
