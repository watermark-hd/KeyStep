/*
 * TCWeakController.m - 苦手分析ウィンドウ
 *
 * 集計は共通コア（tc_weak_*）で行い、ここでは表示だけを扱う。
 */
#import "TCWeakController.h"
#import "TCKeyboardView.h"
#import "TCStrings.h"

#include <stdlib.h>
#include <string.h>
#include "tc_utf8.h"

#include <time.h>

/* 期間ポップアップの並び */
static const int TCPeriodDays[3] = { 14, 30, 0 };

static NSString *TCCharName(uint32_t cp)
{
    char buf[8];
    size_t n;
    if (cp == ' ') {
        return TCS("スペース");
    }
    if (cp == 0x3000) {
        return TCS("全角スペース");
    }
    n = tc_utf8_encode(cp, buf);
    buf[n] = '\0';
    return [NSString stringWithUTF8String:buf];
}

static NSString *TCRateText(int64_t attempts, int64_t misses)
{
    if (attempts <= 0) {
        return @"-";
    }
    return [NSString stringWithFormat:@"%.1f%%", tc_weak_rate(attempts, misses)];
}

static NSTextField *TCLabel(NSRect frame, NSString *text)
{
    NSTextField *f = [[[NSTextField alloc] initWithFrame:frame] autorelease];
    [f setStringValue:text];
    [f setEditable:NO];
    [f setBezeled:NO];
    [f setDrawsBackground:NO];
    return f;
}

static NSTableColumn *TCColumn(NSString *ident, NSString *title, float width, BOOL right)
{
    NSTableColumn *c = [[[NSTableColumn alloc] initWithIdentifier:ident] autorelease];
    [[c headerCell] setStringValue:title];
    [c setWidth:width];
    [c setEditable:NO];
    if (right) {
        [[c dataCell] setAlignment:NSRightTextAlignment];
    }
    return c;
}

/* 苦手な文字の並び順: データが十分な文字を誤入力率の高い順、その後にデータ不足の文字 */
static const tc_weak_char *g_sort_chars;

static int TCCompareChars(const void *a, const void *b)
{
    const tc_weak_char *x = &g_sort_chars[*(const size_t *)a];
    const tc_weak_char *y = &g_sort_chars[*(const size_t *)b];
    int xd = (x->attempts >= TC_WEAK_MIN_ATTEMPTS), yd = (y->attempts >= TC_WEAK_MIN_ATTEMPTS);
    double xr, yr;

    if (xd != yd) {
        return yd - xd;
    }
    if (!xd) {
        return (x->attempts > y->attempts) ? -1 : (x->attempts < y->attempts);
    }
    xr = tc_weak_rate(x->attempts, x->misses);
    yr = tc_weak_rate(y->attempts, y->misses);
    if (xr != yr) {
        return (xr > yr) ? -1 : 1;
    }
    if (x->misses != y->misses) {
        return (x->misses > y->misses) ? -1 : 1;
    }
    return (x->cp < y->cp) ? -1 : (x->cp > y->cp);
}

@interface TCWeakController (Private)
- (void)buildWindowWithNames:(NSArray *)names;
- (void)reloadData;
- (void)updateHeatmap;
- (void)optionChanged:(id)sender;
@end

@implementation TCWeakController

- (id)initWithHistory:(tc_history *)h setIds:(NSArray *)ids names:(NSArray *)names
{
    self = [super init];
    if (self != nil) {
        history = h;
        setIds = [ids retain];
        days = 30;
        [self buildWindowWithNames:names];
    }
    return self;
}

- (void)dealloc
{
    [charTable setDataSource:nil];
    [problemTable setDataSource:nil];
    tc_weak_report_free(&report);
    free(charOrder);
    [setIds release];
    [window release];
    [super dealloc];
}

