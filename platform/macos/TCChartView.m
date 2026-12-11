/*
 * TCChartView.m - 成長曲線
 */
#import "TCChartView.h"
#import "TCStrings.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* グラフの余白 */
#define MARGIN_LEFT   52.0f
#define MARGIN_RIGHT  14.0f
#define MARGIN_TOP    22.0f
#define MARGIN_BOTTOM 22.0f

/* 目盛りの間隔をきりのよい値にする（1, 2, 5 × 10^n） */
static double TCNiceStep(double range, int ticks)
{
    double raw = range / (double)ticks;
    double mag = pow(10.0, floor(log10(raw)));
    double r = raw / mag;
    if (r <= 1.0) {
        return mag;
    }
    if (r <= 2.0) {
        return 2.0 * mag;
    }
    if (r <= 5.0) {
        return 5.0 * mag;
    }
    return 10.0 * mag;
}

static NSDictionary *TCTextAttrs(float size, NSColor *color)
{
    return [NSDictionary dictionaryWithObjectsAndKeys:
            [NSFont systemFontOfSize:size], NSFontAttributeName,
            color, NSForegroundColorAttributeName, nil];
}

@implementation TCChartView

- (void)dealloc
{
    free(points);
    [message release];
    [super dealloc];
}

- (id)initWithFrame:(NSRect)frame
{
    self = [super initWithFrame:frame];
    if (self != nil) {
        goalCpm = -1.0;
        goalAccuracy = -1.0;
    }
    return self;
}

- (void)setGoalCpm:(double)cpm accuracy:(double)acc
{
    goalCpm = cpm;
    goalAccuracy = acc;
    [self setNeedsDisplay:YES];
}

- (BOOL)isFlipped
{
    return NO;
}

- (void)setPoints:(const tc_trend_point *)pts count:(size_t)n message:(NSString *)msg
{
    free(points);
    points = NULL;
    count = 0;
    if (pts != NULL && n > 0) {
        points = (tc_trend_point *)malloc(n * sizeof(tc_trend_point));
        if (points != NULL) {
            memcpy(points, pts, n * sizeof(tc_trend_point));
            count = n;
        }
    }
    [message release];
    message = [msg copy];
    [self setNeedsDisplay:YES];
}

/* X 座標（点を等間隔に並べる） */
static float TCXFor(size_t i, size_t n, NSRect plot)
{
    if (n <= 1) {
        return (float)(plot.origin.x + plot.size.width / 2.0);
    }
    return (float)(plot.origin.x + plot.size.width * (double)i / (double)(n - 1));
}

/*
 * 1つのグラフを描く。
 * values と avg（NULL 可）を折れ線で描き、y 軸は [ymin, ymax]。
 */
- (void)drawPlot:(NSRect)area title:(NSString *)title unit:(NSString *)unit
            ymin:(double)ymin ymax:(double)ymax
           field:(int)field showAverage:(BOOL)showAvg color:(NSColor *)color goal:(double)goal
{
    NSRect plot = NSMakeRect(area.origin.x + MARGIN_LEFT, area.origin.y + MARGIN_BOTTOM,
                             area.size.width - MARGIN_LEFT - MARGIN_RIGHT,
                             area.size.height - MARGIN_TOP - MARGIN_BOTTOM);
    NSDictionary *small = TCTextAttrs(10, [NSColor disabledControlTextColor]);
    NSDictionary *titleAttrs = TCTextAttrs(12, [NSColor controlTextColor]);
    double step = TCNiceStep(ymax - ymin, 4);
    double v;
    NSBezierPath *path;
    size_t i;

    /* 題名と凡例 */
    [title drawAtPoint:NSMakePoint(area.origin.x + 4, NSMaxY(area) - 16) withAttributes:titleAttrs];
    if (showAvg) {
        NSString *legend = [NSString stringWithFormat:TCS("━ %@　┅ 直近%d点の移動平均"),
                            title, TC_TREND_AVERAGE_POINTS];
        [legend drawAtPoint:NSMakePoint(area.origin.x + 160, NSMaxY(area) - 15)
             withAttributes:TCTextAttrs(10, [NSColor disabledControlTextColor])];
    }

    /* 目盛り線と数値 */
    for (v = ceil(ymin / step) * step; v <= ymax + 1e-9; v += step) {
        float y = (float)(plot.origin.y + plot.size.height * (v - ymin) / (ymax - ymin));
        NSString *label = [NSString stringWithFormat:@"%g%@", v, unit];
        [[NSColor colorWithCalibratedWhite:0.5f alpha:0.25f] set];
        [NSBezierPath strokeLineFromPoint:NSMakePoint(plot.origin.x, y)
                                  toPoint:NSMakePoint(NSMaxX(plot), y)];
        [label drawAtPoint:NSMakePoint(area.origin.x + 2, y - 6) withAttributes:small];
    }

    /* X 軸のラベル（最初・最後・中央） */
    if (count > 0) {
        size_t idx[3];
        int k, nlab = (count >= 3) ? 3 : (int)count;
        idx[0] = 0;
        idx[1] = count - 1;
        idx[2] = count / 2;
        for (k = 0; k < nlab; k++) {
            NSString *s = TCS(points[idx[k]].label);
            NSSize sz = [s sizeWithAttributes:small];
            float x = TCXFor(idx[k], count, plot) - (float)sz.width / 2.0f;
            if (x < plot.origin.x - 20) {
                x = (float)plot.origin.x - 20;
            }
            if (x + sz.width > NSMaxX(area)) {
                x = (float)(NSMaxX(area) - sz.width);
            }
            [s drawAtPoint:NSMakePoint(x, area.origin.y + 4) withAttributes:small];
        }
    }

    /* 目標（赤い破線） */
    if (goal >= ymin && goal <= ymax) {
        CGFloat dash[2] = { 6.0f, 4.0f };
        float y = (float)(plot.origin.y + plot.size.height * (goal - ymin) / (ymax - ymin));
        NSString *label = TCS("目標");
        NSDictionary *ga = TCTextAttrs(10, [NSColor colorWithCalibratedRed:0.85f green:0.2f blue:0.2f alpha:1.0f]);
        path = [NSBezierPath bezierPath];
        [path moveToPoint:NSMakePoint(plot.origin.x, y)];
        [path lineToPoint:NSMakePoint(NSMaxX(plot), y)];
        [path setLineWidth:1.2f];
        [path setLineDash:dash count:2 phase:0.0f];
        [[NSColor colorWithCalibratedRed:0.85f green:0.2f blue:0.2f alpha:0.9f] set];
        [path stroke];
        [label drawAtPoint:NSMakePoint(NSMaxX(plot) - [label sizeWithAttributes:ga].width - 2, y + 1)
            withAttributes:ga];
    }

    /* 移動平均（破線） */
    if (showAvg && count >= 2) {
        CGFloat dash[2] = { 4.0f, 3.0f };
        path = [NSBezierPath bezierPath];
        for (i = 0; i < count; i++) {
            NSPoint p = NSMakePoint(TCXFor(i, count, plot),
                (float)(plot.origin.y + plot.size.height * (points[i].cpm_average - ymin) / (ymax - ymin)));
            if (i == 0) {
                [path moveToPoint:p];
            } else {
                [path lineToPoint:p];
            }
        }
        [path setLineWidth:1.5f];
        [path setLineDash:dash count:2 phase:0.0f];
        [[NSColor orangeColor] set];
        [path stroke];
    }

    /* 値の折れ線と点 */
    path = [NSBezierPath bezierPath];
    {
        BOOL started = NO;
        for (i = 0; i < count; i++) {
            double val = (field == 0) ? points[i].cpm : points[i].accuracy;
            NSPoint p;
            if (val < 0) {
                continue; /* 値がない点は飛ばす */
            }
            p = NSMakePoint(TCXFor(i, count, plot),
                            (float)(plot.origin.y + plot.size.height * (val - ymin) / (ymax - ymin)));
            if (!started) {
                [path moveToPoint:p];
                started = YES;
            } else {
                [path lineToPoint:p];
            }
            if (count <= 60) {
                [color set];
                [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(p.x - 2.5f, p.y - 2.5f, 5.0f, 5.0f)] fill];
            }
        }
    }
    [path setLineWidth:2.0f];
    [color set];
    [path stroke];
}

