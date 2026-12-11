/*
 * TCController.m - メインウィンドウの制御
 *
 * 判定・計測はすべて共通コア（tc_session）で行い、ここでは表示と入力の受け渡しだけを行う。
 */
#import "TCController.h"
#include "tc_version.h"
#import "TCStrings.h"
#import "TCInputView.h"
#import "TCHistoryController.h"
#import "TCKeyboardView.h"
#import "TCWeakController.h"
#import "TCReviewController.h"
#import "TCAddProblemController.h"

#include "tc_utf8.h"
#include "tc_weak.h"

#include <mach/mach_time.h>
#include <stdlib.h>
#include <time.h>


/* 練習方式（ポップアップの並び順） */
enum { TCPracticeFree = 0, TCPracticeOneMinute = 1, TCPracticeWeak = 2 };
/* 判定方式（ポップアップの並び順） */
enum { TCJudgeStrict = 0, TCJudgeFree = 1 };

/* 単調増加するミリ秒時計。PowerPC では掛け算が64bitを超えるため double で計算する */
static uint64_t TCNowMs(void)
{
    static mach_timebase_info_data_t tb;
    if (tb.denom == 0) {
        mach_timebase_info(&tb);
    }
    return (uint64_t)((double)mach_absolute_time() * (double)tb.numer / (double)tb.denom / 1.0e6);
}

/* コードポイント列を NSString にする */
static NSString *TCStringFromCps(const uint32_t *cps, size_t len)
{
    NSMutableData *data = [NSMutableData dataWithCapacity:len * 4];
    NSString *s;
    size_t i;

    for (i = 0; i < len; i++) {
        char buf[4];
        size_t n = tc_utf8_encode(cps[i], buf);
        [data appendBytes:buf length:n];
    }
    s = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
    return [s autorelease];
}

/* BOOL を受け取るメソッドを、存在する場合だけ呼ぶ（10.5 以降にしかない設定用） */
static void TCSetBoolIfAvailable(id obj, NSString *selName, BOOL value)
{
    SEL sel = NSSelectorFromString(selName);
    if ([obj respondsToSelector:sel]) {
        void (*f)(id, SEL, BOOL) = (void (*)(id, SEL, BOOL))[obj methodForSelector:sel];
        f(obj, sel, value);
    }
}

/* 「01_国語_300.txt」→「国語」 */
static NSString *TCGenreName(NSString *path)
{
    NSString *base = [[[path lastPathComponent] stringByDeletingPathExtension]
                      precomposedStringWithCanonicalMapping];
    NSArray *parts = [base componentsSeparatedByString:@"_"];
    if ([parts count] >= 3) {
        NSRange r = NSMakeRange(1, [parts count] - 2);
        return [[parts subarrayWithRange:r] componentsJoinedByString:@"_"];
    }
    return base;
}

static NSTextField *TCMakeLabel(NSRect frame, NSString *text)
{
    NSTextField *f = [[NSTextField alloc] initWithFrame:frame];
    [f setStringValue:text];
    [f setEditable:NO];
    [f setSelectable:NO];
    [f setBezeled:NO];
    [f setDrawsBackground:NO];
    return [f autorelease];
}

/*
 * 画面の配置。部品は relayout で上から順に並べ、ウィンドウの高さを合わせる。
 * 問題文と説明の領域は、選んだジャンルで最も高い問題に合わせる（練習中に入力欄が動かないように）。
 */
#define WINDOW_HEIGHT    680.0f
#define BOTTOM_H         124.0f   /* 結果とボタンの行 */
#define PROBLEM_TOP      58.0f    /* 上端から問題文の上端まで */
#define PROBLEM_MAX_H    136.0f
#define NOTE_MAX_H       46.0f
#define NOTE_GAP         4.0f
#define CONTENT_WIDTH    760.0f

/* 苦手克服で参照する期間（日） */
#define WEAK_DAYS        30

static NSPopUpButton *TCMakePopup(NSRect frame, NSArray *titles)
{
    NSPopUpButton *p = [[NSPopUpButton alloc] initWithFrame:frame pullsDown:NO];
    [p addItemsWithTitles:titles];
    return [p autorelease];
}

/* アプリのバージョンと実行環境（履歴に記録する） */
#if defined(__ppc__) || defined(__ppc64__)
#define TC_PLATFORM "macos-ppc"
#elif defined(__i386__)
#define TC_PLATFORM "macos-i386"
#elif defined(__x86_64__)
#define TC_PLATFORM "macos-x86_64"
#elif defined(__arm64__) || defined(__aarch64__)
#define TC_PLATFORM "macos-arm64"
#else
#define TC_PLATFORM "macos"
#endif

@interface TCController (Private)
- (void)openHistory;
- (void)loadSettings;
- (NSString *)saveHistory;
- (NSString *)goalText;
- (void)buildWindow;
- (void)findGenres;
- (void)start:(id)sender;
- (void)stop:(id)sender;
- (void)tick:(NSTimer *)t;
- (void)endSession;
- (void)nextProblem;
- (void)updateProblemDisplay;
- (void)layoutProblem;
- (void)updateInputDisplay;
- (void)updateStatus;
- (void)updateKeyboardGuide;
- (void)showIdleKeyboard;
- (void)showSessionKeyboard;
- (NSString *)prepareWeakPractice;
- (void)setControlsRunning:(BOOL)running;
- (void)releaseSession;
- (void)applyKeyboardShown:(BOOL)shown;
- (void)setLayout:(tc_kb_layout)layout;
- (void)updateKeyboardButton;
- (void)measureGenre:(NSInteger)g;
- (void)genreChanged:(id)sender;
- (void)relayout;
- (void)showReview:(id)sender;
- (void)noteCompleted:(size_t)idx;
@end

@implementation TCController

- (id)init
{
    self = [super init];
    if (self != nil) {
        srandom((unsigned)time(NULL));
        regionCache = [[NSMutableDictionary alloc] init];
        reviewItems = [[NSMutableArray alloc] init];
        [self openHistory];
        [self loadSettings];
        [self findGenres];
        [self buildWindow];
    }
    return self;
}

- (void)dealloc
{
    [timer invalidate];
    [self releaseSession];
    [historyController release];
    [weakController release];
    [reviewController release];
    [addController release];
    [regionCache release];
    [reviewItems release];
    tc_history_close(history);
    [historyError release];
    [currentSetId release];
    [currentGenre release];
    [genrePaths release];
    [genreSetIds release];
    [genreNames release];
    [window release];
    [super dealloc];
}

/* ~/Library/Application Support/TypingApp/history.sqlite3 を開く */
- (void)openHistory
{
    NSArray *dirs = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES);
    NSString *dir, *path;
    tc_status st;

    if ([dirs count] == 0) {
        historyError = [TCL(TS_HISTORY_NO_DIR) retain];
        return;
    }
    dir = [[dirs objectAtIndex:0] stringByAppendingPathComponent:@"TypingApp"];
    /* 10.4 には createDirectoryAtPath:withIntermediateDirectories: がないため1段ずつ作る */
    [[NSFileManager defaultManager] createDirectoryAtPath:[dirs objectAtIndex:0] attributes:[NSDictionary dictionary]];
    [[NSFileManager defaultManager] createDirectoryAtPath:dir attributes:[NSDictionary dictionary]];
    path = [dir stringByAppendingPathComponent:@"history.sqlite3"];

    st = tc_history_open(&history, [path UTF8String]);
    if (st != TC_OK) {
        history = NULL;
        historyError = [TCSF(TS_HISTORY_OPEN_FAILED, tc_status_message(st)) retain];
    }
}

/*
 * 設定（表示言語・キーボード配列・表示）を読む。保存場所はすべてのプラットフォームで共通の履歴データベース。
 * 画面とメニューを作る前に呼ぶ（表示言語を決めるため）。
 */