- (void)buildWindowWithNames:(NSArray *)names
{
    NSView *content;
    NSScrollView *scroll;
    NSTextField *note;

    window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 860, 660)
                                         styleMask:(NSTitledWindowMask | NSClosableWindowMask |
                                                    NSMiniaturizableWindowMask)
                                           backing:NSBackingStoreBuffered
                                             defer:YES];
    [window setTitle:TCS("苦手分析")];
    [window setReleasedWhenClosed:NO];
    content = [window contentView];

    /* 条件 */
    [content addSubview:TCLabel(NSMakeRect(20, 626, 64, 20), TCS("ジャンル"))];
    setPopup = [[[NSPopUpButton alloc] initWithFrame:NSMakeRect(84, 620, 260, 26) pullsDown:NO] autorelease];
    [setPopup addItemWithTitle:TCS("すべてのジャンル")];
    [setPopup addItemsWithTitles:names];
    [setPopup setTarget:self];
    [setPopup setAction:@selector(optionChanged:)];
    [content addSubview:setPopup];

    [content addSubview:TCLabel(NSMakeRect(360, 626, 40, 20), TCS("期間"))];
    periodPopup = [[[NSPopUpButton alloc] initWithFrame:NSMakeRect(400, 620, 150, 26) pullsDown:NO] autorelease];
    [periodPopup addItemsWithTitles:[NSArray arrayWithObjects:
        TCS("直近14日"), TCS("直近30日"), TCS("すべての期間"), nil]];
    [periodPopup selectItemAtIndex:1];
    [periodPopup setTarget:self];
    [periodPopup setAction:@selector(optionChanged:)];
    [content addSubview:periodPopup];

    layoutField = TCLabel(NSMakeRect(566, 626, 280, 20), @"");
    [layoutField setFont:[NSFont systemFontOfSize:11]];
    [layoutField setTextColor:[NSColor disabledControlTextColor]];
    [content addSubview:layoutField];

    /* ヒートマップと概要 */
    keyboardView = [[[TCKeyboardView alloc] initWithFrame:NSMakeRect(20, 380, 580, 232)] autorelease];
    [content addSubview:keyboardView];

    summaryField = TCLabel(NSMakeRect(616, 380, 228, 232), @"");
    [[summaryField cell] setWraps:YES];
    [summaryField setFont:[NSFont systemFontOfSize:12]];
    [content addSubview:summaryField];

    /* 苦手な文字 */
    [content addSubview:TCLabel(NSMakeRect(20, 350, 400, 20), TCS("苦手な文字・記号（誤入力率の高い順）"))];
    scroll = [[[NSScrollView alloc] initWithFrame:NSMakeRect(20, 56, 400, 290)] autorelease];
    [scroll setBorderType:NSBezelBorder];
    [scroll setHasVerticalScroller:YES];
    charTable = [[[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, 384, 290)] autorelease];
    [charTable addTableColumn:TCColumn(@"char", TCS("文字"), 64, NO)];
    [charTable addTableColumn:TCColumn(@"rate", TCS("誤入力率"), 62, YES)];
    [charTable addTableColumn:TCColumn(@"attempts", TCS("試行"), 46, YES)];
    [charTable addTableColumn:TCColumn(@"confused", TCS("よくある誤り"), 82, NO)];
    [charTable addTableColumn:TCColumn(@"prev", TCS("前の期間"), 110, NO)];
    [charTable setUsesAlternatingRowBackgroundColors:YES];
    [charTable setAllowsColumnReordering:NO];
    [charTable setDataSource:(id)self];
    [scroll setDocumentView:charTable];
    [content addSubview:scroll];
    [charTable setColumnAutoresizingStyle:NSTableViewUniformColumnAutoresizingStyle];
    [charTable sizeToFit];

    /* 苦手な問題 */
    [content addSubview:TCLabel(NSMakeRect(440, 350, 400, 20), TCS("苦手な問題・単語"))];
    scroll = [[[NSScrollView alloc] initWithFrame:NSMakeRect(440, 56, 400, 290)] autorelease];
    [scroll setBorderType:NSBezelBorder];
    [scroll setHasVerticalScroller:YES];
    problemTable = [[[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, 384, 290)] autorelease];
    [problemTable addTableColumn:TCColumn(@"text", TCS("問題文"), 220, NO)];
    [problemTable addTableColumn:TCColumn(@"rate", TCS("誤入力率"), 62, YES)];
    [problemTable addTableColumn:TCColumn(@"attempts", TCS("試行"), 46, YES)];
    [problemTable addTableColumn:TCColumn(@"shown", TCS("出題"), 40, YES)];
    [problemTable setUsesAlternatingRowBackgroundColors:YES];
    [problemTable setAllowsColumnReordering:NO];
    [problemTable setDataSource:(id)self];
    [scroll setDocumentView:problemTable];
    [content addSubview:scroll];
    [problemTable setColumnAutoresizingStyle:NSTableViewUniformColumnAutoresizingStyle];
    [problemTable sizeToFit];

    note = TCLabel(NSMakeRect(20, 10, 820, 36),
        [NSString stringWithFormat:TCS("誤入力率 = 誤入力 ÷ 試行。試行が %d 回未満は「不足」（データ不足）として苦手と判定しません。「よくある誤り」は代わりに入力した文字です。"
                                       "「誤入力も残す」で誤りが残っている間の入力は数えません。"
                                       "「苦手克服」で練習すると、苦手な文字を含む問題が多めに出ます。"),
         TC_WEAK_MIN_ATTEMPTS]);
    [[note cell] setWraps:YES];
    [note setFont:[NSFont systemFontOfSize:11]];
    [note setTextColor:[NSColor disabledControlTextColor]];
    [content addSubview:note];
}

