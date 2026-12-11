/*
 * tc_problemset.c - 問題TXTの読み込み
 */
#include "tc_problemset.h"
#include "tc_utf8.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint64_t tc_problem_id(const char *utf8, size_t len)
{
    /* FNV-1a 64bit */
    const unsigned char *p = (const unsigned char *)utf8;
    uint64_t h = 0xcbf29ce484222325ULL;
    size_t i;

    for (i = 0; i < len; i++) {
        h ^= (uint64_t)p[i];
        h *= 0x100000001b3ULL;
    }
    return h;
}

void tc_problem_id_hex(uint64_t id, char *out)
{
    static const char digits[] = "0123456789abcdef";
    int i;

    /* printf の %llx は古い Windows の C ランタイムで動かないため自前で変換する */
    for (i = 15; i >= 0; i--) {
        out[i] = digits[id & 0xF];
        id >>= 4;
    }
    out[16] = '\0';
}

void tc_problemset_free(tc_problemset *ps)
{
    size_t i;

    if (ps == NULL) {
        return;
    }
    for (i = 0; i < ps->count; i++) {
        free(ps->items[i].utf8);
        free(ps->items[i].text);
        free(ps->items[i].note);
    }
    free(ps->items);
    ps->items = NULL;
    ps->count = 0;
}

/* 1行分を問題として追加する */
static tc_status add_problem(tc_problemset *ps, size_t *cap,
                             const char *line, size_t len, unsigned lineno)
{
    tc_problem *pr;
    const char *note = NULL;
    size_t n, i, note_len = 0;

    /* 「問題文<TAB>説明」に分ける */
    for (i = 0; i < len; i++) {
        if (line[i] == '\t') {
            note = line + i + 1;
            note_len = len - i - 1;
            len = i;
            break;
        }
    }
    if (len == 0) {
        return TC_OK; /* 問題文がない行は読み飛ばす */
    }

    if (ps->count == *cap) {
        size_t new_cap = (*cap == 0) ? 64 : *cap * 2;
        tc_problem *items = (tc_problem *)realloc(ps->items, new_cap * sizeof(tc_problem));
        if (items == NULL) {
            return TC_ERR_NOMEM;
        }
        ps->items = items;
        *cap = new_cap;
    }
    pr = &ps->items[ps->count];

    pr->utf8 = (char *)malloc(len + 1);
    if (pr->utf8 == NULL) {
        return TC_ERR_NOMEM;
    }
    memcpy(pr->utf8, line, len);
    pr->utf8[len] = '\0';

    n = tc_utf8_decode(line, len, NULL, 0);
    pr->text = (uint32_t *)malloc(n * sizeof(uint32_t));
    if (pr->text == NULL) {
        free(pr->utf8);
        return TC_ERR_NOMEM;
    }
    tc_utf8_decode(line, len, pr->text, n);
    pr->len = n;
    pr->id = tc_problem_id(line, len);
    pr->line = lineno;
    pr->note = NULL;
    if (note != NULL && note_len > 0) {
        pr->note = (char *)malloc(note_len + 1);
        if (pr->note == NULL) {
            free(pr->utf8);
            free(pr->text);
            return TC_ERR_NOMEM;
        }
        memcpy(pr->note, note, note_len);
        pr->note[note_len] = '\0';
    }
    ps->count++;
    return TC_OK;
}