- (void)loadSettings
{
    char buf[16];

    strcpy(languageSetting, "auto");
    if (history != NULL &&
        tc_history_get_setting(history, "language", "auto", buf, sizeof(buf)) == TC_OK &&
        (strcmp(buf, "ja") == 0 || strcmp(buf, "en") == 0)) {
        strcpy(languageSetting, buf);
        /* 起動引数・defaults の TCLanguage があればそちらを優先する（main.m で設定済み） */
        if ([[NSUserDefaults standardUserDefaults] stringForKey:@"TCLanguage"] == nil) {
            tc_lang_set(tc_lang_from_code(buf));
        }
    }

    /* キーボード配列の初期値は表示言語に合わせる（英語なら US 配列） */
    keyboard = tc_keyboard_get(tc_lang_get() == TC_LANG_EN ? TC_KB_US : TC_KB_JIS);
    keyboardShown = YES;
    if (history == NULL) {
        return;
    }
    if (tc_history_get_setting(history, "keyboard", tc_lang_get() == TC_LANG_EN ? "us" : "jis",
                               buf, sizeof(buf)) == TC_OK) {
        keyboard = tc_keyboard_get(tc_keyboard_from_name(buf));
    }
    if (tc_history_get_setting(history, "show_keyboard", "1", buf, sizeof(buf)) == TC_OK) {
        keyboardShown = (strcmp(buf, "0") != 0);
    }
}

/* 目標との比較（目標がなければ空文字列） */
- (NSString *)goalText
{
    tc_goal goal;
    tc_goal_state cs, as;
    tc_stats st;
    NSMutableString *s;

    if (history == NULL || tc_history_get_goal(history, [currentSetId UTF8String], &goal) != TC_OK) {
        return @"";
    }
    st = tc_session_stats(session);
    tc_goal_evaluate(&goal, &st, &cs, &as);
    if (cs == TC_GOAL_NONE && as == TC_GOAL_NONE) {
        return @"";
    }
    if (cs == TC_GOAL_SHORT || as == TC_GOAL_SHORT) {
        return TCSF(TS_GOAL_SHORT, (unsigned)(TC_HISTORY_MIN_ELAPSED_MS / 1000));
    }
    s = [NSMutableString stringWithString:TCL(TS_GOAL_HEAD)];
    if (cs == TC_GOAL_MET) {
        [s appendString:TCSF(TS_GOAL_CPM_MET, goal.cpm)];
    } else if (cs == TC_GOAL_NOT_MET) {
        [s appendString:TCSF(TS_GOAL_CPM_LEFT, goal.cpm, goal.cpm - tc_stats_speed_cpm(&st))];
    }
    if (as == TC_GOAL_MET) {
        [s appendString:TCSF(TS_GOAL_ACC_MET, goal.accuracy)];
    } else if (as == TC_GOAL_NOT_MET) {
        [s appendString:TCSF(TS_GOAL_ACC_LEFT, goal.accuracy, goal.accuracy - tc_stats_accuracy(&st))];
    }
    return s;
}

/* 練習結果を保存し、自己ベスト・前回との比較を文章で返す */
- (NSString *)saveHistory
{
    tc_session_info info;
    tc_history_compare cmp;
    int64_t id = 0;
    tc_status st;
    tc_stats stats;
    double cur;
    NSMutableString *msg;

    if (history == NULL) {
        return (historyError != nil) ? historyError : @"";
    }
    memset(&info, 0, sizeof(info));
    info.started_unix = startedUnix;
    info.set_id = [currentSetId UTF8String];
    info.set_version = problems.version;
    info.genre = [currentGenre UTF8String];
    if (weights != NULL) {
        info.practice = "weak";
    } else {
        info.practice = (tc_session_time_limit(session) != 0) ? "timed" : "free";
    }
    info.input_method = "";
    info.platform = TC_PLATFORM;
    info.app_version = TC_APP_VERSION;

    st = tc_history_save(history, &info, session, &id);
    if (st == TC_ERR_EMPTY) {
        return TCL(TS_SAVE_EMPTY);
    }
    if (st != TC_OK || tc_history_compare_with_past(history, id, &cmp) != TC_OK) {
        return TCSF(TS_SAVE_FAILED, tc_status_message(st == TC_OK ? TC_ERR_DB : st));
    }

    if (!cmp.eligible) {
        return TCSF(TS_SAVE_SHORT, (unsigned)(TC_HISTORY_MIN_ELAPSED_MS / 1000));
    }
    stats = tc_session_stats(session);
    cur = tc_stats_speed_cpm(&stats);
    msg = [NSMutableString string];
    if (cmp.is_new_best && cmp.has_best) {
        [msg appendString:TCSF(TS_BEST_NEW, cmp.best_cpm)];
    } else if (cmp.is_new_best) {
        [msg appendString:TCL(TS_BEST_FIRST)];
    } else {
        [msg appendString:TCSF(TS_BEST, cmp.best_cpm)];
    }
    if (cmp.has_previous) {
        [msg appendString:TCSF(TS_PREV, cmp.prev_cpm, cur - cmp.prev_cpm)];
    }
    [msg appendString:[self goalText]];
    return msg;
}

- (void)showHistory:(id)sender
{
    if (historyController == nil) {
        historyController = [[TCHistoryController alloc] initWithHistory:history];
    }
    [historyController showWindow];
}

- (void)showWeakAnalysis:(id)sender
{
    NSInteger g = [genrePopup indexOfSelectedItem];
    if (weakController == nil) {
        weakController = [[TCWeakController alloc] initWithHistory:history setIds:genreSetIds names:genreNames];
        [weakController setKeyboard:keyboard];
    }
    [weakController showWindowForSet:(g >= 0 && (NSUInteger)g < [genreSetIds count])
                                     ? [genreSetIds objectAtIndex:(NSUInteger)g] : nil];
}

- (void)showAddProblem:(id)sender
{
    if (addController == nil) {
        addController = [[TCAddProblemController alloc] initWithOwner:self];
    }
    [addController showWindow];
}

/* 自作の問題フォルダを Finder で開く */
- (void)openUserProblemFolder:(id)sender
{
    NSString *dir = [self userProblemDir];
    if (dir != nil) {
        [[NSWorkspace sharedWorkspace] openFile:dir];
    }
}

/* アプリに戻ったとき、フォルダで直接編集された問題を読み直す */
- (void)windowDidBecomeKey:(NSNotification *)note
{
    if (session == NULL) {
        NSArray *old = [[genrePaths retain] autorelease];
        NSInteger g = [genrePopup indexOfSelectedItem];
        NSString *sel = (g >= 0 && (NSUInteger)g < [genreSetIds count])
                        ? [[[genreSetIds objectAtIndex:(NSUInteger)g] retain] autorelease] : nil;
        [self findGenres];
        /* ファイルが増減したときだけ読み直す（おさらいの一覧は消さない） */
        if (![old isEqualToArray:genrePaths]) {
            [self reloadGenresSelecting:sel];
        }
    }
}

- (void)showWindow
{
    [window center];
    [window makeKeyAndOrderFront:nil];
}

/* 問題文のフォント（表示と高さの計算で同じものを使う） */
static NSFont *TCProblemFont(BOOL ascii, size_t len)
{
    NSFont *font = ascii ? [NSFont fontWithName:@"Monaco" size:22]
                         : [NSFont fontWithName:@"HiraKakuPro-W3" size:(len > 60 ? 18 : 26)];
    return (font != nil) ? font : [NSFont systemFontOfSize:22];
}