- (void)showWindowForSet:(NSString *)setId
{
    if (![window isVisible]) {
        NSUInteger i = (setId != nil) ? [setIds indexOfObject:setId] : NSNotFound;
        [setPopup selectItemAtIndex:(i == NSNotFound) ? 0 : (NSInteger)(i + 1)];
        [window center];
    }
    [self reloadData];
    [window makeKeyAndOrderFront:nil];
}

- (void)setSetIds:(NSArray *)ids names:(NSArray *)names
{
    NSInteger si = [setPopup indexOfSelectedItem];
    NSString *keep = (si > 0 && (NSUInteger)si <= [setIds count]) ? [setIds objectAtIndex:(NSUInteger)(si - 1)] : nil;
    NSUInteger idx;

    [keep retain];
    [setIds release];
    setIds = [ids retain];
    [setPopup removeAllItems];
    [setPopup addItemWithTitle:TCS("すべてのジャンル")];
    [setPopup addItemsWithTitles:names];
    idx = (keep != nil) ? [setIds indexOfObject:keep] : NSNotFound;
    [setPopup selectItemAtIndex:(idx == NSNotFound) ? 0 : (NSInteger)(idx + 1)];
    [keep release];
    [self reloadIfVisible];
}

- (void)reloadIfVisible
{
    if ([window isVisible]) {
        [self reloadData];
    }
}

- (void)setKeyboard:(const tc_keyboard *)kb
{
    [keyboardView setKeyboard:kb];
    [layoutField setStringValue:[NSString stringWithFormat:TCS("キーボード：%s 配列（「練習」メニューで変更）"), kb->name]];
    if ([window isVisible]) {
        [self updateHeatmap];
    }
}

- (void)optionChanged:(id)sender
{
    [self reloadData];
}

