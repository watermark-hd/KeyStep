/*
 * TCAddProblemController.m - 自分で問題を追加するウィンドウ
 *
 * 自作の問題は ~/Library/Application Support/TypingApp/problems/ に、付属の問題と同じ形式の
 * TXT（1行に1問、説明はタブで区切る）で保存する。テキストエディタで直接編集してもよい。
 */
#import "TCAddProblemController.h"
#import "TCController.h"
#import "TCStrings.h"

#include "tc_problemset.h"

static NSTextField *TCLabelAt(NSView *v, NSRect r, NSString *text)
{
    NSTextField *f = [[[NSTextField alloc] initWithFrame:r] autorelease];
    [f setStringValue:text];
    [f setEditable:NO];
    [f setSelectable:NO];
    [f setBezeled:NO];
    [f setDrawsBackground:NO];
    [v addSubview:f];
    return f;
}

static NSButton *TCButtonAt(NSView *v, NSRect r, NSString *title, id target, SEL action)
{
    NSButton *b = [[[NSButton alloc] initWithFrame:r] autorelease];
    [b setTitle:title];
    [b setBezelStyle:NSRoundedBezelStyle];
    [b setTarget:target];
    [b setAction:action];
    [v addSubview:b];
    return b;
}

@interface TCAddProblemController (Private)
- (void)buildWindow;
- (void)reloadFiles:(NSString *)selectPath;
- (void)genreChanged:(id)sender;
- (void)add:(id)sender;
- (void)openFolder:(id)sender;
- (void)importFile:(id)sender;
- (void)setStatus:(NSString *)text ok:(BOOL)ok;
@end

@implementation TCAddProblemController

- (id)initWithOwner:(TCController *)c
{
    self = [super init];
    if (self != nil) {
        owner = c;
        [self buildWindow];
    }
    return self;
}

- (void)dealloc
{
    [files release];
    [window release];
    [super dealloc];
}

- (void)buildWindow
{
    NSView *v;
    NSTextField *guide;

    window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 600, 350)
                                         styleMask:(NSTitledWindowMask | NSClosableWindowMask)
                                           backing:NSBackingStoreBuffered
                                             defer:YES];
    [window setTitle:TCL(TS_ADD_TITLE)];
    [window setReleasedWhenClosed:NO];
    v = [window contentView];

    TCLabelAt(v, NSMakeRect(20, 308, 80, 20), TCL(TS_LABEL_GENRE));
    genrePopup = [[[NSPopUpButton alloc] initWithFrame:NSMakeRect(100, 302, 250, 26) pullsDown:NO] autorelease];
    [genrePopup setTarget:self];
    [genrePopup setAction:@selector(genreChanged:)];
    [v addSubview:genrePopup];

    TCLabelAt(v, NSMakeRect(360, 308, 50, 20), TCL(TS_ADD_NAME));
    nameField = [[[NSTextField alloc] initWithFrame:NSMakeRect(410, 306, 170, 22)] autorelease];
    [v addSubview:nameField];

    TCLabelAt(v, NSMakeRect(20, 266, 80, 20), TCL(TS_ADD_TEXT));
    problemField = [[[NSTextField alloc] initWithFrame:NSMakeRect(100, 264, 480, 24)] autorelease];
    [problemField setFont:[NSFont systemFontOfSize:15]];
    [v addSubview:problemField];

    TCLabelAt(v, NSMakeRect(20, 230, 80, 20), TCL(TS_NOTE));
    noteField = [[[NSTextField alloc] initWithFrame:NSMakeRect(100, 228, 480, 22)] autorelease];
    [v addSubview:noteField];
    TCLabelAt(v, NSMakeRect(100, 206, 480, 18), TCL(TS_ADD_NOTE_HINT))
        ;

    TCButtonAt(v, NSMakeRect(474, 166, 112, 32), TCL(TS_ADD_BUTTON), self, @selector(add:));
    statusField = TCLabelAt(v, NSMakeRect(20, 174, 450, 20), @"");
    [statusField setTextColor:[NSColor colorWithCalibratedRed:0.1f green:0.45f blue:0.2f alpha:1.0f]];

    guide = TCLabelAt(v, NSMakeRect(20, 50, 560, 112),
        TCL(TS_ADD_HELP_MAC));
    [[guide cell] setWraps:YES];
    [guide setFont:[NSFont systemFontOfSize:11]];
    [guide setTextColor:[NSColor disabledControlTextColor]];

    TCButtonAt(v, NSMakeRect(14, 12, 220, 32), TCL(TS_ADD_IMPORT), self, @selector(importFile:));
    TCButtonAt(v, NSMakeRect(234, 12, 200, 32), TCL(TS_ADD_OPEN_FOLDER), self, @selector(openFolder:));
}

