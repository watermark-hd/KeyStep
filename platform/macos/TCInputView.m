/*
 * TCInputView.m - 入力欄
 */
#import "TCInputView.h"

/*
 * 10.4 SDK には insertText:replacementRange:（10.5 以降の NSTextInputClient）の宣言がない。
 * 10.4 SDK でビルドした Universal Binary を 10.5 以降で動かしたときにも
 * IME の確定を受け取れるよう、宣言だけ補ってこのメソッドも上書きする。
 */
#if MAC_OS_X_VERSION_MAX_ALLOWED < 1050
@interface NSTextView (TCModernTextInput)
- (void)insertText:(id)string replacementRange:(NSRange)range;
@end
#endif

/* insertText に渡されるのは NSString または NSAttributedString */
static NSString *TCPlainString(id s)
{
    if ([s isKindOfClass:[NSAttributedString class]]) {
        return [s string];
    }
    return s;
}

@implementation TCInputView

- (void)setInputDelegate:(id)delegate
{
    inputDelegate = delegate;
}

/* 10.4 の NSTextInput および直接のキー入力 */
- (void)insertText:(id)string
{
    if (inInsert) {
        /* NSTextView 内部からの呼び出し。通知は外側で一度だけ行う */
        [super insertText:string];
        return;
    }
    inInsert = YES;
    [super insertText:string];
    inInsert = NO;
    [inputDelegate inputView:self didCommitText:TCPlainString(string)];
}

/* 10.5 以降の NSTextInputClient */
- (void)insertText:(id)string replacementRange:(NSRange)range
{
    if (inInsert) {
        [super insertText:string replacementRange:range];
        return;
    }
    inInsert = YES;
    [super insertText:string replacementRange:range];
    inInsert = NO;
    [inputDelegate inputView:self didCommitText:TCPlainString(string)];
}

- (void)deleteBackward:(id)sender
{
    if ([self hasMarkedText]) {
        /* 変換中の文字の削除は IME の処理 */
        [super deleteBackward:sender];
        return;
    }
    [inputDelegate inputViewDidBackspace:self];
}

/* 練習に関係しない編集操作は無効にする */
- (void)insertNewline:(id)sender {}
- (void)insertTab:(id)sender {}
- (void)insertBacktab:(id)sender {}
- (void)deleteForward:(id)sender {}
- (void)deleteWordBackward:(id)sender {}
- (void)deleteWordForward:(id)sender {}
- (void)deleteToBeginningOfLine:(id)sender {}
- (void)deleteToEndOfLine:(id)sender {}
- (void)paste:(id)sender {}
- (void)pasteAsPlainText:(id)sender {}
- (void)pasteAsRichText:(id)sender {}
- (void)cut:(id)sender {}
- (NSArray *)acceptableDragTypes { return [NSArray array]; }

@end