/* 自作の問題の問題セットIDに付ける印（付属の問題と区別する） */
#define USER_SET_PREFIX @"my:"
/* 付属の英語の問題の問題セットIDに付ける印（日本語の問題と区別する） */
#define EN_SET_PREFIX @"en:"

/* フォルダ内の問題TXTを集める。prefix は問題セットIDの前に付ける印（付属の日本語の問題は空） */
static void TCCollectTxt(NSString *dir, NSString *prefix, BOOL user, NSMutableArray *paths, NSMutableArray *ids,
                         NSMutableArray *titles)
{
    NSArray *names = [[[NSFileManager defaultManager] directoryContentsAtPath:dir]
                      sortedArrayUsingSelector:@selector(compare:)];
    unsigned i;

    for (i = 0; i < [names count]; i++) {
        NSString *name = [names objectAtIndex:i];
        NSString *path, *base;
        if (![[[name pathExtension] lowercaseString] isEqualToString:@"txt"] || [name hasPrefix:@"."]) {
            continue;
        }
        path = [dir stringByAppendingPathComponent:name];
        /* 問題セットID。ファイル名は 10.4 の HFS+ では分解形（NFD）なので NFC に揃える */
        base = [[name stringByDeletingPathExtension] precomposedStringWithCanonicalMapping];
        [paths addObject:path];
        [ids addObject:[prefix stringByAppendingString:base]];
        if (user) {
            [titles addObject:TCSF(TS_GENRE_USER, [TCGenreName(path) UTF8String])];
        } else {
            [titles addObject:TCGenreName(path)];
        }
    }
}

- (NSString *)userProblemDir
{
    NSArray *dirs = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES);
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *dir;

    if ([dirs count] == 0) {
        return nil;
    }
    dir = [[dirs objectAtIndex:0] stringByAppendingPathComponent:@"TypingApp"];
    [fm createDirectoryAtPath:[dirs objectAtIndex:0] attributes:[NSDictionary dictionary]];
    [fm createDirectoryAtPath:dir attributes:[NSDictionary dictionary]];
    dir = [dir stringByAppendingPathComponent:@"problems"];
    [fm createDirectoryAtPath:dir attributes:[NSDictionary dictionary]];
    return dir;
}

/*
 * アプリ内の問題フォルダと、自作の問題フォルダから問題TXTを探す。
 * 付属の問題は表示言語で分ける（日本語は problems、英語は problems/en）。自作の問題はどちらでも出す。
 */
- (void)findGenres
{
    NSMutableArray *paths = [NSMutableArray array];
    NSMutableArray *ids = [NSMutableArray array];
    NSMutableArray *titles = [NSMutableArray array];
    NSString *userDir = [self userProblemDir];
    NSString *bundled = [[[NSBundle mainBundle] resourcePath] stringByAppendingPathComponent:@"problems"];

    if (tc_lang_get() == TC_LANG_EN) {
        TCCollectTxt([bundled stringByAppendingPathComponent:@"en"], EN_SET_PREFIX, NO, paths, ids, titles);
    } else {
        TCCollectTxt(bundled, @"", NO, paths, ids, titles);
    }
    if (userDir != nil) {
        TCCollectTxt(userDir, USER_SET_PREFIX, YES, paths, ids, titles);
    }
    [genrePaths release];
    [genreSetIds release];
    [genreNames release];
    genrePaths = [paths retain];
    genreSetIds = [ids retain];
    genreNames = [titles retain];
}

- (void)reloadGenresSelecting:(NSString *)selectSetId
{
    NSInteger g = [genrePopup indexOfSelectedItem];
    NSString *keep = selectSetId;
    NSUInteger idx;

    if (keep == nil && g >= 0 && (NSUInteger)g < [genreSetIds count]) {
        keep = [[[genreSetIds objectAtIndex:(NSUInteger)g] retain] autorelease];
    }
    [self findGenres];
    [regionCache removeAllObjects];   /* 問題が増えると必要な高さも変わる */
    [genrePopup removeAllItems];
    [genrePopup addItemsWithTitles:([genreNames count] > 0) ? genreNames
                                   : [NSArray arrayWithObject:TCL(TS_NO_PROBLEMS)]];
    idx = (keep != nil) ? [genreSetIds indexOfObject:keep] : NSNotFound;
    [genrePopup selectItemAtIndex:(idx == NSNotFound) ? 0 : (NSInteger)idx];
    [startButton setEnabled:([genrePaths count] > 0 && session == NULL)];
    [weakController setSetIds:genreSetIds names:genreNames];
    if (session == NULL) {
        [self genreChanged:nil];
    }
}

/*
 * ジャンルの問題文と説明を表示するのに必要な高さを測る。
 * 練習中に入力欄が上下に動かないよう、ジャンル内で最も高いものに合わせる。
 */
- (void)measureGenre:(NSInteger)g
{
    NSString *path;
    NSArray *cached;
    tc_problemset ps;
    float maxP = 28.0f, maxN = 0.0f;
    BOOL ascii = YES, notes = NO;
    size_t i, k;

    if (g < 0 || (NSUInteger)g >= [genrePaths count]) {
        regionHeight = 40.0f;
        setHasNotes = NO;
        return;
    }
    path = [genrePaths objectAtIndex:(NSUInteger)g];
    cached = [regionCache objectForKey:path];
    if (cached != nil) {
        regionHeight = [[cached objectAtIndex:0] floatValue];
        setHasNotes = [[cached objectAtIndex:1] boolValue];
        return;
    }
    if (tc_problemset_load_file(&ps, [path fileSystemRepresentation]) == TC_OK) {
        NSTextFieldCell *cell = [[[NSTextFieldCell alloc] initTextCell:@""] autorelease];
        [cell setWraps:YES];
        for (i = 0; i < ps.count && ascii; i++) {
            for (k = 0; k < ps.items[i].len; k++) {
                if (ps.items[i].text[k] >= 0x80) {
                    ascii = NO;
                    break;
                }
            }
        }
        for (i = 0; i < ps.count; i++) {
            NSSize sz;
            [cell setFont:TCProblemFont(ascii, ps.items[i].len)];
            [cell setStringValue:TCS(ps.items[i].utf8)];
            sz = [cell cellSizeForBounds:NSMakeRect(0, 0, CONTENT_WIDTH, 10000)];
            if (sz.height > maxP) {
                maxP = (float)sz.height;
            }
            if (ps.items[i].note != NULL) {
                notes = YES;
                [cell setFont:[NSFont systemFontOfSize:14]];
                [cell setStringValue:TCS(ps.items[i].note)];
                sz = [cell cellSizeForBounds:NSMakeRect(0, 0, CONTENT_WIDTH, 10000)];
                if (sz.height > maxN) {
                    maxN = (float)sz.height;
                }
            }
        }
        tc_problemset_free(&ps);
    }
    if (maxP > PROBLEM_MAX_H) {
        maxP = PROBLEM_MAX_H;
    }
    if (maxN > NOTE_MAX_H) {
        maxN = NOTE_MAX_H;
    }
    regionHeight = maxP + (notes ? NOTE_GAP + maxN : 0.0f) + 4.0f;
    setHasNotes = notes;
    [regionCache setObject:[NSArray arrayWithObjects:[NSNumber numberWithFloat:regionHeight],
                            [NSNumber numberWithBool:notes], nil] forKey:path];
}

- (void)genreChanged:(id)sender
{
    if (session != NULL) {
        return;
    }
    [self measureGenre:[genrePopup indexOfSelectedItem]];
    [reviewItems removeAllObjects];
    [reviewField setStringValue:@""];
    [self relayout];
}

/*
 * 上から順に部品を並べ、ウィンドウの高さを合わせる（上端の位置は保つ）。
 *   操作の行 / 問題文と説明 / 入力欄 / 直前の問題（説明のあるジャンルだけ）/ 状態 / キーボード / 結果
 */
