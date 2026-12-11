/*
 * TCStrings.h - 日本語文字列の扱い
 *
 * Tiger の GCC 4.0 は @"..." に ASCII 以外の文字を書くと正しく扱えない（文字化けする）。
 * 日本語は UTF-8 の C 文字列から実行時に NSString を作る。
 */
#ifndef TC_STRINGS_H
#define TC_STRINGS_H

#import <Foundation/Foundation.h>

#define TCS(utf8) [NSString stringWithUTF8String:(utf8)]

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