/* 文字の集計をキーごとにまとめてヒートマップにする（文字と物理キーの対応は配列で変わる） */
- (void)updateHeatmap
{
    const tc_keyboard *kb = [keyboardView keyboard];
    int64_t *att, *mis;
    unsigned char *lv;
    NSMutableArray *texts;
    size_t i;

    if (kb == NULL) {
        return;
    }
    att = (int64_t *)calloc(kb->count, sizeof(int64_t));
    mis = (int64_t *)calloc(kb->count, sizeof(int64_t));
    lv = (unsigned char *)calloc(kb->count, 1);
    if (att == NULL || mis == NULL || lv == NULL) {
        free(att);
        free(mis);
        free(lv);
        return;
    }
    for (i = 0; i < report.char_count; i++) {
        size_t key;
        int shift;
        if (tc_keyboard_lookup(kb, report.chars[i].cp, &key, &shift)) {
            att[key] += report.chars[i].attempts;
            mis[key] += report.chars[i].misses;
        }
    }
    texts = [NSMutableArray arrayWithCapacity:kb->count];
    for (i = 0; i < kb->count; i++) {
        lv[i] = (unsigned char)tc_weak_level_of(att[i], mis[i]);
        if (att[i] >= TC_WEAK_MIN_ATTEMPTS) {
            [texts addObject:[NSString stringWithFormat:@"%.0f%%", tc_weak_rate(att[i], mis[i])]];
        } else {
            [texts addObject:[NSNull null]];
        }
    }
    [keyboardView showLevels:lv texts:texts legend:YES];
    [keyboardView setCaption:TCS("キーごとの誤入力率")];
    free(att);
    free(mis);
    free(lv);
}

- (void)reloadData
{
    NSInteger si = [setPopup indexOfSelectedItem];
    const char *setId = NULL;
    NSMutableString *s;
    int64_t prevAtt = 0, prevMis = 0;
    size_t i;
    tc_status st;

    tc_weak_report_free(&report);
    free(charOrder);
    charOrder = NULL;
    charRows = 0;
    days = TCPeriodDays[[periodPopup indexOfSelectedItem] < 0 ? 1 : [periodPopup indexOfSelectedItem]];

    if (history == NULL) {
        [summaryField setStringValue:TCS("履歴を開けなかったため分析できません。")];
        [charTable reloadData];
        [problemTable reloadData];
        return;
    }
    if (si > 0 && (NSUInteger)si <= [setIds count]) {
        setId = [[setIds objectAtIndex:(NSUInteger)(si - 1)] UTF8String];
    }
    st = tc_weak_analyze(history, setId, days, (int64_t)time(NULL), &report);
    if (st != TC_OK) {
        [summaryField setStringValue:[NSString stringWithFormat:TCS("分析できませんでした（%@）。"),
                                      TCS(tc_status_message(st))]];
    }

    /* 表示する文字の並び（今の期間に試行がある文字だけ） */
    if (report.char_count > 0) {
        charOrder = (size_t *)malloc(report.char_count * sizeof(size_t));
    }
    for (i = 0; charOrder != NULL && i < report.char_count; i++) {
        prevAtt += report.chars[i].prev_attempts;
        prevMis += report.chars[i].prev_misses;
        if (report.chars[i].attempts > 0) {
            charOrder[charRows++] = i;
        }
    }
    if (charRows > 1) {
        g_sort_chars = report.chars;
        qsort(charOrder, charRows, sizeof(size_t), TCCompareChars);
    }

    /* 概要 */
    if (st == TC_OK) {
        static const char *const kindNames[TC_ERR_KIND_COUNT] = {
            "大文字・小文字の違い", "全角・半角の違い", "欠落（次の文字を先に入力）",
            "余分（直前の文字を重ねて入力）", "その他の打ち間違い"
        };
        int k;
        s = [NSMutableString string];
        [s appendFormat:TCS("練習 %d 回　試行 %lld 回\n"), (int)report.sessions, (long long)report.attempts];
        if (report.attempts > 0) {
            [s appendFormat:TCS("誤入力率 %@（%lld 回）\n"), TCRateText(report.attempts, report.misses),
             (long long)report.misses];
        }
        if (days > 0 && prevAtt > 0 && report.attempts > 0) {
            double d = tc_weak_rate(report.attempts, report.misses) - tc_weak_rate(prevAtt, prevMis);
            [s appendFormat:TCS("前の %d 日間 %@ → %@\n"), days, TCRateText(prevAtt, prevMis),
             (d < -0.05) ? TCS("改善しています") : (d > 0.05) ? TCS("増えています") : TCS("横ばい")];
        }
        if (report.misses > 0) {
            [s appendString:TCS("\n誤入力の傾向\n")];
            for (k = 0; k < TC_ERR_KIND_COUNT; k++) {
                if (report.error_kinds[k] > 0) {
                    [s appendFormat:TCS("・%@　%lld 回（%.0f%%）\n"), TCS(kindNames[k]),
                     (long long)report.error_kinds[k],
                     100.0 * (double)report.error_kinds[k] / (double)report.misses];
                }
            }
        } else if (report.attempts == 0) {
            [s appendString:TCS("\nこの条件の記録がまだありません。練習すると、ここに苦手な文字が表示されます。")];
        }
        [summaryField setStringValue:s];
    }

    [self updateHeatmap];
    [charTable reloadData];
    [problemTable reloadData];
}

