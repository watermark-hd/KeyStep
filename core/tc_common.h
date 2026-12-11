/*
 * tc_common.h - 共通コアの共通定義
 *
 * 対応コンパイラ: Apple GCC 4.0.1 (Tiger) / GCC 14 / clang / MinGW / Emscripten
 * C99 の範囲に限定し、OS 固有の API には依存しない。
 */
#ifndef TC_COMMON_H
#define TC_COMMON_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 処理結果 */
typedef enum {
    TC_OK = 0,
    TC_ERR_ARG,      /* 引数が不正 */
    TC_ERR_NOMEM,    /* メモリ不足 */
    TC_ERR_IO,       /* ファイルの読み込みに失敗 */
    TC_ERR_EMPTY,    /* データが空（問題が1件もない・1文字も入力していない） */
    TC_ERR_STATE,    /* 現在の状態では実行できない（問題未設定・完了済み・時間切れ等） */
    TC_ERR_DB,       /* 履歴データベースの読み書きに失敗 */
    TC_ERR_VERSION   /* 履歴データベースがこのアプリより新しい版で作られている */
} tc_status;

/* エラー内容を今の表示言語で返す（UI表示用、UTF-8。tc_lang.h を参照） */
const char *tc_status_message(tc_status st);

#ifdef __cplusplus
}
#endif

#endif /* TC_COMMON_H */
