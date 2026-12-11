/*
 * TCHistoryController.h - 履歴ウィンドウ（成長曲線・履歴一覧・書き出し）
 */
#import <Cocoa/Cocoa.h>

#include "tc_history.h"

@class TCChartView;

@interface TCHistoryController : NSObject
{
    tc_history    *history;      /* 借りているだけ（閉じない） */
    NSWindow      *window;
    NSPopUpButton *conditionPopup;
    NSPopUpButton *periodPopup;
    NSTextField   *totalsField;
    TCChartView   *chart;
    NSTableView   *table;
    NSTextField   *statusField;
    NSTextField   *goalLabel;
    NSTextField   *goalCpmField;
    NSTextField   *goalAccField;
    NSButton      *goalButton;

    tc_history_condition *conditions;
    size_t                conditionCount;
    tc_history_row       *rows;
    size_t                rowCount;
}
- (id)initWithHistory:(tc_history *)h;
- (void)showWindow;
/* 練習結果を保存した後などに表示を更新する（ウィンドウが閉じていれば何もしない） */
- (void)reloadIfVisible;
@end
