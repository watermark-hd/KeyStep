/*
 * TCAddProblemController.h - 自分で問題を追加するウィンドウ
 */
#import <Cocoa/Cocoa.h>

@class TCController;

@interface TCAddProblemController : NSObject
{
    TCController  *owner;        /* 借りているだけ */
    NSWindow      *window;
    NSPopUpButton *genrePopup;   /* 自作のジャンル＋「新しいジャンル」 */
    NSTextField   *nameField;    /* 新しいジャンルの名前 */
    NSTextField   *problemField;
    NSTextField   *noteField;
    NSTextField   *statusField;
    NSArray       *files;        /* 自作の問題TXTのパス（ポップアップと同じ順） */
}
- (id)initWithOwner:(TCController *)c;
- (void)showWindow;
@end