- (void)drawRect:(NSRect)rect
{
    NSRect b = [self bounds];
    double maxCpm = 0.0, minAcc = 100.0;
    size_t i;

    [[NSColor controlBackgroundColor] set];
    NSRectFill(b);
    [[NSColor gridColor] set];
    NSFrameRect(b);

    if (count == 0) {
        NSString *s = (message != nil) ? message : @"";
        NSDictionary *a = TCTextAttrs(13, [NSColor disabledControlTextColor]);
        NSSize sz = [s sizeWithAttributes:a];
        [s drawAtPoint:NSMakePoint((b.size.width - sz.width) / 2, (b.size.height - sz.height) / 2)
        withAttributes:a];
        return;
    }

    /* 目標も範囲に入れる */
    if (goalCpm > maxCpm) {
        maxCpm = goalCpm;
    }
    if (goalAccuracy >= 0 && goalAccuracy < minAcc) {
        minAcc = goalAccuracy;
    }
    for (i = 0; i < count; i++) {
        if (points[i].cpm > maxCpm) {
            maxCpm = points[i].cpm;
        }
        if (points[i].cpm_average > maxCpm) {
            maxCpm = points[i].cpm_average;
        }
        if (points[i].accuracy >= 0 && points[i].accuracy < minAcc) {
            minAcc = points[i].accuracy;
        }
    }
    /* 入力速度は 0 から、正確性は最低値の少し下から 100% まで */
    {
        /* 上端は目盛り間隔の倍数に切り上げ、最上段にも数値が付くようにする */
        double cpmRaw = (maxCpm <= 0) ? 10.0 : maxCpm * 1.1;
        double cpmStep = TCNiceStep(cpmRaw, 4);
        double cpmTop = ceil(cpmRaw / cpmStep) * cpmStep;
        double accBottom = floor((minAcc - 5.0) / 10.0) * 10.0;
        float half = (float)(b.size.height / 2.0);
        if (accBottom < 0) {
            accBottom = 0;
        }
        if (accBottom > 90) {
            accBottom = 90;
        }
        [self drawPlot:NSMakeRect(0, half, b.size.width, half)
                 title:TCS("入力速度（文字/分）") unit:@""
                  ymin:0 ymax:cpmTop field:0 showAverage:YES
                 color:[NSColor colorWithCalibratedRed:0.15f green:0.45f blue:0.85f alpha:1.0f]
                  goal:goalCpm];
        [self drawPlot:NSMakeRect(0, 0, b.size.width, half)
                 title:TCS("正確性") unit:@"%"
                  ymin:accBottom ymax:100 field:1 showAverage:NO
                 color:[NSColor colorWithCalibratedRed:0.20f green:0.62f blue:0.35f alpha:1.0f]
                  goal:goalAccuracy];
    }
}

@end
