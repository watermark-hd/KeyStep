/*
 * TCStrings.h - 日本語文字列と表示言語の扱い
 *
 * Tiger の GCC 4.0 は @"..." に ASCII 以外の文字を書くと正しく扱えない（文字化けする）。
 * 日本語は UTF-8 の C 文字列から実行時に NSString を作る。
 */
#ifndef TC_STRINGS_H
#define TC_STRINGS_H

#import <Foundation/Foundation.h>

#define TCS(utf8) [NSString stringWithUTF8String:(utf8)]

/*
 * 画面の文字列は共通コアの表（tc_lang.h）から取り出す。
 *   TCL(ID)            表の文字列をそのまま NSString にする
 *   TCSF(ID, 引数...)  表の書式（printf 形式）に引数を当てはめて NSString にする。
 *                      文字列の引数は %s なので、NSString は [s UTF8String] で渡す（%@ は使えない）
 */
#include "tc_lang.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#define TCL(id) TCS(tc_str(id))

static inline NSString *TCSF(int id, ...)
{
    char small[512];
    char *buf = small;
    const char *fmt = tc_str((tc_str_id)id);
    NSString *s;
    va_list ap;
    int n;

    va_start(ap, id);
    n = vsnprintf(small, sizeof(small), fmt, ap);
    va_end(ap);
    if (n < 0) {
        return @"";
    }
    if ((size_t)n >= sizeof(small)) {
        /* 長いときは必要な大きさを取り直して作り直す */
        buf = (char *)malloc((size_t)n + 1);
        if (buf == NULL) {
            return @"";
        }
        va_start(ap, id);
        vsnprintf(buf, (size_t)n + 1, fmt, ap);
        va_end(ap);
    }
    s = TCS(buf);
    if (buf != small) {
        free(buf);
    }
    return (s != nil) ? s : @"";
}

/* 10.4 SDK には NSInteger / NSUInteger がない（10.5 で追加） */
#ifndef NSINTEGER_DEFINED
typedef int NSInteger;
typedef unsigned int NSUInteger;
#define NSINTEGER_DEFINED 1
#endif

/* 10.4 SDK には CGFloat がない（10.5 で追加。64bit では double） */
#ifndef CGFLOAT_DEFINED
typedef float CGFloat;
#define CGFLOAT_DEFINED 1
#endif

#endif /* TC_STRINGS_H */
