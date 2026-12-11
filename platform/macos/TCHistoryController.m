/*
 * TCHistoryController.m - 履歴ウィンドウ
 *
 * 集計はすべて共通コア（tc_history_*）で行い、ここでは表示と操作だけを扱う。
 */
#import "TCHistoryController.h"
#import "TCChartView.h"
#import "TCStrings.h"

#include <time.h>

/* 表示する履歴の最大件数（古い Mac でも軽く動くように） */
#define TC_LIST_LIMIT 500

/* 期間ポップアップの並び順 = tc_period */

static NSString *TCPracticeName(const char *practice, uint32_t limit_ms)
{
    if (strcmp(practice, "timed") == 0) {
        if (limit_ms % 60000 == 0) {
            return [NSString stringWithFormat:TCS("%u分間測定"), (unsigned)(limit_ms / 60000)];
        }
        return [NSString stringWithFormat:TCS("%u秒測定"), (unsigned)(limit_ms / 1000)];
    }
    if (strcmp(practice, "weak") == 0) {
        return TCS("苦手克服");
    }
    return TCS("自由練習");
}

static NSString *TCJudgeName(const char *judge)
{
    return (strcmp(judge, "free") == 0) ? TCS("誤入力も残す") : TCS("誤入力で止める");
}

/* 「1時間23分」「12分」 */
static NSString *TCDurationText(int64_t ms)
{
    int64_t min = ms / 60000;
    if (min >= 60) {
        return [NSString stringWithFormat:TCS("%d時間%d分"), (int)(min / 60), (int)(min % 60)];
    }
    if (min > 0) {
        return [NSString stringWithFormat:TCS("%d分"), (int)min];
    }
    return [NSString stringWithFormat:TCS("%d秒"), (int)(ms / 1000)];
}

/* 3桁区切り */
static NSString *TCGrouped(int64_t v)
{
    char buf[32], out[48];
    int len, i, j = 0;
    sprintf(buf, "%lld", (long long)v);
    len = (int)strlen(buf);
    for (i = 0; i < len; i++) {
        if (i > 0 && buf[i - 1] != '-' && (len - i) % 3 == 0) {
            out[j++] = ',';
        }
        out[j++] = buf[i];
    }
    out[j] = '\0';
    return [NSString stringWithUTF8String:out];
}

@interface TCHistoryController (Private)
- (void)buildWindow;
- (void)reloadConditions;
- (void)reloadData;
- (void)conditionChanged:(id)sender;
- (void)exportCSV:(id)sender;
- (void)exportJSON:(id)sender;
- (const tc_history_condition *)selectedCondition;
- (void)saveGoal:(id)sender;
- (void)reloadGoal;
@end

@implementation TCHistoryController

- (id)initWithHistory:(tc_history *)h
{
    self = [super init];
    if (self != nil) {
        history = h;
        [self buildWindow];
    }
    return self;
}

- (void)dealloc
{
    [table setDataSource:nil];
    tc_history_free(conditions);
    tc_history_free(rows);
    [window release];
    [super dealloc];
}

- (void)showWindow
{
    [self reloadConditions];
    [self reloadData];
    if (![window isVisible]) {
        [window center];
    }
    [window makeKeyAndOrderFront:nil];
}

- (void)reloadIfVisible
{
    if ([window isVisible]) {
        [self reloadConditions];
        [self reloadData];
    }
}

static NSTableColumn *TCMakeColumn(NSString *ident, NSString *title, float width, BOOL right)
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

