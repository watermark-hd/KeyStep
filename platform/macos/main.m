/*
 * main.m - Mac 版の起動処理
 *
 * nib を使わずにメニューとウィンドウをコードで作る。
 * Xcode のバージョンによる nib 形式の違いを避け、10.4 と最新の macOS で同じソースを使うため。
 */
#import <Cocoa/Cocoa.h>
#import "TCController.h"
#import "TCStrings.h"

#include "tc_version.h"

@interface TCAppDelegate : NSObject
{
    TCController *controller;
}
@end

@implementation TCAppDelegate

- (void)applicationDidFinishLaunching:(NSNotification *)note
{
    controller = [[TCController alloc] init];
    [controller showWindow];
    /* 動作確認用: 起動引数 -TCShowHistoryAtLaunch YES で履歴ウィンドウを開く */
    if ([[NSUserDefaults standardUserDefaults] boolForKey:@"TCShowHistoryAtLaunch"]) {
        [controller showHistory:nil];
    }
    /* 動作確認用: 起動引数 -TCShowWeakAtLaunch YES で苦手分析ウィンドウを開く */
    if ([[NSUserDefaults standardUserDefaults] boolForKey:@"TCShowWeakAtLaunch"]) {
        [controller showWeakAnalysis:nil];
    }
    [NSApp activateIgnoringOtherApps:YES];
}

/* 「KeyStep について」。標準の画面に作者とサイトを加える（サイトはクリックで開ける） */
- (void)showAbout:(id)sender
{
    NSString *url = TCS(TC_APP_URL);
    NSMutableAttributedString *credits = [[[NSMutableAttributedString alloc] init] autorelease];
    NSMutableParagraphStyle *center = [[[NSMutableParagraphStyle alloc] init] autorelease];
    NSFont *font = [NSFont systemFontOfSize:11];
    NSAttributedString *part;

    [center setAlignment:NSCenterTextAlignment];
    part = [[[NSAttributedString alloc]
             initWithString:[NSString stringWithFormat:TCS("作者：%@\n"), TCS(TC_APP_AUTHOR)]
                 attributes:[NSDictionary dictionaryWithObjectsAndKeys:
                     font, NSFontAttributeName, center, NSParagraphStyleAttributeName, nil]] autorelease];
    [credits appendAttributedString:part];
    part = [[[NSAttributedString alloc]
             initWithString:url
                 attributes:[NSDictionary dictionaryWithObjectsAndKeys:
                     font, NSFontAttributeName, center, NSParagraphStyleAttributeName,
                     [NSURL URLWithString:url], NSLinkAttributeName, nil]] autorelease];
    [credits appendAttributedString:part];

    [NSApp orderFrontStandardAboutPanelWithOptions:
        [NSDictionary dictionaryWithObjectsAndKeys:credits, @"Credits", nil]];
    [NSApp activateIgnoringOtherApps:YES];
}

/* 「練習」メニューの項目はメインウィンドウの制御に渡す */
- (void)showHistory:(id)sender
{
    [controller showHistory:sender];
}

- (void)showWeakAnalysis:(id)sender
{
    [controller showWeakAnalysis:sender];
}

- (void)toggleKeyboard:(id)sender
{
    [controller toggleKeyboard:sender];
}

- (void)useJISLayout:(id)sender
{
    [controller useJISLayout:sender];
}

- (void)useUSLayout:(id)sender
{
    [controller useUSLayout:sender];
}

- (void)showAddProblem:(id)sender
{
    [controller showAddProblem:sender];
}

- (void)openUserProblemFolder:(id)sender
{
    [controller openUserProblemFolder:sender];
}