/* ---- NSTableView のデータソース ---- */

- (NSInteger)numberOfRowsInTableView:(NSTableView *)tv
{
    if (tv == charTable) {
        return (NSInteger)charRows;
    }
    return (NSInteger)report.problem_count;
}

- (id)tableView:(NSTableView *)tv objectValueForTableColumn:(NSTableColumn *)col row:(NSInteger)row
{
    NSString *ident = [col identifier];

    if (row < 0) {
        return @"";
    }
    if (tv == charTable) {
        const tc_weak_char *c;
        if ((size_t)row >= charRows) {
            return @"";
        }
        c = &report.chars[charOrder[row]];
        if ([ident isEqualToString:@"char"]) {
            return TCCharName(c->cp);
        }
        if ([ident isEqualToString:@"rate"]) {
            if (c->attempts < TC_WEAK_MIN_ATTEMPTS) {
                return TCS("不足");
            }
            return TCRateText(c->attempts, c->misses);
        }
        if ([ident isEqualToString:@"attempts"]) {
            return [NSString stringWithFormat:@"%lld", (long long)c->attempts];
        }
        if ([ident isEqualToString:@"confused"]) {
            if (c->confused_with == 0) {
                return @"";
            }
            return [NSString stringWithFormat:TCS("→ %@（%lld）"), TCCharName(c->confused_with),
                    (long long)c->confused_count];
        }
        if ([ident isEqualToString:@"prev"]) {
            double d;
            if (days == 0 || c->prev_attempts < TC_WEAK_MIN_ATTEMPTS || c->attempts < TC_WEAK_MIN_ATTEMPTS) {
                return @"";
            }
            d = tc_weak_rate(c->attempts, c->misses) - tc_weak_rate(c->prev_attempts, c->prev_misses);
            return [NSString stringWithFormat:TCS("%@（%@）"), TCRateText(c->prev_attempts, c->prev_misses),
                    (d < -0.05) ? TCS("改善") : (d > 0.05) ? TCS("悪化") : TCS("同じ")];
        }
        return @"";
    } else {
        const tc_weak_problem *p;
        if ((size_t)row >= report.problem_count) {
            return @"";
        }
        p = &report.problems[row];
        if ([ident isEqualToString:@"text"]) {
            return TCS(p->text);
        }
        if ([ident isEqualToString:@"rate"]) {
            if (p->attempts < TC_WEAK_MIN_ATTEMPTS) {
                return TCS("不足");
            }
            return TCRateText(p->attempts, p->misses);
        }
        if ([ident isEqualToString:@"attempts"]) {
            return [NSString stringWithFormat:@"%lld", (long long)p->attempts];
        }
        if ([ident isEqualToString:@"shown"]) {
            return [NSString stringWithFormat:@"%lld", (long long)p->shown];
        }
        return @"";
    }
}

@end
