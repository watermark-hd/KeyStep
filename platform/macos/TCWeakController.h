/*
 * TCWeakController.h - 苦手分析ウィンドウ（ヒートマップ・苦手な文字・苦手な問題）
 */
#import <Cocoa/Cocoa.h>

#include "tc_history.h"
#include "tc_keyboard.h"
#include "tc_weak.h"

@class TCKeyboardView;

@interface TCWeakController : NSObject
{
    tc_history    *history;      /* 借りているだけ（閉じない） */
    NSArray       *setIds;       /* 問題セットID（ポップアップの 2 番目以降と対応） */
    NSWindow      *window;
    NSPopUpButton *setPopup;
    NSPopUpButton *periodPopup;
    NSTextField   *layoutField;
    TCKeyboardView *keyboardView;
    NSTextField   *summaryField;
    NSTableView   *charTable;
    NSTableView   *problemTable;

    tc_weak_report report;
    size_t        *charOrder;    /* 表示する文字の並び（report.chars の番号） */
    size_t         charRows;
    int            days;         /* 集計した期間（0 はすべて） */
}
/* ids は問題セットID、names は表示名（同じ順） */
- (id)initWithHistory:(tc_history *)h setIds:(NSArray *)ids names:(NSArray *)names;
- (void)showWindowForSet:(NSString *)setId;
- (void)setKeyboard:(const tc_keyboard *)kb;
- (void)reloadIfVisible;
/* ジャンルの一覧を差し替える（自作の問題を追加したとき） */
- (void)setSetIds:(NSArray *)ids names:(NSArray *)names;
@end
