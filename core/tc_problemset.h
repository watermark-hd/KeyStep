/*
 * tc_problemset.h - 問題TXTの読み込み
 *
 * 形式: UTF-8・1行1問。行は「問題文」または「問題文<TAB>説明」。
 *   説明は問題の意味（例: コマンドが何をするか）で、入力の対象ではない。
 *   問題IDは問題文だけから計算するため、説明を書き直しても履歴は引き継がれる。
 * 以下は許容して読み込む。
 *   - 先頭の BOM（除去する）
 *   - CRLF 改行（行末の CR を除去する）
 *   - 空行（読み飛ばす）
 * 行頭の「#」などはコメントとして扱わない（C言語の #include 等があるため）。
 */
#ifndef TC_PROBLEMSET_H
#define TC_PROBLEMSET_H

#include "tc_common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char     *utf8;   /* 問題文（表示用、NUL終端の UTF-8） */
    uint32_t *text;   /* 問題文のコードポイント列（判定用） */
    size_t    len;    /* text の要素数 */
    uint64_t  id;     /* 問題ID: 問題文 UTF-8 の FNV-1a 64bit ハッシュ */
    unsigned  line;   /* 元ファイルの行番号（1始まり） */
    char     *note;   /* 説明（UTF-8、なければ NULL） */
} tc_problem;

typedef struct {
    tc_problem *items;
    size_t      count;
    uint64_t    version;  /* 問題セットの版: ファイル全体の FNV-1a 64bit ハッシュ */
} tc_problemset;

/* メモリ上の UTF-8 テキストから読み込む（Web版などファイルを直接開けない環境用） */
tc_status tc_problemset_load_buffer(tc_problemset *ps, const char *data, size_t len);

/* ファイルから読み込む */
tc_status tc_problemset_load_file(tc_problemset *ps, const char *path);

/* 読み込んだ内容を解放する（ps 自体は解放しない） */
void tc_problemset_free(tc_problemset *ps);

/*
 * 問題IDを計算する。バイト列だけから計算するため、
 * CPU のバイト順（PowerPC/Intel）に関係なく同じ値になる。
 */
uint64_t tc_problem_id(const char *utf8, size_t len);

/* 問題IDを16桁の16進文字列にする（out は17バイト以上） */
void tc_problem_id_hex(uint64_t id, char *out);

/*
 * 問題TXTの末尾に1問追加する（自分で問題を足す機能）。path は UTF-8。
 *   problem  問題文（UTF-8）。空、タブ・改行を含む、不正な UTF-8 なら TC_ERR_ARG
 *   note     説明（NULL または空なら説明なし）。改行・タブを含むと TC_ERR_ARG
 * ファイルがなければ BOM 付き UTF-8 で作る（古いテキストエディタでも UTF-8 と判別されるように）。
 * 最終行に改行がなければ補ってから追加する。
 */
tc_status tc_problemset_append(const char *path, const char *problem, const char *note);

/*
 * 問題TXTをまとめて取り込む（別のファイルからの一括登録）。path は取り込み先（UTF-8）。
 * data は取り込む内容（UTF-8。文字コードの変換は呼び出し側で行う）。
 *   - 行の形式は問題TXTと同じ（BOM・CRLF・空行は許容）
 *   - 問題文と説明の前後の空白（全角スペースを含む）は取り除く
 *   - 3つ目以降の列（2つ目のタブより後ろ）は説明の一部として、タブを空白にする
 *   - 取り込み先にすでにある問題、同じ内容の2つ目以降、不正な文字を含む行は飛ばす
 * path がなければ BOM 付き UTF-8 で作る。追加した数・飛ばした数を返す。
 * 1問も追加しなかったときは TC_ERR_EMPTY（ファイルは作らない）。
 */
tc_status tc_problemset_import(const char *path, const char *data, size_t len,
                               size_t *added, size_t *skipped);

#ifdef __cplusplus
}
#endif

#endif /* TC_PROBLEMSET_H */