/* 自作の問題TXTを探してポップアップを作り直す */
- (void)reloadFiles:(NSString *)selectPath
{
    NSString *dir = [owner userProblemDir];
    NSArray *names = [[[NSFileManager defaultManager] directoryContentsAtPath:dir]
                      sortedArrayUsingSelector:@selector(compare:)];
    NSMutableArray *list = [NSMutableArray array];
    unsigned i;

    /* selectPath は files の要素のことがあるため、files を解放する前に保持しておく */
    [[selectPath retain] autorelease];
    [genrePopup removeAllItems];
    for (i = 0; i < [names count]; i++) {
        NSString *n = [names objectAtIndex:i];
        if ([[[n pathExtension] lowercaseString] isEqualToString:@"txt"] && ![n hasPrefix:@"."]) {
            [list addObject:[dir stringByAppendingPathComponent:n]];
            [genrePopup addItemWithTitle:[[n stringByDeletingPathExtension] precomposedStringWithCanonicalMapping]];
        }
    }
    [genrePopup addItemWithTitle:TCL(TS_ADD_NEW_GENRE)];
    [files release];
    files = [list retain];
    if (selectPath != nil && [files indexOfObject:selectPath] != NSNotFound) {
        [genrePopup selectItemAtIndex:(NSInteger)[files indexOfObject:selectPath]];
    } else {
        [genrePopup selectItemAtIndex:0];
    }
    [self genreChanged:nil];
}

- (void)genreChanged:(id)sender
{
    BOOL isNew = ((NSUInteger)[genrePopup indexOfSelectedItem] >= [files count]);
    [nameField setEnabled:isNew];
    if (!isNew) {
        [nameField setStringValue:@""];
    }
}

- (void)showWindow
{
    [self reloadFiles:nil];
    [statusField setStringValue:@""];
    if (![window isVisible]) {
        [window center];
    }
    [window makeKeyAndOrderFront:nil];
    [window makeFirstResponder:([nameField isEnabled] ? nameField : problemField)];
}

/* ファイル名に使えない文字を取り除く */
static NSString *TCSafeFileName(NSString *name)
{
    NSMutableString *s = [NSMutableString stringWithString:
        [name stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]]];
    [s replaceOccurrencesOfString:@"/" withString:@"_" options:0 range:NSMakeRange(0, [s length])];
    [s replaceOccurrencesOfString:@":" withString:@"_" options:0 range:NSMakeRange(0, [s length])];
    while ([s hasPrefix:@"."]) {
        [s deleteCharactersInRange:NSMakeRange(0, 1)];
    }
    return s;
}

/* 状態の表示（成功は緑、うまくいかなかったときは赤） */
- (void)setStatus:(NSString *)text ok:(BOOL)ok
{
    [statusField setTextColor:ok ? [NSColor colorWithCalibratedRed:0.1f green:0.55f blue:0.2f alpha:1.0f]
                                 : [NSColor colorWithCalibratedRed:0.85f green:0.15f blue:0.15f alpha:1.0f]];
    [statusField setStringValue:text];
}

