/*
 * TCChartView.h - 成長曲線（入力速度と正確性の2段の折れ線グラフ）
 *
 * NSBezierPath だけで描くため、10.4 から最新の macOS まで同じように動く。
 */
#import <Cocoa/Cocoa.h>

#include "tc_history.h"

@interface TCChartView : NSView
{
    tc_trend_point *points;   /* 表示する点（コピーを保持） */
    size_t          count;
    NSString       *message;  /* 点がないときに表示する文 */
    double          goalCpm;      /* 目標（負の値はなし） */
    double          goalAccuracy;
}
/* 点を設定する（内容はコピーされる）。msg は点がないときの説明 */
- (void)setPoints:(const tc_trend_point *)pts count:(size_t)n message:(NSString *)msg;
/* 目標の線（負の値なら表示しない） */
- (void)setGoalCpm:(double)cpm accuracy:(double)acc;
@end