- (void)buildWindow
{
    NSView *content;
    NSTextField *label;
    NSScrollView *scroll;
    NSButton *button;

    window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 840, 640)
                                         styleMask:(NSTitledWindowMask | NSClosableWindowMask |
                                                    NSMiniaturizableWindowMask)
                                           backing:NSBackingStoreBuffered
                                             defer:YES];
    [window setTitle:TCS("練習の履歴")];
    [window setReleasedWhenClosed:NO];
    content = [window contentView];

    /* 条件と期間 */
    label = [[[NSTextField alloc] initWithFrame:NSMakeRect(20, 600, 40, 20)] autorelease];
    [label setStringValue:TCS("条件")];
    [label setEditable:NO]; [label setBezeled:NO]; [label setDrawsBackground:NO];
    [content addSubview:label];
    conditionPopup = [[[NSPopUpButton alloc] initWithFrame:NSMakeRect(60, 594, 470, 26) pullsDown:NO] autorelease];
    [conditionPopup setTarget:self];
    [conditionPopup setAction:@selector(conditionChanged:)];
    [content addSubview:conditionPopup];

    label = [[[NSTextField alloc] initWithFrame:NSMakeRect(550, 600, 40, 20)] autorelease];
    [label setStringValue:TCS("期間")];
    [label setEditable:NO]; [label setBezeled:NO]; [label setDrawsBackground:NO];
    [content addSubview:label];
    periodPopup = [[[NSPopUpButton alloc] initWithFrame:NSMakeRect(590, 594, 230, 26) pullsDown:NO] autorelease];
    [periodPopup addItemsWithTitles:[NSArray arrayWithObjects:
        TCS("1回ごと"), TCS("日別"), TCS("週別（月曜始まり）"), TCS("月別"), nil]];
    [periodPopup setTarget:self];
    [periodPopup setAction:@selector(conditionChanged:)];
    [content addSubview:periodPopup];

    totalsField = [[[NSTextField alloc] initWithFrame:NSMakeRect(20, 568, 470, 20)] autorelease];
    [totalsField setEditable:NO]; [totalsField setBezeled:NO]; [totalsField setDrawsBackground:NO];
    [content addSubview:totalsField];

    /* 目標（問題セットごと） */
    goalLabel = [[[NSTextField alloc] initWithFrame:NSMakeRect(494, 568, 120, 20)] autorelease];
    [goalLabel setEditable:NO]; [goalLabel setBezeled:NO]; [goalLabel setDrawsBackground:NO];
    [goalLabel setAlignment:NSRightTextAlignment];
    [goalLabel setStringValue:TCS("目標　速度")];
    [content addSubview:goalLabel];
    goalCpmField = [[[NSTextField alloc] initWithFrame:NSMakeRect(616, 566, 50, 22)] autorelease];
    [content addSubview:goalCpmField];
    label = [[[NSTextField alloc] initWithFrame:NSMakeRect(668, 568, 64, 20)] autorelease];
    [label setStringValue:TCS("正確性")];
    [label setAlignment:NSRightTextAlignment];
    [label setEditable:NO]; [label setBezeled:NO]; [label setDrawsBackground:NO];
    [content addSubview:label];
    goalAccField = [[[NSTextField alloc] initWithFrame:NSMakeRect(734, 566, 40, 22)] autorelease];
    [content addSubview:goalAccField];
    goalButton = [[[NSButton alloc] initWithFrame:NSMakeRect(774, 560, 56, 32)] autorelease];
    [goalButton setTitle:TCS("設定")];
    [goalButton setBezelStyle:NSRoundedBezelStyle];
    [goalButton setTarget:self];
    [goalButton setAction:@selector(saveGoal:)];
    [content addSubview:goalButton];

    /* 成長曲線 */
    chart = [[[TCChartView alloc] initWithFrame:NSMakeRect(20, 300, 800, 260)] autorelease];
    [content addSubview:chart];

    /* 履歴一覧 */
    scroll = [[[NSScrollView alloc] initWithFrame:NSMakeRect(20, 52, 800, 236)] autorelease];
    [scroll setBorderType:NSBezelBorder];
    [scroll setHasVerticalScroller:YES];
    table = [[[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, 784, 236)] autorelease];
    [table addTableColumn:TCMakeColumn(@"time", TCS("日時"), 150, NO)];
    [table addTableColumn:TCMakeColumn(@"genre", TCS("ジャンル"), 86, NO)];
    [table addTableColumn:TCMakeColumn(@"practice", TCS("方式"), 80, NO)];
    [table addTableColumn:TCMakeColumn(@"judge", TCS("判定"), 100, NO)];
    [table addTableColumn:TCMakeColumn(@"speed", TCS("速度(文字/分)"), 84, YES)];
    [table addTableColumn:TCMakeColumn(@"accuracy", TCS("正確性"), 64, YES)];
    [table addTableColumn:TCMakeColumn(@"elapsed", TCS("時間"), 52, YES)];
    [table addTableColumn:TCMakeColumn(@"completed", TCS("完了"), 40, YES)];
    [table addTableColumn:TCMakeColumn(@"misses", TCS("誤入力"), 52, YES)];
    [table setUsesAlternatingRowBackgroundColors:YES];
    [table setAllowsColumnReordering:NO];
    [table setDataSource:(id)self];  /* 10.6 以降の型チェックを避ける */
    [scroll setDocumentView:table];
    [content addSubview:scroll];
    /* 列の合計幅を表の幅に合わせる（新しい macOS は列の余白が広いため） */
    [table setColumnAutoresizingStyle:NSTableViewUniformColumnAutoresizingStyle];
    [table sizeToFit];

    /* 書き出し */
    button = [[[NSButton alloc] initWithFrame:NSMakeRect(14, 12, 170, 32)] autorelease];
    [button setTitle:TCS("CSVに書き出す…")];
    [button setBezelStyle:NSRoundedBezelStyle];
    [button setTarget:self];
    [button setAction:@selector(exportCSV:)];
    [content addSubview:button];

    button = [[[NSButton alloc] initWithFrame:NSMakeRect(184, 12, 170, 32)] autorelease];
    [button setTitle:TCS("JSONに書き出す…")];
    [button setBezelStyle:NSRoundedBezelStyle];
    [button setTarget:self];
    [button setAction:@selector(exportJSON:)];
    [content addSubview:button];

    statusField = [[[NSTextField alloc] initWithFrame:NSMakeRect(364, 20, 456, 18)] autorelease];
    [statusField setEditable:NO]; [statusField setBezeled:NO]; [statusField setDrawsBackground:NO];
    [statusField setFont:[NSFont systemFontOfSize:11]];
    [statusField setTextColor:[NSColor disabledControlTextColor]];
    [content addSubview:statusField];
}