- (void)relayout
{
    NSView *content = [window contentView];
    float reviewH = setHasNotes ? 36.0f : 0.0f;
    float kbH = keyboardShown ? 210.0f : 0.0f;
    float R = regionHeight, H, y, maxH;
    NSScreen *screen = ([window screen] != nil) ? [window screen] : [NSScreen mainScreen];
    NSRect f, c;

    H = PROBLEM_TOP + R + 10 + 84 + 6 + reviewH + 30 + kbH + BOTTOM_H;
    /* 画面に収まらない場合は問題文の領域を縮める（1024×768 の iBook でも収まるように） */
    maxH = (float)[screen visibleFrame].size.height - 30.0f;
    if (H > maxH) {
        R -= H - maxH;
        if (R < 60.0f) {
            R = 60.0f;
        }
        H = PROBLEM_TOP + R + 10 + 84 + 6 + reviewH + 30 + kbH + BOTTOM_H;
    }
    layoutRegion = R;

    f = [window frame];
    c = [window contentRectForFrameRect:f];
    if (fabs(c.size.height - H) > 0.5) {
        f.origin.y += c.size.height - H;
        f.size.height += H - c.size.height;
        [window setFrame:f display:NO];
    }

    /* 操作の行 */
    [genreLabel setFrame:NSMakeRect(20, H - 40, 64, 20)];
    [genrePopup setFrame:NSMakeRect(84, H - 46, 180, 26)];
    [practiceLabel setFrame:NSMakeRect(276, H - 40, 40, 20)];
    [practicePopup setFrame:NSMakeRect(316, H - 46, 130, 26)];
    [judgeLabel setFrame:NSMakeRect(458, H - 40, 40, 20)];
    [judgePopup setFrame:NSMakeRect(498, H - 46, 150, 26)];
    [startButton setFrame:NSMakeRect(656, H - 50, 66, 32)];
    [stopButton setFrame:NSMakeRect(722, H - 50, 66, 32)];

    /* 入力欄・直前の問題・状態 */
    y = H - PROBLEM_TOP - R - 10 - 84;
    [inputScroll setFrame:NSMakeRect(20, y, CONTENT_WIDTH, 84)];
    y -= 6 + reviewH;
    [reviewField setHidden:!setHasNotes];
    [reviewField setFrame:NSMakeRect(20, y, CONTENT_WIDTH, reviewH)];
    y -= 30;
    [statusField setFrame:NSMakeRect(20, y + 4, CONTENT_WIDTH - 130, 22)];
    [keyboardButton setFrame:NSMakeRect(20 + CONTENT_WIDTH - 124, y, 124, 28)];

    /* キーボード（入れ物の上端に貼り付け、入れ物の高さで出し入れする） */
    [keyboardBox setFrame:NSMakeRect(20, y - kbH, CONTENT_WIDTH, kbH)];
    [keyboardView setFrame:NSMakeRect(0, kbH - 206, CONTENT_WIDTH, 206)];

    /* 結果と、練習後の操作（おさらい・履歴・苦手分析）を1列に */
    [resultField setFrame:NSMakeRect(20, 46, CONTENT_WIDTH, 74)];
    [reviewButton setHidden:!setHasNotes];
    [reviewButton setFrame:NSMakeRect(14, 8, 180, 32)];
    [historyButton setFrame:NSMakeRect(536, 8, 120, 32)];
    [weakButton setFrame:NSMakeRect(662, 8, 126, 32)];

    [self layoutProblem];
    [content setNeedsDisplay:YES];
}

static NSButton *TCMakeButton(NSString *title, id target, SEL action)
{
    NSButton *b = [[[NSButton alloc] initWithFrame:NSMakeRect(0, 0, 100, 32)] autorelease];
    [b setTitle:title];
    [b setBezelStyle:NSRoundedBezelStyle];
    [b setTarget:target];
    [b setAction:action];
    return b;
}

- (void)buildWindow
{
    NSView *content;
    NSArray *titles = genreNames;

    window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 800, WINDOW_HEIGHT)
                                         styleMask:(NSTitledWindowMask | NSClosableWindowMask |
                                                    NSMiniaturizableWindowMask)
                                           backing:NSBackingStoreBuffered
                                             defer:NO];
    [window setTitle:@"KeyStep"];
    [window setReleasedWhenClosed:NO];
    [window setDelegate:(id)self];
    content = [window contentView];
    /* 部品の位置は relayout で決める。キーボードの出し入れのアニメーション中だけ自動で動かす */
    [content setAutoresizesSubviews:NO];

    if ([titles count] == 0) {
        titles = [NSArray arrayWithObject:TCL(TS_NO_PROBLEMS)];
    }

    /* 操作の行 */
    genreLabel = TCMakeLabel(NSZeroRect, TCL(TS_LABEL_GENRE));
    [content addSubview:genreLabel];
    genrePopup = TCMakePopup(NSZeroRect, titles);
    [genrePopup setTarget:self];
    [genrePopup setAction:@selector(genreChanged:)];
    [content addSubview:genrePopup];
    practiceLabel = TCMakeLabel(NSZeroRect, TCL(TS_LABEL_PRACTICE));
    [content addSubview:practiceLabel];
    practicePopup = TCMakePopup(NSZeroRect,
        [NSArray arrayWithObjects:TCL(TS_PRACTICE_FREE), TCL(TS_PRACTICE_ONE_MINUTE), TCL(TS_PRACTICE_WEAK), nil]);
    [content addSubview:practicePopup];
    judgeLabel = TCMakeLabel(NSZeroRect, TCL(TS_LABEL_JUDGE));
    [content addSubview:judgeLabel];
    judgePopup = TCMakePopup(NSZeroRect,
        [NSArray arrayWithObjects:TCL(TS_JUDGE_STRICT), TCL(TS_JUDGE_FREE), nil]);
    [content addSubview:judgePopup];

    /* Return キーの既定ボタンにはしない（10.4 では青い点滅に常時 CPU を使うため） */
    startButton = TCMakeButton(TCL(TS_START), self, @selector(start:));
    [content addSubview:startButton];
    stopButton = TCMakeButton(TCL(TS_STOP), self, @selector(stop:));
    [stopButton setEnabled:NO];
    [content addSubview:stopButton];

    /* 問題文と、そのすぐ下に説明（位置は layoutProblem で問題文の高さに合わせる） */
    problemField = TCMakeLabel(NSZeroRect, TCL(TS_PROMPT_START));
    [[problemField cell] setWraps:YES];
    [problemField setFont:[NSFont systemFontOfSize:18]];
    [content addSubview:problemField];

    noteField = TCMakeLabel(NSZeroRect, @"");
    [[noteField cell] setWraps:YES];
    [noteField setFont:[NSFont systemFontOfSize:14]];
    [noteField setTextColor:[NSColor controlTextColor]];  /* 知識の習得にも使うため読みやすい色にする */
    [content addSubview:noteField];

    /* 入力欄 */
    inputScroll = [[[NSScrollView alloc] initWithFrame:NSMakeRect(20, 0, CONTENT_WIDTH, 84)] autorelease];
    [inputScroll setBorderType:NSBezelBorder];
    [inputScroll setHasVerticalScroller:YES];
    inputView = [[[TCInputView alloc] initWithFrame:NSMakeRect(0, 0, CONTENT_WIDTH - 18, 84)] autorelease];
    [inputView setInputDelegate:self];
    [inputView setFont:[NSFont systemFontOfSize:18]];
    [inputView setAllowsUndo:NO];
    [inputView setRichText:YES];
    [inputView setImportsGraphics:NO];
    [inputView setContinuousSpellCheckingEnabled:NO];
    [inputView setEditable:NO];
    [inputView setAutoresizingMask:NSViewWidthSizable];
    /* 10.5 以降の自動置換（スマート引用符など）は判定を狂わせるため無効にする */
    TCSetBoolIfAvailable(inputView, @"setAutomaticQuoteSubstitutionEnabled:", NO);
    TCSetBoolIfAvailable(inputView, @"setAutomaticDashSubstitutionEnabled:", NO);
    TCSetBoolIfAvailable(inputView, @"setAutomaticTextReplacementEnabled:", NO);
    TCSetBoolIfAvailable(inputView, @"setAutomaticSpellingCorrectionEnabled:", NO);
    TCSetBoolIfAvailable(inputView, @"setAutomaticLinkDetectionEnabled:", NO);
    TCSetBoolIfAvailable(inputView, @"setGrammarCheckingEnabled:", NO);
    [inputScroll setDocumentView:inputView];
    [content addSubview:inputScroll];

    /* 直前の問題と説明・おさらい */
    reviewField = TCMakeLabel(NSZeroRect, @"");
    [[reviewField cell] setWraps:YES];
    [reviewField setFont:[NSFont systemFontOfSize:13]];
    [content addSubview:reviewField];
    reviewButton = TCMakeButton(TCL(TS_REVIEW_BUTTON), self, @selector(showReview:));
    [reviewButton setRefusesFirstResponder:YES];
    [reviewButton setEnabled:NO];
    [content addSubview:reviewButton];

    /* 状態とキーボードの表示・非表示ボタン（隠しても見える位置に置く） */
    statusField = TCMakeLabel(NSZeroRect, @"");
    [statusField setFont:[NSFont systemFontOfSize:14]];
    [content addSubview:statusField];
    keyboardButton = TCMakeButton(@"", self, @selector(toggleKeyboard:));
    [[keyboardButton cell] setControlSize:NSSmallControlSize];
    [keyboardButton setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];
    [keyboardButton setRefusesFirstResponder:YES];  /* 練習中に押しても入力欄から離れない */
    [content addSubview:keyboardButton];

    /* キーボード */
    keyboardBox = [[[NSView alloc] initWithFrame:NSMakeRect(20, 0, CONTENT_WIDTH, 210)] autorelease];
    /* macOS 14 以降は既定で入れ物の外にもはみ出して描くため、はみ出さないようにする（10.4 は常にはみ出さない） */
    TCSetBoolIfAvailable(keyboardBox, @"setClipsToBounds:", YES);
    [content addSubview:keyboardBox];
    keyboardView = [[[TCKeyboardView alloc] initWithFrame:NSMakeRect(0, 4, CONTENT_WIDTH, 206)] autorelease];
    [keyboardView setKeyboard:keyboard];
    [keyboardView setAutoresizingMask:NSViewMinYMargin];   /* 入れ物の上端に貼り付ける */
    [keyboardBox addSubview:keyboardView];

    /* 結果とボタン */
    resultField = TCMakeLabel(NSZeroRect, @"");
    [[resultField cell] setWraps:YES];
    [resultField setFont:[NSFont systemFontOfSize:14]];
    [content addSubview:resultField];
    historyButton = TCMakeButton(TCL(TS_HISTORY_BUTTON), self, @selector(showHistory:));
    [content addSubview:historyButton];
    weakButton = TCMakeButton(TCL(TS_WEAK_BUTTON), self, @selector(showWeakAnalysis:));
    [content addSubview:weakButton];

    if ([genrePaths count] == 0) {
        [startButton setEnabled:NO];
        [problemField setStringValue:TCL(TS_NO_BUNDLED_PROBLEMS)];
    }
    [self showIdleKeyboard];
    [self updateKeyboardButton];
    [self measureGenre:[genrePopup indexOfSelectedItem]];
    [self relayout];
}