- (void)add:(id)sender
{
    NSString *problem = [problemField stringValue];
    NSString *note = [[noteField stringValue] stringByTrimmingCharactersInSet:
                      [NSCharacterSet whitespaceAndNewlineCharacterSet]];
    NSInteger idx = [genrePopup indexOfSelectedItem];
    NSString *path, *dir = [owner userProblemDir];
    tc_problemset ps;
    tc_status st;
    size_t i, count = 0;

    /* 問題文の前後の空白は打ちにくいので取り除く（途中の空白はそのまま） */
    problem = [problem stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    problem = [problem precomposedStringWithCanonicalMapping];
    note = [note precomposedStringWithCanonicalMapping];

    if (dir == nil) {
        [self setStatus:TCL(TS_ADD_NO_DIR) ok:NO];
        return;
    }
    if (idx < 0 || (NSUInteger)idx >= [files count]) {
        NSString *name = TCSafeFileName([nameField stringValue]);
        if ([name length] == 0) {
            [self setStatus:TCL(TS_ADD_NEED_NAME) ok:NO];
            [window makeFirstResponder:nameField];
            return;
        }
        path = [dir stringByAppendingPathComponent:[name stringByAppendingPathExtension:@"txt"]];
    } else {
        path = [files objectAtIndex:(NSUInteger)idx];
    }
    if ([problem length] == 0) {
        [self setStatus:TCL(TS_ADD_NEED_TEXT) ok:NO];
        [window makeFirstResponder:problemField];
        return;
    }
    if ([problem rangeOfString:@"\t"].location != NSNotFound) {
        [self setStatus:TCL(TS_ADD_NO_TAB) ok:NO];
        return;
    }

    /* 同じ問題がすでにあれば追加しない */
    if (tc_problemset_load_file(&ps, [path fileSystemRepresentation]) == TC_OK) {
        for (i = 0; i < ps.count; i++) {
            if (strcmp(ps.items[i].utf8, [problem UTF8String]) == 0) {
                tc_problemset_free(&ps);
                [self setStatus:TCL(TS_ADD_EXISTS) ok:NO];
                return;
            }
        }
        count = ps.count;
        tc_problemset_free(&ps);
    }

    st = tc_problemset_append([path fileSystemRepresentation], [problem UTF8String],
                              ([note length] > 0) ? [note UTF8String] : NULL);
    if (st != TC_OK) {
        [self setStatus:TCSF(TS_ADD_FAILED, tc_status_message(st)) ok:NO];
        return;
    }
    [self setStatus:TCSF(TS_ADD_DONE, (unsigned)(count + 1)) ok:YES];
    [problemField setStringValue:@""];
    [noteField setStringValue:@""];
    [self reloadFiles:path];
    [window makeFirstResponder:problemField];
    [owner reloadGenresSelecting:nil];
}

/* 読み込むファイルを選ばせる。キャンセルなら nil */
static NSString *TCAskOpenPath(void)
{
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    [panel setCanChooseDirectories:NO];
    [panel setAllowsMultipleSelection:NO];
    [panel setAllowedFileTypes:[NSArray arrayWithObjects:@"txt", @"TXT", nil]];
    if ([panel runModal] != NSOKButton) {
        return nil;
    }
    if ([panel respondsToSelector:@selector(URLs)]) {
        /* 10.6 以降 */
        NSArray *urls = [panel performSelector:@selector(URLs)];
        return ([urls count] > 0) ? [[urls objectAtIndex:0] path] : nil;
    }
    return ([[panel filenames] count] > 0) ? [[panel filenames] objectAtIndex:0] : nil;
}

/*
 * 文字コードを判別して文字列にする。BOM 付き UTF-16、UTF-8、それ以外は Shift_JIS とみなす
 * （Windows で作ったファイルのため、Windows の拡張文字を含む Shift_JIS を先に試す）。
 */
static NSString *TCDecodeText(NSData *data, NSString **enc)
{
    const unsigned char *b = (const unsigned char *)[data bytes];
    NSUInteger len = [data length];
    NSString *s;

    if (len >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (b[0] == 0xFE && b[1] == 0xFF))) {
        *enc = @"UTF-16";
        return [[[NSString alloc] initWithData:data encoding:NSUnicodeStringEncoding] autorelease];
    }
    s = [[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] autorelease];
    if (s != nil) {
        *enc = @"UTF-8";
        return s;
    }
    *enc = @"Shift_JIS";
    s = [[[NSString alloc] initWithData:data
                               encoding:CFStringConvertEncodingToNSStringEncoding(kCFStringEncodingDOSJapanese)]
         autorelease];
    if (s == nil) {
        s = [[[NSString alloc] initWithData:data encoding:NSShiftJISStringEncoding] autorelease];
    }
    return s;
}

