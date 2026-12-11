/*
 * tc_version.h - アプリの版（すべての版で共通）
 *
 * Mac 版の Info.plist は Makefile がここから版を書き込む。
 * Windows 版はリソース（platform/windows/TypingApp.rc）がこのファイルを読む。
 */
#ifndef TC_VERSION_H
#define TC_VERSION_H

#define TC_APP_VERSION "1.1.0"

/* 「KeyStep について」に表示する作者とサイト（UTF-8） */
#define TC_APP_NAME    "KeyStep"
#define TC_APP_AUTHOR  "watermark_hd"
#define TC_APP_URL     "https://oldmac.policy-log.jp/"

/* Windows の版の情報用（TC_APP_VERSION と同じ値にする） */
#define TC_VER_MAJOR 1
#define TC_VER_MINOR 1
#define TC_VER_PATCH 0

#endif