/* 条件の一覧を読み直す（選択はできるだけ保つ） */
- (void)reloadConditions
{
    NSString *selected = [conditionPopup titleOfSelectedItem];
    size_t i;

    tc_history_free(conditions);
    conditions = NULL;
    conditionCount = 0;
    if (history != NULL) {
        tc_history_conditions(history, &conditions, &conditionCount);
    }

    [conditionPopup removeAllItems];
    [conditionPopup addItemWithTitle:TCS("すべての記録（グラフは条件を選ぶと表示）")];
    for (i = 0; i < conditionCount; i++) {
        const tc_history_condition *c = &conditions[i];
        [conditionPopup addItemWithTitle:[NSString stringWithFormat:TCS("%@／%@／%@（%d回）"),
            TCS(c->genre), TCPracticeName(c->practice, c->time_limit_ms), TCJudgeName(c->judge),
            (int)c->sessions]];
    }
    /* 前回の選択を復元。なければ最近練習した条件を選ぶ */
    if (selected != nil && [conditionPopup itemWithTitle:selected] != nil) {
        [conditionPopup selectItemWithTitle:selected];
    } else {
        [conditionPopup selectItemAtIndex:(conditionCount > 0) ? 1 : 0];
    }
}

- (const tc_history_condition *)selectedCondition
{
    NSInteger idx = [conditionPopup indexOfSelectedItem];
    if (idx <= 0 || (size_t)idx > conditionCount) {
        return NULL;
    }
    return &conditions[idx - 1];
}