/* キーボードの表示・非表示 */
- (void)applyKeyboardShown:(BOOL)shown
{
    if (shown == keyboardShown) {
        return;
    }
    keyboardShown = shown;
    [self updateKeyboardButton];
    {
        /*
         * ウィンドウの高さを変えるアニメーションの間、キーボードより上の部品は上端に、
         * 下の部品は下端に貼り付け、入れ物だけを伸び縮みさせる。キーボードだけがせり出して見える。
         */
        NSView *content = [window contentView];
        NSArray *subs = [content subviews];
        float boxTop = (float)NSMaxY([keyboardBox frame]);
        float delta = shown ? 210.0f : -210.0f;
        NSRect f = [window frame];
        unsigned i;

        for (i = 0; i < [subs count]; i++) {
            NSView *v = [subs objectAtIndex:i];
            if (v == keyboardBox) {
                [v setAutoresizingMask:NSViewHeightSizable];
            } else if (NSMinY([v frame]) >= boxTop - 1) {
                [v setAutoresizingMask:NSViewMinYMargin];
            } else {
                [v setAutoresizingMask:NSViewMaxYMargin];
            }
        }
        [content setAutoresizesSubviews:YES];
        f.origin.y -= delta;
        f.size.height += delta;
        [window setFrame:f display:YES animate:YES];
        [content setAutoresizesSubviews:NO];
    }
    [self relayout];
}

/* ▼ は開いている、▶ は閉じている（押すと開く） */
- (void)updateKeyboardButton
{
    [keyboardButton setTitle:keyboardShown ? TCL(TS_KEYBOARD_SHOWN) : TCL(TS_KEYBOARD_HIDDEN)];
}

- (void)toggleKeyboard:(id)sender
{
    [self applyKeyboardShown:!keyboardShown];
    if (history != NULL) {
        tc_history_set_setting(history, "show_keyboard", keyboardShown ? "1" : "0");
    }
}

- (void)setLayout:(tc_kb_layout)layout
{
    keyboard = tc_keyboard_get(layout);
    [keyboardView setKeyboard:keyboard];
    [weakController setKeyboard:keyboard];
    if (history != NULL) {
        tc_history_set_setting(history, "keyboard", tc_keyboard_setting_name(layout));
    }
    if (session != NULL) {
        [self updateKeyboardGuide];
    } else {
        [self showIdleKeyboard];
    }
}

- (void)useJISLayout:(id)sender
{
    [self setLayout:TC_KB_JIS];
}

- (void)useUSLayout:(id)sender
{
    [self setLayout:TC_KB_US];
}

/* 表示言語を保存する。画面を作り直すのは大がかりなので、次回の起動から切り替える */
- (void)chooseLanguage:(const char *)code
{
    tc_lang shown = (strcmp(code, "auto") == 0) ? tc_lang_get() : tc_lang_from_code(code);

    if (strcmp(languageSetting, code) == 0) {
        return;
    }
    strncpy(languageSetting, code, sizeof(languageSetting) - 1);
    languageSetting[sizeof(languageSetting) - 1] = '\0';
    if (history != NULL) {
        tc_history_set_setting(history, "language", code);
    }
    /* 知らせは選んだ言語で出す（読める言語で確かめられるように） */
    NSRunAlertPanel(TCS(tc_str_in(shown, TS_MENU_LANGUAGE)), @"%@", TCS(tc_str_in(shown, TS_OK)), nil, nil,
                    TCS(tc_str_in(shown, TS_LANG_RESTART)));
}

- (void)useLanguageAuto:(id)sender
{
    [self chooseLanguage:"auto"];
}

- (void)useLanguageJapanese:(id)sender
{
    [self chooseLanguage:"ja"];
}

- (void)useLanguageEnglish:(id)sender
{
    [self chooseLanguage:"en"];
}

