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
- (void)createController;
@end

@implementation TCAppDelegate

/* メイン画面を作る。保存した表示言語をここで読むので、メニューより先に呼ぶ */
- (void)createController
{
    controller = [[TCController alloc] init];
}

- (void)applicationDidFinishLaunching:(NSNotification *)note
{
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
             initWithString:TCSF(TS_ABOUT_AUTHOR, TC_APP_AUTHOR)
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

- (void)useLanguageAuto:(id)sender
{
    [controller useLanguageAuto:sender];
}

- (void)useLanguageJapanese:(id)sender
{
    [controller useLanguageJapanese:sender];
}

- (void)useLanguageEnglish:(id)sender
{
    [controller useLanguageEnglish:sender];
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

/*
 * 表示言語を決める。起動引数・設定の TCLanguage（ja / en）があればそれを使い、
 * なければ OS の言語設定（AppleLanguages の先頭）に合わせる。
 * 「表示言語」メニューで選んだ言語は、この後 TCController の loadSettings で反映する。
 * 例: open KeyStep.app --args -TCLanguage en
 * AppleLanguages は 10.4 から使える（NSLocale preferredLanguages は 10.5 以降）。
 */
static void TCSetupLanguage(void)
{
    NSUserDefaults *d = [NSUserDefaults standardUserDefaults];
    NSString *code = [d stringForKey:@"TCLanguage"];

    if (code == nil) {
        NSArray *langs = [d arrayForKey:@"AppleLanguages"];
        if ([langs count] > 0 && [[langs objectAtIndex:0] isKindOfClass:[NSString class]]) {
            code = [langs objectAtIndex:0];
        }
    }
    tc_lang_set(tc_lang_from_code((code != nil) ? [code UTF8String] : NULL));
}

/* アプリケーションメニューと編集メニュー（IME・コピー操作に必要）を作る */
static void TCBuildMenu(void)
{
    NSMenu *mainMenu = [[[NSMenu alloc] initWithTitle:@""] autorelease];
    NSMenuItem *item;
    NSMenu *appMenu, *editMenu, *langMenu;
    NSString *appName = @"KeyStep";

    /* アプリケーションメニュー */
    item = [[[NSMenuItem alloc] initWithTitle:@"" action:NULL keyEquivalent:@""] autorelease];
    appMenu = [[[NSMenu alloc] initWithTitle:appName] autorelease];
    [appMenu addItemWithTitle:TCSF(TS_MENU_ABOUT, [appName UTF8String])
                       action:@selector(showAbout:) keyEquivalent:@""];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:TCSF(TS_MENU_HIDE, [appName UTF8String])
                       action:@selector(hide:) keyEquivalent:@"h"];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:TCSF(TS_MENU_QUIT, [appName UTF8String])
                       action:@selector(terminate:) keyEquivalent:@"q"];
    [item setSubmenu:appMenu];
    [mainMenu addItem:item];
    /* 10.4 では setAppleMenu: を呼ばないとアプリケーションメニューとして扱われない */
    if ([NSApp respondsToSelector:NSSelectorFromString(@"setAppleMenu:")]) {
        [NSApp performSelector:NSSelectorFromString(@"setAppleMenu:") withObject:appMenu];
    }

    /* 編集メニュー（貼り付けは入力欄側で無効にしている） */
    item = [[[NSMenuItem alloc] initWithTitle:@"" action:NULL keyEquivalent:@""] autorelease];
    editMenu = [[[NSMenu alloc] initWithTitle:TCL(TS_MENU_EDIT)] autorelease];
    [editMenu addItemWithTitle:TCL(TS_MENU_COPY) action:@selector(copy:) keyEquivalent:@"c"];
    [editMenu addItemWithTitle:TCL(TS_MENU_SELECT_ALL) action:@selector(selectAll:) keyEquivalent:@"a"];
    [item setSubmenu:editMenu];
    [mainMenu addItem:item];

    /* 練習メニュー */
    item = [[[NSMenuItem alloc] initWithTitle:@"" action:NULL keyEquivalent:@""] autorelease];
    editMenu = [[[NSMenu alloc] initWithTitle:TCL(TS_MENU_PRACTICE)] autorelease];
    [editMenu addItemWithTitle:TCL(TS_MENU_SHOW_HISTORY) action:@selector(showHistory:) keyEquivalent:@"y"];
    [editMenu addItemWithTitle:TCL(TS_MENU_SHOW_WEAK) action:@selector(showWeakAnalysis:) keyEquivalent:@"j"];
    [editMenu addItem:[NSMenuItem separatorItem]];
    [editMenu addItemWithTitle:TCL(TS_MENU_SHOW_KEYBOARD) action:@selector(toggleKeyboard:) keyEquivalent:@"k"];
    [editMenu addItemWithTitle:TCL(TS_MENU_JIS) action:@selector(useJISLayout:) keyEquivalent:@""];
    [editMenu addItemWithTitle:TCL(TS_MENU_US) action:@selector(useUSLayout:) keyEquivalent:@""];
    [editMenu addItem:[NSMenuItem separatorItem]];
    /* 表示言語（言語名は常にその言語で書く） */
    langMenu = [[[NSMenu alloc] initWithTitle:TCL(TS_MENU_LANGUAGE)] autorelease];
    [langMenu addItemWithTitle:TCL(TS_LANG_AUTO) action:@selector(useLanguageAuto:) keyEquivalent:@""];
    [langMenu addItemWithTitle:TCL(TS_LANG_JA) action:@selector(useLanguageJapanese:) keyEquivalent:@""];
    [langMenu addItemWithTitle:TCL(TS_LANG_EN) action:@selector(useLanguageEnglish:) keyEquivalent:@""];
    [[editMenu addItemWithTitle:TCL(TS_MENU_LANGUAGE) action:NULL keyEquivalent:@""] setSubmenu:langMenu];
    [editMenu addItem:[NSMenuItem separatorItem]];
    [editMenu addItemWithTitle:TCL(TS_MENU_ADD_PROBLEM) action:@selector(showAddProblem:) keyEquivalent:@"n"];
    [editMenu addItemWithTitle:TCL(TS_MENU_OPEN_USER_FOLDER) action:@selector(openUserProblemFolder:) keyEquivalent:@""];
    [item setSubmenu:editMenu];
    [mainMenu addItem:item];

    [NSApp setMainMenu:mainMenu];
}

int main(int argc, char *argv[])
{
    NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
    TCAppDelegate *delegate;

    [NSApplication sharedApplication];
    TCSetupLanguage();
    delegate = [[TCAppDelegate alloc] init];
    [delegate createController];   /* 保存した表示言語を読んでからメニューを作る */
    TCBuildMenu();
    [NSApp setDelegate:(id)delegate];  /* 10.6 以降の型チェックを避ける */
    [NSApp run];

    [delegate release];
    [pool release];
    return 0;
}