- (BOOL)validateMenuItem:(NSMenuItem *)item
{
    return (controller != nil) ? [controller validateMenuItem:item] : YES;
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app
{
    return YES;
}

- (void)dealloc
{
    [controller release];
    [super dealloc];
}

@end

/* アプリケーションメニューと編集メニュー（IME・コピー操作に必要）を作る */
static void TCBuildMenu(void)
{
    NSMenu *mainMenu = [[[NSMenu alloc] initWithTitle:@""] autorelease];
    NSMenuItem *item;
    NSMenu *appMenu, *editMenu;
    NSString *appName = @"KeyStep";

    /* アプリケーションメニュー */
    item = [[[NSMenuItem alloc] initWithTitle:@"" action:NULL keyEquivalent:@""] autorelease];
    appMenu = [[[NSMenu alloc] initWithTitle:appName] autorelease];
    [appMenu addItemWithTitle:[NSString stringWithFormat:TCS("%@ について"), appName]
                       action:@selector(showAbout:) keyEquivalent:@""];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:[NSString stringWithFormat:TCS("%@ を隠す"), appName]
                       action:@selector(hide:) keyEquivalent:@"h"];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:[NSString stringWithFormat:TCS("%@ を終了"), appName]
                       action:@selector(terminate:) keyEquivalent:@"q"];
    [item setSubmenu:appMenu];
    [mainMenu addItem:item];
    /* 10.4 では setAppleMenu: を呼ばないとアプリケーションメニューとして扱われない */
    if ([NSApp respondsToSelector:NSSelectorFromString(@"setAppleMenu:")]) {
        [NSApp performSelector:NSSelectorFromString(@"setAppleMenu:") withObject:appMenu];
    }

    /* 編集メニュー（貼り付けは入力欄側で無効にしている） */
    item = [[[NSMenuItem alloc] initWithTitle:@"" action:NULL keyEquivalent:@""] autorelease];
    editMenu = [[[NSMenu alloc] initWithTitle:TCS("編集")] autorelease];
    [editMenu addItemWithTitle:TCS("コピー") action:@selector(copy:) keyEquivalent:@"c"];
    [editMenu addItemWithTitle:TCS("すべてを選択") action:@selector(selectAll:) keyEquivalent:@"a"];
    [item setSubmenu:editMenu];
    [mainMenu addItem:item];

    /* 練習メニュー */
    item = [[[NSMenuItem alloc] initWithTitle:@"" action:NULL keyEquivalent:@""] autorelease];
    editMenu = [[[NSMenu alloc] initWithTitle:TCS("練習")] autorelease];
    [editMenu addItemWithTitle:TCS("履歴を表示") action:@selector(showHistory:) keyEquivalent:@"y"];
    [editMenu addItemWithTitle:TCS("苦手分析を表示") action:@selector(showWeakAnalysis:) keyEquivalent:@"j"];
    [editMenu addItem:[NSMenuItem separatorItem]];
    [editMenu addItemWithTitle:TCS("キーボードを表示") action:@selector(toggleKeyboard:) keyEquivalent:@"k"];
    [editMenu addItemWithTitle:TCS("JIS 配列") action:@selector(useJISLayout:) keyEquivalent:@""];
    [editMenu addItemWithTitle:TCS("US 配列") action:@selector(useUSLayout:) keyEquivalent:@""];
    [editMenu addItem:[NSMenuItem separatorItem]];
    [editMenu addItemWithTitle:TCS("問題を追加…") action:@selector(showAddProblem:) keyEquivalent:@"n"];
    [editMenu addItemWithTitle:TCS("自分の問題フォルダを開く") action:@selector(openUserProblemFolder:) keyEquivalent:@""];
    [item setSubmenu:editMenu];
    [mainMenu addItem:item];

    [NSApp setMainMenu:mainMenu];
}

int main(int argc, char *argv[])
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    TCAppDelegate *delegate;

    [NSApplication sharedApplication];
    TCBuildMenu();
    delegate = [[TCAppDelegate alloc] init];
    [NSApp setDelegate:(id)delegate];  /* 10.6 以降の型チェックを避ける */
    [NSApp run];

    [delegate release];
    [pool release];
    return 0;
}