- (BOOL)validateMenuItem:(NSMenuItem *)item
{
    SEL a = [item action];
    if (a == @selector(useLanguageAuto:)) {
        [item setState:(strcmp(languageSetting, "auto") == 0) ? NSOnState : NSOffState];
    } else if (a == @selector(useLanguageJapanese:)) {
        [item setState:(strcmp(languageSetting, "ja") == 0) ? NSOnState : NSOffState];
    } else if (a == @selector(useLanguageEnglish:)) {
        [item setState:(strcmp(languageSetting, "en") == 0) ? NSOnState : NSOffState];
    } else if (a == @selector(toggleKeyboard:)) {
        [item setState:keyboardShown ? NSOnState : NSOffState];
    } else if (a == @selector(useJISLayout:)) {
        [item setState:(keyboard == tc_keyboard_get(TC_KB_JIS)) ? NSOnState : NSOffState];
    } else if (a == @selector(useUSLayout:)) {
        [item setState:(keyboard == tc_keyboard_get(TC_KB_US)) ? NSOnState : NSOffState];
    }
    return YES;
}

- (void)setControlsRunning:(BOOL)running
{
    [genrePopup setEnabled:!running];
    [practicePopup setEnabled:!running];
    [judgePopup setEnabled:!running];
    [startButton setEnabled:!running];
    [stopButton setEnabled:running];
    [inputView setEditable:running];
}

- (void)releaseSession
{
    if (session != NULL) {
        tc_session_free(session);
        session = NULL;
    }
    if (problemsLoaded) {
        tc_problemset_free(&problems);
        problemsLoaded = NO;
    }
    free(order);
    order = NULL;
    free(weights);
    weights = NULL;
}

/* 出題順を並べ替える（Fisher-Yates） */
static void TCShuffle(size_t *a, size_t n)
{
    size_t i;
    for (i = n; i > 1; i--) {
        size_t j = (size_t)(random() % (long)i);
        size_t t = a[i - 1];
        a[i - 1] = a[j];
        a[j] = t;
    }
}

/* [0, 1) の乱数 */
static double TCRandom01(void)
{
    return (double)(random() & 0x7fffffff) / 2147483648.0;
}

/* 苦手克服の準備: 直近の記録から出題の重みを作り、説明文を返す */
- (NSString *)prepareWeakPractice
{
    tc_weak_report r;
    NSMutableArray *names = [NSMutableArray array];
    size_t i, weak = 0;

    weights = (double *)malloc(problems.count * sizeof(double));
    if (weights == NULL) {
        return @"";
    }
    memset(&r, 0, sizeof(r));
    if (history != NULL) {
        tc_weak_analyze(history, [currentSetId UTF8String], WEAK_DAYS, (int64_t)time(NULL), &r);
    }
    tc_weak_weights(&r, &problems, weights);

    /* 苦手・要練習の文字を誤入力率の高い順に最大 8 個 */
    for (;;) {
        const tc_weak_char *best = NULL;
        for (i = 0; i < r.char_count; i++) {
            const tc_weak_char *c = &r.chars[i];
            NSString *name;
            char buf[8];
            size_t n;
            if (tc_weak_level_of(c->attempts, c->misses) < TC_LEVEL_PRACTICE) {
                continue;
            }
            n = tc_utf8_encode(c->cp, buf);
            buf[n] = '\0';
            name = (c->cp == ' ') ? TCL(TS_SPACE) : TCS(buf);
            if ([names containsObject:name]) {
                continue;
            }
            if (best == NULL || tc_weak_rate(c->attempts, c->misses) > tc_weak_rate(best->attempts, best->misses)) {
                best = c;
            }
        }
        if (best == NULL || [names count] >= 8) {
            break;
        }
        {
            char buf[8];
            size_t n = tc_utf8_encode(best->cp, buf);
            buf[n] = '\0';
            [names addObject:(best->cp == ' ') ? TCL(TS_SPACE) : TCS(buf)];
            weak++;
        }
    }
    tc_weak_report_free(&r);

    if (weak == 0) {
        return TCSF(TS_WEAK_NONE, WEAK_DAYS);
    }
    return TCSF(TS_WEAK_INTRO, WEAK_DAYS, [[names componentsJoinedByString:@" "] UTF8String]);
}

- (void)start:(id)sender
{
    NSInteger g = [genrePopup indexOfSelectedItem];
    NSString *intro = @"";
    tc_status st;
    size_t i, k;

    if (g < 0 || (unsigned)g >= [genrePaths count]) {
        return;
    }
    [self releaseSession];

    st = tc_problemset_load_file(&problems, [[genrePaths objectAtIndex:g] fileSystemRepresentation]);
    if (st != TC_OK) {
        [resultField setStringValue:TCSF(TS_LOAD_FAILED, tc_status_message(st))];
        return;
    }
    problemsLoaded = YES;

    [currentSetId release];
    currentSetId = [[genreSetIds objectAtIndex:g] retain];
    [currentGenre release];
    currentGenre = [[genreNames objectAtIndex:g] retain];
    startedUnix = (int64_t)time(NULL);

    /* 半角文字だけのジャンルは等幅フォントで表示し、キーの案内を出す */
    asciiProblems = YES;
    for (i = 0; i < problems.count && asciiProblems; i++) {
        for (k = 0; k < problems.items[i].len; k++) {
            if (problems.items[i].text[k] >= 0x80) {
                asciiProblems = NO;
                break;
            }
        }
    }

    order = (size_t *)malloc(problems.count * sizeof(size_t));
    if (order == NULL) {
        [self releaseSession];
        return;
    }
    for (i = 0; i < problems.count; i++) {
        order[i] = i;
    }
    TCShuffle(order, problems.count);
    orderPos = 0;
    current = order[0];

    if ([practicePopup indexOfSelectedItem] == TCPracticeWeak) {
        intro = [self prepareWeakPractice];
        if (weights != NULL) {
            current = tc_weak_pick(weights, problems.count, TCRandom01());
        }
    }

    session = tc_session_new([judgePopup indexOfSelectedItem] == TCJudgeFree ? TC_MODE_FREE : TC_MODE_STRICT);
    if (session == NULL) {
        [self releaseSession];
        return;
    }
    if ([practicePopup indexOfSelectedItem] == TCPracticeOneMinute) {
        tc_session_set_time_limit(session, 60000);
    } else if (setHasNotes) {
        /* 説明を読む時間は計測に含めない（1分間測定では止めない） */
        tc_session_set_pause_between(session, 1);
    }
    lastWasMiss = NO;
    tc_session_set_problem(session, problems.items[current].text, problems.items[current].len);

    [reviewItems removeAllObjects];
    [reviewField setStringValue:@""];
    [reviewButton setEnabled:NO];
    [resultField setStringValue:intro];
    [self setControlsRunning:YES];
    [self updateProblemDisplay];
    [self updateInputDisplay];
    [self updateStatus];
    [window makeFirstResponder:inputView];

    timer = [NSTimer scheduledTimerWithTimeInterval:0.1 target:self
                                           selector:@selector(tick:) userInfo:nil repeats:YES];
}

- (void)stop:(id)sender
{
    [self endSession];
}

- (void)tick:(NSTimer *)t
{
    if (session == NULL) {
        return;
    }
    if (tc_session_finished(session, TCNowMs())) {
        [self endSession];
        return;
    }
    [self updateStatus];
}

- (void)nextProblem
{
    if (weights != NULL) {
        /* 苦手克服: 重みに従って選ぶ。同じ問題が続かないようにする */
        size_t prev = current, tries;
        for (tries = 0; tries < 8; tries++) {
            current = tc_weak_pick(weights, problems.count, TCRandom01());
            if (current != prev || problems.count == 1) {
                break;
            }
        }
    } else {
        orderPos++;
        if (orderPos >= problems.count) {
            /* 一巡したら並べ替えて続ける */
            TCShuffle(order, problems.count);
            orderPos = 0;
        }
        current = order[orderPos];
    }
    tc_session_set_problem(session, problems.items[current].text, problems.items[current].len);
    lastWasMiss = NO;
}