/*
 * TXTファイルの問題をまとめて取り込む。
 * ジャンルで既存のジャンルを選んでいればそこへ追加し、「新しいジャンルを作る」なら
 * 名前の欄（空ならファイル名）のジャンルを作る。同じ名前があれば確かめてから追加する。
 */
- (void)importFile:(id)sender
{
    NSString *src, *text, *enc = @"", *path, *dir = [owner userProblemDir], *genre;
    NSData *data;
    NSInteger idx = [genrePopup indexOfSelectedItem];
    const char *utf8;
    size_t added = 0, skipped = 0;
    tc_status st;

    if (dir == nil) {
        [self setStatus:TCL(TS_ADD_NO_DIR) ok:NO];
        return;
    }
    src = TCAskOpenPath();
    if (src == nil) {
        return;
    }
    data = [NSData dataWithContentsOfFile:src];
    if (data == nil) {
        [self setStatus:TCL(TS_ADD_READ_FAILED) ok:NO];
        return;
    }
    if ([data length] > 8 * 1024 * 1024) {
        [self setStatus:TCL(TS_ADD_TOO_BIG) ok:NO];
        return;
    }
    text = TCDecodeText(data, &enc);
    if (text == nil) {
        [self setStatus:TCL(TS_ADD_ENCODING) ok:NO];
        return;
    }
    text = [text precomposedStringWithCanonicalMapping];

    if (idx >= 0 && (NSUInteger)idx < [files count]) {
        path = [files objectAtIndex:(NSUInteger)idx];
    } else {
        NSString *name = TCSafeFileName([nameField stringValue]);
        if ([name length] == 0) {
            name = TCSafeFileName([[[src lastPathComponent] stringByDeletingPathExtension]
                                   precomposedStringWithCanonicalMapping]);
        }
        if ([name length] == 0) {
            [self setStatus:TCL(TS_ADD_NEED_NAME) ok:NO];
            return;
        }
        path = [dir stringByAppendingPathComponent:[name stringByAppendingPathExtension:@"txt"]];
        if ([[NSFileManager defaultManager] fileExistsAtPath:path]) {
            NSAlert *alert = [NSAlert alertWithMessageText:
                                  TCSF(TS_ADD_GENRE_EXISTS, [name UTF8String])
                                             defaultButton:TCL(TS_ADD_DO_ADD)
                                           alternateButton:TCL(TS_CANCEL)
                                               otherButton:nil
                                 informativeTextWithFormat:@"%@", TCL(TS_ADD_GENRE_EXISTS_INFO)];
            if ([alert runModal] != NSAlertDefaultReturn) {
                return;
            }
        }
    }

    utf8 = [text UTF8String];
    st = tc_problemset_import([path fileSystemRepresentation], utf8, strlen(utf8), &added, &skipped);
    genre = [[[path lastPathComponent] stringByDeletingPathExtension] precomposedStringWithCanonicalMapping];
    if (st == TC_OK) {
        if (skipped > 0) {
            [self setStatus:TCSF(TS_IMPORT_DONE_SKIP,
                [genre UTF8String], (unsigned)added, [enc UTF8String], (unsigned)skipped) ok:YES];
        } else {
            [self setStatus:TCSF(TS_IMPORT_DONE,
                [genre UTF8String], (unsigned)added, [enc UTF8String]) ok:YES];
        }
        [nameField setStringValue:@""];
        [self reloadFiles:path];
        [owner reloadGenresSelecting:nil];
    } else if (st == TC_ERR_EMPTY) {
        if (skipped > 0) {
            [self setStatus:TCSF(TS_IMPORT_NONE_DUP, (unsigned)skipped) ok:NO];
        } else {
            [self setStatus:TCL(TS_IMPORT_NONE_EMPTY) ok:NO];
        }
    } else {
        [self setStatus:TCSF(TS_IMPORT_FAILED, tc_status_message(st)) ok:NO];
    }
}

- (void)openFolder:(id)sender
{
    [owner openUserProblemFolder:sender];
}

@end
