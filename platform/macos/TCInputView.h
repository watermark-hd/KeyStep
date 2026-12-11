/*
 * TCInputView.h - 入力欄
 *
 * NSTextView を継承し、IME の変換中の表示は NSTextView に任せたまま、
 * 確定した文字列と Backspace だけをデリゲートに通知する。
 * Mac OS X 10.4（Objective-C 1.0・手動メモリ管理）から最新の macOS まで同じソースで動かす。
 */
#import <Cocoa/Cocoa.h>

@class TCInputView;

/* デリゲートが実装するメソッド */
@interface NSObject (TCInputViewDelegate)
- (void)inputView:(TCInputView *)view didCommitText:(NSString *)text;
- (void)inputViewDidBackspace:(TCInputView *)view;
@end

@interface TCInputView : NSTextView
{
    id   inputDelegate;   /* 保持しない（弱参照） */
    BOOL inInsert;        /* insertText 系の二重処理を防ぐ */
}
- (void)setInputDelegate:(id)delegate;
@end