/* 入力欄から通知される: IME などで確定した文字列 */
- (void)inputView:(TCInputView *)view didCommitText:(NSString *)text
{
    const char *utf8;
    tc_stats before, after;

    if (session == NULL) {
        return;
    }
    utf8 = [text UTF8String];
    before = tc_session_stats(session);
    if (tc_session_input_utf8(session, utf8, strlen(utf8), TCNowMs()) == TC_ERR_STATE &&
        tc_session_finished(session, TCNowMs())) {
        [self endSession];
        return;
    }
    after = tc_session_stats(session);
    lastWasMiss = (after.misses > before.misses);

    if (tc_session_problem_done(session)) {
        [self noteCompleted:current];
        [self nextProblem];
    }
    [self updateProblemDisplay];
    [self updateInputDisplay];
    [self updateStatus];
}

/* 完了した問題の説明を「直前」の欄に出し、おさらい用に覚えておく */
- (void)noteCompleted:(size_t)idx
{
    const tc_problem *pr = &problems.items[idx];
    NSString *text, *note;
    NSMutableAttributedString *as;
    NSArray *item;
    NSFont *mono;

    if (pr->note == NULL) {
        return;
    }
    text = TCS(pr->utf8);
    note = TCS(pr->note);
    item = [NSArray arrayWithObjects:text, note, nil];
    if (![reviewItems containsObject:item]) {
        [reviewItems addObject:item];
    }
    mono = asciiProblems ? [NSFont fontWithName:@"Monaco" size:12] : nil;
    if (mono == nil) {
        mono = [NSFont boldSystemFontOfSize:13];
    }
    as = [[[NSMutableAttributedString alloc] init] autorelease];
    [as appendAttributedString:[[[NSAttributedString alloc] initWithString:TCL(TS_PREVIOUS)
        attributes:[NSDictionary dictionaryWithObjectsAndKeys:
                    [NSFont systemFontOfSize:12], NSFontAttributeName,
                    [NSColor disabledControlTextColor], NSForegroundColorAttributeName, nil]] autorelease]];
    [as appendAttributedString:[[[NSAttributedString alloc] initWithString:text
        attributes:[NSDictionary dictionaryWithObjectsAndKeys:
                    mono, NSFontAttributeName,
                    [NSColor controlTextColor], NSForegroundColorAttributeName, nil]] autorelease]];
    [as appendAttributedString:[[[NSAttributedString alloc]
        initWithString:[NSString stringWithFormat:TCS("　…　%@"), note]
        attributes:[NSDictionary dictionaryWithObjectsAndKeys:
                    [NSFont systemFontOfSize:13], NSFontAttributeName,
                    [NSColor controlTextColor], NSForegroundColorAttributeName, nil]] autorelease]];
    [reviewField setAttributedStringValue:as];
    [reviewButton setEnabled:YES];
}

/* 今回のおさらい（完了した問題と説明の一覧） */
- (void)showReview:(id)sender
{
    if (reviewController == nil) {
        reviewController = [[TCReviewController alloc] init];
    }
    [reviewController showItems:reviewItems genre:currentGenre];
}

/* 入力欄から通知される: Backspace */
- (void)inputViewDidBackspace:(TCInputView *)view
{
    if (session == NULL) {
        return;
    }
    tc_session_backspace(session, TCNowMs());
    lastWasMiss = NO;
    [self updateProblemDisplay];
    [self updateInputDisplay];
}

/* 問題文の高さに合わせて、説明を問題文のすぐ下に置く（領域の高さは relayout で決める） */
- (void)layoutProblem
{
    NSView *content = [window contentView];
    float top = (float)([content bounds].size.height - PROBLEM_TOP);
    NSSize sz;
    float h, nh = 0;
    NSRect pf, nf;

    if ([[noteField stringValue] length] > 0) {
        sz = [[noteField cell] cellSizeForBounds:NSMakeRect(0, 0, CONTENT_WIDTH, 10000)];
        nh = (float)sz.height;
        if (nh > NOTE_MAX_H) {
            nh = NOTE_MAX_H;
        }
    }
    sz = [[problemField cell] cellSizeForBounds:NSMakeRect(0, 0, CONTENT_WIDTH, 10000)];
    h = (float)sz.height;
    if (h < 28) {
        h = 28;
    }
    if (h > layoutRegion - (nh > 0 ? nh + NOTE_GAP : 0)) {
        h = layoutRegion - (nh > 0 ? nh + NOTE_GAP : 0);
    }
    pf = NSMakeRect(20, top - h, CONTENT_WIDTH, h);
    nf = NSMakeRect(20, top - h - NOTE_GAP - nh, CONTENT_WIDTH, nh);
    if (!NSEqualRects(pf, [problemField frame]) || !NSEqualRects(nf, [noteField frame])) {
        [problemField setFrame:pf];
        [noteField setFrame:nf];
        /* 動かした跡が残らないよう、問題文と説明の領域全体を描き直す */
        [content setNeedsDisplayInRect:NSMakeRect(0, top - layoutRegion - 2,
                                                  [content bounds].size.width, layoutRegion + 4)];
    }
}

/* 問題文: 入力済みは灰色、次に入力する文字は強調、誤入力直後は赤 */
- (void)updateProblemDisplay
{
    const tc_problem *pr;
    NSMutableAttributedString *as;
    NSFont *font;
    NSString *done, *cur, *rest;
    NSDictionary *attrs;
    size_t prefix, n;

    if (session == NULL || !problemsLoaded) {
        return;
    }
    pr = &problems.items[current];
    n = pr->len;
    prefix = tc_session_correct_prefix(session);
    if (prefix > n) {
        prefix = n;
    }

    font = TCProblemFont(asciiProblems, n);

    done = TCStringFromCps(pr->text, prefix);
    cur  = (prefix < n) ? TCStringFromCps(pr->text + prefix, 1) : @"";
    rest = (prefix + 1 < n) ? TCStringFromCps(pr->text + prefix + 1, n - prefix - 1) : @"";

    as = [[[NSMutableAttributedString alloc] init] autorelease];
    attrs = [NSDictionary dictionaryWithObjectsAndKeys:
             font, NSFontAttributeName,
             [NSColor disabledControlTextColor], NSForegroundColorAttributeName, nil];
    [as appendAttributedString:[[[NSAttributedString alloc] initWithString:done attributes:attrs] autorelease]];

    attrs = [NSDictionary dictionaryWithObjectsAndKeys:
             font, NSFontAttributeName,
             [NSColor blackColor], NSForegroundColorAttributeName,
             (lastWasMiss ? [NSColor colorWithCalibratedRed:1.0 green:0.6 blue:0.6 alpha:1.0]
                          : [NSColor colorWithCalibratedRed:1.0 green:0.9 blue:0.4 alpha:1.0]),
             NSBackgroundColorAttributeName,
             [NSNumber numberWithInt:NSUnderlineStyleSingle], NSUnderlineStyleAttributeName, nil];
    [as appendAttributedString:[[[NSAttributedString alloc] initWithString:cur attributes:attrs] autorelease]];

    attrs = [NSDictionary dictionaryWithObjectsAndKeys:
             font, NSFontAttributeName,
             [NSColor controlTextColor], NSForegroundColorAttributeName, nil];
    [as appendAttributedString:[[[NSAttributedString alloc] initWithString:rest attributes:attrs] autorelease]];

    [problemField setAttributedStringValue:as];
    [noteField setStringValue:(pr->note != NULL) ? TCS(pr->note) : @""];
    [self layoutProblem];
    [self updateKeyboardGuide];
}

