/*
 * tc_history_internal.h - 共通コア内部だけで使う履歴の定義
 * （アプリ側からは使わない）
 */
#ifndef TC_HISTORY_INTERNAL_H
#define TC_HISTORY_INTERNAL_H

#include "tc_history.h"
#include "sqlite3.h"

struct tc_history {
    sqlite3 *db;
};

#endif /* TC_HISTORY_INTERNAL_H */