- (void)reloadData
{
    const tc_history_condition *cond = [self selectedCondition];
    tc_history_totals tot;
    tc_trend_point *pts = NULL;
    size_t n = 0;

    if (history == NULL) {
        [totalsField setStringValue:TCS("履歴を開けなかったため表示できません。")];
        [chart setPoints:NULL count:0 message:@""];
        return;
    }

    /* 累計（練習量。技能の向上とは分けて表示する） */
    if (tc_history_get_totals(history, cond, &tot) == TC_OK) {
        [totalsField setStringValue:[NSString stringWithFormat:
            TCS("%@の累計　練習 %d 回　　練習時間 %@　　正しく入力した文字 %@ 文字"),
            (cond != NULL) ? TCS("この条件") : TCS("すべて"),
            (int)tot.sessions, TCDurationText(tot.elapsed_ms), TCGrouped(tot.correct_chars)]];
    }

    [self reloadGoal];

    /* 成長曲線 */
    if (cond == NULL) {
        [chart setPoints:NULL count:0
                 message:TCS("条件を選ぶと成長曲線を表示します（条件の違う記録どうしは比べません）")];
    } else {
        tc_history_trend(history, cond, (tc_period)[periodPopup indexOfSelectedItem], &pts, &n);
        [chart setPoints:pts count:n
                 message:TCS("まだ表示できる記録がありません（10秒以上の練習が対象です）")];
        tc_history_free(pts);
    }

    /* 一覧 */
    tc_history_free(rows);
    rows = NULL;
    rowCount = 0;
    tc_history_list(history, cond, TC_LIST_LIMIT, &rows, &rowCount);
    [table reloadData];
}

/* 選んだ条件の問題セットの目標を表示する（「すべての記録」では設定できない） */
- (void)reloadGoal
{
    const tc_history_condition *cond = [self selectedCondition];
    tc_goal g;
    BOOL ok = (cond != NULL && history != NULL);

    [goalCpmField setEnabled:ok];
    [goalAccField setEnabled:ok];
    [goalButton setEnabled:ok];
    [goalCpmField setStringValue:@""];
    [goalAccField setStringValue:@""];
    [chart setGoalCpm:-1.0 accuracy:-1.0];
    if (!ok || tc_history_get_goal(history, cond->set_id, &g) != TC_OK) {
        return;
    }
    if (g.has_cpm) {
        [goalCpmField setStringValue:[NSString stringWithFormat:@"%g", g.cpm]];
    }
    if (g.has_accuracy) {
        [goalAccField setStringValue:[NSString stringWithFormat:@"%g", g.accuracy]];
    }
    [chart setGoalCpm:g.has_cpm ? g.cpm : -1.0 accuracy:g.has_accuracy ? g.accuracy : -1.0];
}

/* 目標を保存する。空欄はその目標なし */
- (void)saveGoal:(id)sender
{
    const tc_history_condition *cond = [self selectedCondition];
    NSString *cs = [[goalCpmField stringValue] stringByTrimmingCharactersInSet:
                    [NSCharacterSet whitespaceCharacterSet]];
    NSString *as = [[goalAccField stringValue] stringByTrimmingCharactersInSet:
                    [NSCharacterSet whitespaceCharacterSet]];
    tc_goal g;

    if (cond == NULL || history == NULL) {
        return;
    }
    memset(&g, 0, sizeof(g));
    if ([cs length] > 0) {
        g.has_cpm = 1;
        g.cpm = [cs doubleValue];
    }
    if ([as length] > 0) {
        g.has_accuracy = 1;
        g.accuracy = [as doubleValue];
    }
    if ((g.has_cpm && (g.cpm <= 0 || g.cpm > 2000)) || (g.has_accuracy && (g.accuracy <= 0 || g.accuracy > 100))) {
        [statusField setStringValue:TCS("目標は 速度 1〜2000 文字/分、正確性 1〜100 % の数字で入力してください")];
        return;
    }
    if (tc_history_set_goal(history, cond->set_id, &g) == TC_OK) {
        [statusField setStringValue:[NSString stringWithFormat:TCS("%@ の目標を保存しました（同じジャンルの練習すべてに使います）"),
                                     TCS(cond->genre)]];
    } else {
        [statusField setStringValue:TCS("目標を保存できませんでした")];
    }
    [self reloadGoal];
}