/* 次に押すキーを案内する（半角の問題だけ。日本語は IME の打ち方が人によって違うため案内しない） */
- (void)updateKeyboardGuide
{
    const tc_problem *pr;
    size_t len = 0, prefix;

    if (session == NULL || !problemsLoaded) {
        return;
    }
    if (!asciiProblems) {
        [keyboardView showGuideForChar:0];
        [keyboardView setCaption:TCL(TS_KB_CAPTION_JAPANESE)];
        return;
    }
    pr = &problems.items[current];
    tc_session_typed(session, &len);
    prefix = tc_session_correct_prefix(session);
    if (len > prefix) {
        /* 「誤入力も残す」で誤りが残っている */
        [keyboardView showGuideForChar:0];
        [keyboardView setCaption:TCL(TS_KB_CAPTION_ERROR)];
        return;
    }
    [keyboardView showGuideForChar:(prefix < pr->len) ? pr->text[prefix] : 0];
}

/* 練習していないとき: 指の色分けだけを表示 */
- (void)showIdleKeyboard
{
    [keyboardView showGuideForChar:0];
    [keyboardView setCaption:TCL(TS_KB_CAPTION_IDLE)];
}

/* 練習の終了後: 今回誤入力のあったキーを表示 */
- (void)showSessionKeyboard
{
    const tc_event *ev;
    size_t count = 0, i, n = keyboard->count;
    int *att, *mis;
    unsigned char *lv;
    NSMutableArray *texts;
    int total = 0;

    if (session == NULL || !asciiProblems) {
        [self showIdleKeyboard];
        return;
    }
    att = (int *)calloc(n, sizeof(int));
    mis = (int *)calloc(n, sizeof(int));
    lv = (unsigned char *)calloc(n, 1);
    if (att == NULL || mis == NULL || lv == NULL) {
        free(att);
        free(mis);
        free(lv);
        [self showIdleKeyboard];
        return;
    }
    ev = tc_session_events(session, &count);
    for (i = 0; i < count; i++) {
        size_t key;
        int shift;
        if (ev[i].kind == TC_EV_CHAR && ev[i].expected != 0 &&
            tc_keyboard_lookup(keyboard, ev[i].expected, &key, &shift)) {
            att[key]++;
            if (!ev[i].correct) {
                mis[key]++;
                total++;
            }
        }
    }
    texts = [NSMutableArray arrayWithCapacity:n];
    for (i = 0; i < n; i++) {
        lv[i] = (unsigned char)(mis[i] > 0 ? TC_LEVEL_WEAK : att[i] > 0 ? TC_LEVEL_GOOD : TC_LEVEL_NODATA);
        if (mis[i] > 0) {
            [texts addObject:[NSString stringWithFormat:@"x%d", mis[i]]];
        } else {
            [texts addObject:[NSNull null]];
        }
    }
    [keyboardView showLevels:lv texts:texts legend:NO];
    if (total > 0) {
        [keyboardView setCaption:TCL(TS_KB_CAPTION_MISSES)];
    } else {
        [keyboardView setCaption:TCL(TS_KB_CAPTION_NO_MISSES)];
    }
    free(att);
    free(mis);
    free(lv);
}

/* 入力欄の内容を共通コアの状態に合わせる（誤入力は赤） */
- (void)updateInputDisplay
{
    const uint32_t *typed;
    size_t len, i;
    const tc_problem *pr;
    NSTextStorage *ts;
    NSFont *font;
    NSString *s;

    if (session == NULL) {
        [inputView setString:@""];
        return;
    }
    pr = &problems.items[current];
    typed = tc_session_typed(session, &len);
    s = TCStringFromCps(typed, len);

    font = asciiProblems ? [NSFont fontWithName:@"Monaco" size:18] : [NSFont systemFontOfSize:18];
    if (font == nil) {
        font = [NSFont systemFontOfSize:18];
    }

    ts = [inputView textStorage];
    [ts beginEditing];
    [ts replaceCharactersInRange:NSMakeRange(0, [ts length]) withString:s];
    [ts setAttributes:[NSDictionary dictionaryWithObjectsAndKeys:
                       font, NSFontAttributeName,
                       [NSColor textColor], NSForegroundColorAttributeName, nil]
                range:NSMakeRange(0, [ts length])];
    /* 位置ごとに比較し、誤っている文字を赤にする（UTF-16 の位置に変換しながら進める） */
    {
        NSUInteger u16 = 0;
        for (i = 0; i < len; i++) {
            NSUInteger w = (typed[i] >= 0x10000) ? 2 : 1;
            if (i >= pr->len || typed[i] != pr->text[i]) {
                [ts addAttribute:NSForegroundColorAttributeName value:[NSColor redColor]
                           range:NSMakeRange(u16, w)];
            }
            u16 += w;
        }
    }
    [ts endEditing];
    [inputView setSelectedRange:NSMakeRange([ts length], 0)];
    [inputView setTypingAttributes:[NSDictionary dictionaryWithObjectsAndKeys:
                                    font, NSFontAttributeName,
                                    [NSColor textColor], NSForegroundColorAttributeName, nil]];
}

- (void)updateStatus
{
    tc_stats st;
    NSString *timeText;
    uint32_t limit, elapsed;

    if (session == NULL) {
        return;
    }
    st = tc_session_stats(session);
    limit = tc_session_time_limit(session);

    elapsed = tc_session_elapsed_ms(session, TCNowMs());

    if (st.attempts == 0 && st.corrections == 0) {
        timeText = TCL(TS_TIME_WAITING);
    } else if (tc_session_paused(session, TCNowMs())) {
        timeText = TCSF(TS_TIME_PAUSED, (double)elapsed / 1000.0);
    } else if (limit != 0) {
        /* 表示用の残り時間。終了判定は共通コアが行う */
        timeText = TCSF(TS_TIME_LEFT, (double)(limit > elapsed ? limit - elapsed : 0) / 1000.0);
    } else {
        timeText = TCSF(TS_TIME_ELAPSED, (double)elapsed / 1000.0);
    }
    [statusField setStringValue:TCSF(TS_STATUS_LINE, [timeText UTF8String], (unsigned)st.completed, (unsigned)st.misses)];
}

- (void)endSession
{
    tc_stats st;
    double speed, acc;
    NSString *speedText, *accText, *historyText;

    [timer invalidate];
    timer = nil;
    if (session == NULL) {
        return;
    }
    tc_session_finish(session, TCNowMs());
    st = tc_session_stats(session);
    speed = tc_stats_speed_cpm(&st);
    acc = tc_stats_accuracy(&st);
    historyText = [self saveHistory];
    [historyController reloadIfVisible];
    [weakController reloadIfVisible];
    [self showSessionKeyboard];

    speedText = (speed < 0) ? TCL(TS_NOT_ENOUGH_DATA) : TCSF(TS_SPEED_CPM, speed);
    accText = (acc < 0) ? TCL(TS_NOT_ENOUGH_DATA) : [NSString stringWithFormat:@"%.1f %%", acc];

    [resultField setStringValue:TCSF(TS_RESULT,
        [speedText UTF8String], [accText UTF8String],
        (unsigned)st.correct_chars, (unsigned)st.completed, (unsigned)st.misses,
        (unsigned)st.corrections, (double)st.elapsed_ms / 1000.0, [historyText UTF8String])];
    [statusField setStringValue:TCL(TS_FINISHED)];

    [self releaseSession];
    [inputView setString:@""];
    [problemField setStringValue:TCL(TS_PROMPT_START)];
    [noteField setStringValue:@""];
    [self layoutProblem];
    [self setControlsRunning:NO];
    [window makeFirstResponder:nil];
}

@end