tc_status tc_problemset_load_buffer(tc_problemset *ps, const char *data, size_t len)
{
    size_t cap = 0;
    size_t pos = 0;
    unsigned lineno = 0;

    if (ps == NULL || (data == NULL && len > 0)) {
        return TC_ERR_ARG;
    }
    ps->items = NULL;
    ps->count = 0;
    ps->version = tc_problem_id(data, len);

    /* BOM を除去 */
    if (len >= 3 && (unsigned char)data[0] == 0xEF &&
        (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF) {
        pos = 3;
    }

    while (pos < len) {
        size_t start = pos;
        size_t end;
        tc_status st;

        while (pos < len && data[pos] != '\n') {
            pos++;
        }
        end = pos;
        if (pos < len) {
            pos++; /* LF を飛ばす */
        }
        lineno++;
        if (end > start && data[end - 1] == '\r') {
            end--;
        }
        if (end == start) {
            continue; /* 空行 */
        }
        st = add_problem(ps, &cap, data + start, end - start, lineno);
        if (st != TC_OK) {
            tc_problemset_free(ps);
            return st;
        }
    }
    return (ps->count == 0) ? TC_ERR_EMPTY : TC_OK;
}

tc_status tc_problemset_load_file(tc_problemset *ps, const char *path)
{
    FILE *fp;
    char *buf = NULL;
    size_t len = 0, cap = 0;
    tc_status st;

    if (ps == NULL || path == NULL) {
        return TC_ERR_ARG;
    }
    ps->items = NULL;
    ps->count = 0;

    fp = tc_fopen(path, "rb");
    if (fp == NULL) {
        return TC_ERR_IO;
    }
    /* ftell は大きなファイルや一部環境で信頼できないため、少しずつ読み込む */
    for (;;) {
        size_t got;
        if (len == cap) {
            size_t new_cap = (cap == 0) ? 65536 : cap * 2;
            char *nb = (char *)realloc(buf, new_cap);
            if (nb == NULL) {
                free(buf);
                fclose(fp);
                return TC_ERR_NOMEM;
            }
            buf = nb;
            cap = new_cap;
        }
        got = fread(buf + len, 1, cap - len, fp);
        len += got;
        if (got == 0) {
            break;
        }
    }
    if (ferror(fp)) {
        free(buf);
        fclose(fp);
        return TC_ERR_IO;
    }
    fclose(fp);

    st = tc_problemset_load_buffer(ps, buf, len);
    free(buf);
    return st;
}

/* 追加できる文字列か（空でなく、タブ・改行がなく、正しい UTF-8） */
static int valid_field(const char *s, int allow_empty)
{
    size_t len, i, n;
    uint32_t *cps;
    int ok = 1;

    if (s == NULL) {
        return allow_empty;
    }
    len = strlen(s);
    if (len == 0) {
        return allow_empty;
    }
    for (i = 0; i < len; i++) {
        if (s[i] == '\t' || s[i] == '\r' || s[i] == '\n') {
            return 0;
        }
    }
    /* 不正な UTF-8 は U+FFFD に置き換わるので、それで判定する */
    n = tc_utf8_decode(s, len, NULL, 0);
    cps = (uint32_t *)malloc(n * sizeof(uint32_t));
    if (cps == NULL) {
        return 0;
    }
    tc_utf8_decode(s, len, cps, n);
    for (i = 0; i < n; i++) {
        if (cps[i] == TC_REPLACEMENT_CHAR && strstr(s, "\xEF\xBF\xBD") == NULL) {
            ok = 0;
            break;
        }
    }
    free(cps);
    return ok;
}

/*
 * 追加のためにファイルを開く。ファイルがなければ BOM 付きで作り、
 * 最終行に改行がなければ補う。
 */
static FILE *open_for_append(const char *path)
{
    FILE *fp;
    int need_newline = 0, is_new = 0;
    long size = 0;

    /* 既存のファイルの最後の1バイトを調べる */
    fp = tc_fopen(path, "rb");
    if (fp == NULL) {
        is_new = 1;
    } else {
        if (fseek(fp, 0, SEEK_END) == 0) {
            size = ftell(fp);
        }
        if (size > 0 && fseek(fp, -1, SEEK_END) == 0) {
            int c = fgetc(fp);
            need_newline = (c != '\n' && c != EOF);
        }
        is_new = (size <= 0);
        fclose(fp);
    }

    fp = tc_fopen(path, "ab");
    if (fp == NULL) {
        return NULL;
    }
    if (is_new) {
        fputs("\xEF\xBB\xBF", fp);
    }
    if (need_newline) {
        fputc('\n', fp);
    }
    return fp;
}

tc_status tc_problemset_append(const char *path, const char *problem, const char *note)
{
    FILE *fp;

    if (path == NULL || !valid_field(problem, 0) || !valid_field(note, 1)) {
        return TC_ERR_ARG;
    }
    fp = open_for_append(path);
    if (fp == NULL) {
        return TC_ERR_IO;
    }
    fputs(problem, fp);
    if (note != NULL && note[0] != '\0') {
        fputc('\t', fp);
        fputs(note, fp);
    }
    fputc('\n', fp);
    if (fclose(fp) != 0) {
        return TC_ERR_IO;
    }
    return TC_OK;
}

/* ---- まとめて取り込む ---- */

/* 問題IDの集合（重複の確認用。開番地法のハッシュ表） */
typedef struct {
    uint64_t *slots;   /* 0 は空き（ID が 0 になる問題文は事実上ない） */
    size_t    mask;
} id_set;

static int id_set_init(id_set *set, size_t expected)
{
    size_t n = 64;
    while (n < expected * 2) {
        n *= 2;
    }
    set->slots = (uint64_t *)calloc(n, sizeof(uint64_t));
    set->mask = n - 1;
    return set->slots != NULL;
}

/* 追加したら 1、すでにあれば 0 */
static int id_set_add(id_set *set, uint64_t id)
{
    size_t i = (size_t)(id ^ (id >> 32)) & set->mask;
    if (id == 0) {
        id = 1;
    }
    while (set->slots[i] != 0) {
        if (set->slots[i] == id) {
            return 0;
        }
        i = (i + 1) & set->mask;
    }
    set->slots[i] = id;
    return 1;
}

/* 前後の空白（半角スペース・タブ・全角スペース）を除いた範囲 */
static void trim_range(const char *s, size_t *start, size_t *end)
{
    for (;;) {
        if (*start < *end && (s[*start] == ' ' || s[*start] == '\t')) {
            (*start)++;
        } else if (*end - *start >= 3 && memcmp(s + *start, "\xE3\x80\x80", 3) == 0) {
            *start += 3;
        } else {
            break;
        }
    }
    for (;;) {
        if (*end > *start && (s[*end - 1] == ' ' || s[*end - 1] == '\t')) {
            (*end)--;
        } else if (*end - *start >= 3 && memcmp(s + *end - 3, "\xE3\x80\x80", 3) == 0) {
            *end -= 3;
        } else {
            break;
        }
    }
}

tc_status tc_problemset_import(const char *path, const char *data, size_t len,
                               size_t *added, size_t *skipped)
{
    tc_problemset existing;
    id_set set;
    size_t pos = 0, n_added = 0, n_skipped = 0, lines = 0, i;
    FILE *fp = NULL;
    tc_status st = TC_OK;

    if (added != NULL) {
        *added = 0;
    }
    if (skipped != NULL) {
        *skipped = 0;
    }
    if (path == NULL || (data == NULL && len > 0)) {
        return TC_ERR_ARG;
    }
    for (i = 0; i < len; i++) {
        if (data[i] == '\n') {
            lines++;
        }
    }

    /* 取り込み先にすでにある問題は追加しない */
    existing.items = NULL;
    existing.count = 0;
    if (tc_problemset_load_file(&existing, path) != TC_OK) {
        existing.count = 0;
    }
    if (!id_set_init(&set, existing.count + lines + 1)) {
        tc_problemset_free(&existing);
        return TC_ERR_NOMEM;
    }
    for (i = 0; i < existing.count; i++) {
        id_set_add(&set, existing.items[i].id);
    }
    tc_problemset_free(&existing);

    if (len >= 3 && memcmp(data, "\xEF\xBB\xBF", 3) == 0) {
        pos = 3;
    }
    while (pos < len) {
        size_t start = pos, end, tab, ps_, pe, ns, ne;
        char *problem = NULL, *note = NULL;

        while (pos < len && data[pos] != '\n') {
            pos++;
        }
        end = pos;
        if (pos < len) {
            pos++;
        }
        if (end > start && data[end - 1] == '\r') {
            end--;
        }
        /* 「問題文<TAB>説明」に分ける */
        for (tab = start; tab < end && data[tab] != '\t'; tab++) {
        }
        ps_ = start;
        pe = tab;
        trim_range(data, &ps_, &pe);
        if (pe == ps_) {
            continue;   /* 空行・空白だけの行・問題文のない行は数えずに飛ばす */
        }
        ns = (tab < end) ? tab + 1 : end;
        ne = end;
        trim_range(data, &ns, &ne);

        problem = (char *)malloc(pe - ps_ + 1);
        note = (char *)malloc(ne - ns + 1);
        if (problem == NULL || note == NULL) {
            free(problem);
            free(note);
            st = TC_ERR_NOMEM;
            break;
        }
        memcpy(problem, data + ps_, pe - ps_);
        problem[pe - ps_] = '\0';
        memcpy(note, data + ns, ne - ns);
        note[ne - ns] = '\0';
        /* 説明の中のタブ（3つ目以降の列）は空白にする */
        for (i = 0; note[i] != '\0'; i++) {
            if (note[i] == '\t') {
                note[i] = ' ';
            }
        }

        if (!valid_field(problem, 0) || !valid_field(note, 1) ||
            !id_set_add(&set, tc_problem_id(problem, pe - ps_))) {
            n_skipped++;   /* 重複・不正な文字 */
        } else {
            if (fp == NULL) {
                fp = open_for_append(path);
                if (fp == NULL) {
                    free(problem);
                    free(note);
                    st = TC_ERR_IO;
                    break;
                }
            }
            fputs(problem, fp);
            if (note[0] != '\0') {
                fputc('\t', fp);
                fputs(note, fp);
            }
            fputc('\n', fp);
            n_added++;
        }
        free(problem);
        free(note);
    }
    free(set.slots);
    if (fp != NULL && fclose(fp) != 0 && st == TC_OK) {
        st = TC_ERR_IO;
    }
    if (added != NULL) {
        *added = n_added;
    }
    if (skipped != NULL) {
        *skipped = n_skipped;
    }
    if (st == TC_OK && n_added == 0) {
        st = TC_ERR_EMPTY;
    }
    return st;
}