- (void)conditionChanged:(id)sender
{
    [self reloadData];
}

/* ---- NSTableView のデータソース ---- */

- (NSInteger)numberOfRowsInTableView:(NSTableView *)tv
{
    return (NSInteger)rowCount;
}

- (id)tableView:(NSTableView *)tv objectValueForTableColumn:(NSTableColumn *)col row:(NSInteger)row
{
    const tc_history_row *r;
    NSString *ident = [col identifier];

    if (row < 0 || (size_t)row >= rowCount) {
        return @"";
    }
    r = &rows[row];
    if ([ident isEqualToString:@"time"]) {
        return TCS(r->local_time);
    }
    if ([ident isEqualToString:@"genre"]) {
        return TCS(r->genre);
    }
    if ([ident isEqualToString:@"practice"]) {
        return TCPracticeName(r->practice, r->time_limit_ms);
    }
    if ([ident isEqualToString:@"judge"]) {
        return TCJudgeName(r->judge);
    }
    if ([ident isEqualToString:@"speed"]) {
        double v = tc_stats_speed_cpm(&r->stats);
        return (v < 0) ? @"-" : [NSString stringWithFormat:@"%.1f", v];
    }
    if ([ident isEqualToString:@"accuracy"]) {
        double v = tc_stats_accuracy(&r->stats);
        return (v < 0) ? @"-" : [NSString stringWithFormat:@"%.1f%%", v];
    }
    if ([ident isEqualToString:@"elapsed"]) {
        return [NSString stringWithFormat:TCS("%.0f秒"), (double)r->stats.elapsed_ms / 1000.0];
    }
    if ([ident isEqualToString:@"completed"]) {
        return [NSString stringWithFormat:@"%u", (unsigned)r->stats.completed];
    }
    if ([ident isEqualToString:@"misses"]) {
        return [NSString stringWithFormat:@"%u", (unsigned)r->stats.misses];
    }
    return @"";
}

/* ---- 書き出し ---- */

/* 保存先を選ばせる。キャンセルなら nil */
- (NSString *)askSavePath:(NSString *)defaultName
{
    NSSavePanel *panel = [NSSavePanel savePanel];
    SEL setName = NSSelectorFromString(@"setNameFieldStringValue:");

    if ([panel respondsToSelector:setName]) {
        /* 10.6 以降 */
        [panel performSelector:setName withObject:defaultName];
        if ([panel runModal] != NSOKButton) {
            return nil;
        }
        return [[panel URL] path];
    }
    /* 10.4 / 10.5 */
    if ([panel runModalForDirectory:nil file:defaultName] != NSOKButton) {
        return nil;
    }
    return [panel filename];
}

- (void)exportWithExtension:(NSString *)ext json:(BOOL)json
{
    char date[16];
    time_t now = time(NULL);
    NSString *path;
    tc_status st;

    if (history == NULL) {
        return;
    }
    strftime(date, sizeof(date), "%Y%m%d", localtime(&now));
    path = [self askSavePath:[NSString stringWithFormat:@"typing_history_%s.%@", date, ext]];
    if (path == nil) {
        return;
    }
    st = json ? tc_history_export_json(history, [path UTF8String])
              : tc_history_export_csv(history, [path UTF8String]);
    if (st == TC_OK) {
        [statusField setStringValue:[NSString stringWithFormat:TCS("書き出しました：%@"), path]];
    } else {
        [statusField setStringValue:[NSString stringWithFormat:TCS("書き出せませんでした（%@）"),
                                     TCS(tc_status_message(st))]];
    }
}

- (void)exportCSV:(id)sender
{
    [self exportWithExtension:@"csv" json:NO];
}

- (void)exportJSON:(id)sender
{
    [self exportWithExtension:@"json" json:YES];
}

@end
