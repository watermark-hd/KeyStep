/*
 * TCKeyboardView.m - キーボードの絵
 *
 * キーは実物に近い明るい色で描くため、ダークモードでも同じ見た目になる。
 */
#import "TCKeyboardView.h"
#import "TCStrings.h"

#include "tc_weak.h"

#include <stdlib.h>
#include <string.h>

#define CAPTION_HEIGHT 26.0f
#define NO_KEY ((size_t)-1)

/* 指ごとの色（左手小指〜右手小指） */
static NSColor *TCFingerColor(int finger)
{
    static const float rgb[TC_FINGER_COUNT][3] = {
        { 0.96f, 0.62f, 0.62f },  /* 左手小指 */
        { 0.98f, 0.78f, 0.50f },  /* 左手薬指 */
        { 0.97f, 0.92f, 0.52f },  /* 左手中指 */
        { 0.64f, 0.87f, 0.58f },  /* 左手人差し指 */
        { 0.82f, 0.82f, 0.82f },  /* 親指 */
        { 0.55f, 0.82f, 0.96f },  /* 右手人差し指 */
        { 0.70f, 0.72f, 0.98f },  /* 右手中指 */
        { 0.86f, 0.68f, 0.95f },  /* 右手薬指 */
        { 0.96f, 0.66f, 0.86f }   /* 右手小指 */
    };
    if (finger < 0 || finger >= TC_FINGER_COUNT) {
        finger = TC_FINGER_THUMB;
    }
    return [NSColor colorWithCalibratedRed:rgb[finger][0] green:rgb[finger][1] blue:rgb[finger][2] alpha:1.0f];
}

/* 苦手の段階ごとの色 */
static NSColor *TCLevelColor(int level)
{
    switch (level) {
    case TC_LEVEL_GOOD:
        return [NSColor colorWithCalibratedRed:0.56f green:0.82f blue:0.56f alpha:1.0f];
    case TC_LEVEL_PRACTICE:
        return [NSColor colorWithCalibratedRed:0.98f green:0.84f blue:0.40f alpha:1.0f];
    case TC_LEVEL_WEAK:
        return [NSColor colorWithCalibratedRed:0.94f green:0.47f blue:0.43f alpha:1.0f];
    default:
        return [NSColor colorWithCalibratedWhite:0.90f alpha:1.0f];
    }
}

/* 角の丸い四角形（bezierPathWithRoundedRect は 10.5 以降のため自作する） */
static NSBezierPath *TCRoundRect(NSRect r, float radius)
{
    NSBezierPath *p = [NSBezierPath bezierPath];
    float minX = (float)NSMinX(r), maxX = (float)NSMaxX(r), minY = (float)NSMinY(r), maxY = (float)NSMaxY(r);
    [p moveToPoint:NSMakePoint(minX + radius, minY)];
    [p appendBezierPathWithArcFromPoint:NSMakePoint(maxX, minY) toPoint:NSMakePoint(maxX, maxY) radius:radius];
    [p appendBezierPathWithArcFromPoint:NSMakePoint(maxX, maxY) toPoint:NSMakePoint(minX, maxY) radius:radius];
    [p appendBezierPathWithArcFromPoint:NSMakePoint(minX, maxY) toPoint:NSMakePoint(minX, minY) radius:radius];
    [p appendBezierPathWithArcFromPoint:NSMakePoint(minX, minY) toPoint:NSMakePoint(maxX, minY) radius:radius];
    [p closePath];
    return p;
}

/* 明るい色に寄せる（案内の対象でないキーを淡くする） */
static NSColor *TCLighten(NSColor *c, float amount)
{
    return [c blendedColorWithFraction:amount ofColor:[NSColor whiteColor]];
}

static void TCDrawCentered(NSString *s, NSRect r, NSDictionary *attrs)
{
    NSSize sz = [s sizeWithAttributes:attrs];
    [s drawAtPoint:NSMakePoint(NSMidX(r) - sz.width / 2.0f, NSMidY(r) - sz.height / 2.0f)
    withAttributes:attrs];
}

@implementation TCKeyboardView

- (id)initWithFrame:(NSRect)frame
{
    self = [super initWithFrame:frame];
    if (self != nil) {
        kb = tc_keyboard_get(TC_KB_JIS);
        targetKey = NO_KEY;
        shiftKey = NO_KEY;
    }
    return self;
}

- (void)dealloc
{
    free(levels);
    [keyTexts release];
    [caption release];
    [super dealloc];
}

- (void)setKeyboard:(const tc_keyboard *)k
{
    if (k != NULL && k != kb) {
        kb = k;
        free(levels);
        levels = NULL;
        [keyTexts release];
        keyTexts = nil;
        heatMode = NO;
        targetKey = NO_KEY;
        shiftKey = NO_KEY;
        [self setNeedsDisplay:YES];
    }
}

- (const tc_keyboard *)keyboard
{
    return kb;
}

- (void)setCaption:(NSString *)s
{
    if (s != caption && ![s isEqualToString:caption]) {
        [caption release];
        caption = [s copy];
        [self setNeedsDisplay:YES];
    }
}

- (void)showGuideForChar:(uint32_t)cp
{
    size_t key = NO_KEY, sk = NO_KEY;
    int shift = 0;
    NSString *text = @"";

    if (cp != 0 && tc_keyboard_lookup(kb, cp, &key, &shift)) {
        const tc_key *k = &kb->keys[key];
        NSString *name = (k->role == TC_KEY_SPACE) ? TCL(TS_SPACE) : TCS(k->label);
        if (shift) {
            sk = tc_keyboard_shift_key(kb, (tc_finger)k->finger);
            text = TCSF(TS_NEXT_KEY_SHIFT,
                    tc_str((sk != NO_KEY && kb->keys[sk].role == TC_KEY_SHIFT_L) ? TS_SHIFT_LEFT : TS_SHIFT_RIGHT),
                    [name UTF8String], tc_finger_name(k->finger),
                    tc_str((sk != NO_KEY && kb->keys[sk].role == TC_KEY_SHIFT_L) ? TS_FINGER_L_PINKY : TS_FINGER_R_PINKY));
        } else {
            text = TCSF(TS_NEXT_KEY, [name UTF8String], tc_finger_name(k->finger));
        }
    } else {
        key = NO_KEY;
    }
    if (heatMode || key != targetKey || sk != shiftKey) {
        heatMode = NO;
        targetKey = key;
        shiftKey = sk;
        [self setNeedsDisplay:YES];
    }
    [self setCaption:text];
}

- (void)showLevels:(const unsigned char *)lv texts:(NSArray *)texts legend:(BOOL)legend
{
    free(levels);
    levels = NULL;
    if (lv != NULL && kb != NULL) {
        levels = (unsigned char *)malloc(kb->count);
        if (levels != NULL) {
            memcpy(levels, lv, kb->count);
        }
    }
    [keyTexts release];
    keyTexts = [texts retain];
    heatMode = YES;
    showLegend = legend;
    targetKey = NO_KEY;
    shiftKey = NO_KEY;
    [self setNeedsDisplay:YES];
}

- (void)drawLegendAt:(NSPoint)p
{
    static const int order[4] = { TC_LEVEL_GOOD, TC_LEVEL_PRACTICE, TC_LEVEL_WEAK, TC_LEVEL_NODATA };
    NSArray *names = [NSArray arrayWithObjects:TCL(TS_LEVEL_GOOD), TCL(TS_LEVEL_PRACTICE), TCL(TS_LEVEL_WEAK), TCL(TS_LEVEL_NODATA), nil];
    NSDictionary *attrs = [NSDictionary dictionaryWithObjectsAndKeys:
                           [NSFont systemFontOfSize:11], NSFontAttributeName,
                           [NSColor controlTextColor], NSForegroundColorAttributeName, nil];
    int i;
    float x = (float)p.x;

    for (i = 0; i < 4; i++) {
        NSString *s = [names objectAtIndex:i];
        NSRect box = NSMakeRect(x, p.y + 2, 12, 12);
        [TCLevelColor(order[i]) set];
        NSRectFill(box);
        [[NSColor grayColor] set];
        NSFrameRect(box);
        [s drawAtPoint:NSMakePoint(x + 16, p.y) withAttributes:attrs];
        x += 16 + (float)[s sizeWithAttributes:attrs].width + 14;
    }
}

- (void)drawRect:(NSRect)rect
{
    NSRect b = [self bounds];
    float unit, ox, top;
    size_t i;
    NSMutableParagraphStyle *ps;

    if (kb == NULL) {
        return;
    }
    unit = (float)((b.size.width - 2) / kb->width);
    if ((b.size.height - CAPTION_HEIGHT - 2) / kb->height < unit) {
        unit = (float)((b.size.height - CAPTION_HEIGHT - 2) / kb->height);
    }
    ox = (float)((b.size.width - unit * kb->width) / 2.0f);
    top = (float)(b.size.height - 1);

    ps = [[[NSMutableParagraphStyle alloc] init] autorelease];
    [ps setAlignment:NSCenterTextAlignment];

    for (i = 0; i < kb->count; i++) {
        const tc_key *k = &kb->keys[i];
        NSRect r = NSMakeRect(ox + k->x * unit + 2, top - (k->y + 1) * unit + 2, k->w * unit - 4, unit - 4);
        BOOL target = (i == targetKey || i == shiftKey);
        BOOL special = (k->role != TC_KEY_CHAR);
        NSColor *fill, *textColor = [NSColor colorWithCalibratedWhite:0.15f alpha:1.0f];
        NSBezierPath *path = TCRoundRect(r, unit * 0.12f);
        float fontSize = special ? unit * 0.26f : unit * 0.36f;
        NSFont *font = target ? [NSFont boldSystemFontOfSize:fontSize] : [NSFont systemFontOfSize:fontSize];
        NSDictionary *attrs;

        if (heatMode) {
            if (k->role == TC_KEY_CHAR || k->role == TC_KEY_SPACE) {
                fill = TCLevelColor(levels != NULL ? levels[i] : TC_LEVEL_NODATA);
            } else {
                fill = [NSColor colorWithCalibratedWhite:0.80f alpha:1.0f];
            }
        } else if (targetKey == NO_KEY) {
            /* 案内なし: 指の色分けだけを淡く表示 */
            fill = TCLighten(TCFingerColor(k->finger), special ? 0.75f : 0.45f);
        } else if (target) {
            fill = TCFingerColor(k->finger);
        } else {
            fill = TCLighten(TCFingerColor(k->finger), special ? 0.85f : 0.70f);
            textColor = [NSColor colorWithCalibratedWhite:0.45f alpha:1.0f];
        }
        if (target && k->role == TC_KEY_SHIFT_L) {
            fill = TCFingerColor(TC_FINGER_L_PINKY);
        } else if (target && k->role == TC_KEY_SHIFT_R) {
            fill = TCFingerColor(TC_FINGER_R_PINKY);
        }

        [fill set];
        [path fill];
        if (target) {
            [[NSColor colorWithCalibratedWhite:0.1f alpha:1.0f] set];
            [path setLineWidth:2.5f];
        } else {
            [[NSColor colorWithCalibratedWhite:0.55f alpha:1.0f] set];
            [path setLineWidth:1.0f];
        }
        [path stroke];

        attrs = [NSDictionary dictionaryWithObjectsAndKeys:
                 font, NSFontAttributeName, textColor, NSForegroundColorAttributeName,
                 ps, NSParagraphStyleAttributeName, nil];
        if (k->shift_label[0] != '\0') {
            /* 記号キー: 上に Shift 側、下にそのままの文字 */
            NSRect upper = NSMakeRect(r.origin.x, r.origin.y + r.size.height / 2, r.size.width, r.size.height / 2);
            NSRect lower = NSMakeRect(r.origin.x, r.origin.y, r.size.width, r.size.height / 2);
            NSDictionary *small = [NSDictionary dictionaryWithObjectsAndKeys:
                                   (target ? [NSFont boldSystemFontOfSize:unit * 0.28f]
                                           : [NSFont systemFontOfSize:unit * 0.28f]), NSFontAttributeName,
                                   textColor, NSForegroundColorAttributeName, nil];
            TCDrawCentered(TCS(k->shift_label), upper, small);
            TCDrawCentered(TCS(k->label), lower, small);
        } else if (k->label[0] != '\0') {
            TCDrawCentered(TCS(k->label), r, attrs);
        }
        /* ホームポジションの目印 */
        if (k->home) {
            [textColor set];
            NSRectFill(NSMakeRect(NSMidX(r) - unit * 0.12f, r.origin.y + unit * 0.10f, unit * 0.24f, 1.5f));
        }
        /* ヒートマップの補足（誤入力率など） */
        if (heatMode && keyTexts != nil && i < [keyTexts count]) {
            id t = [keyTexts objectAtIndex:i];
            if ([t isKindOfClass:[NSString class]]) {
                NSDictionary *tiny = [NSDictionary dictionaryWithObjectsAndKeys:
                                      [NSFont systemFontOfSize:unit * 0.20f], NSFontAttributeName,
                                      [NSColor colorWithCalibratedWhite:0.2f alpha:1.0f],
                                      NSForegroundColorAttributeName, nil];
                NSSize sz = [t sizeWithAttributes:tiny];
                [t drawAtPoint:NSMakePoint(NSMaxX(r) - sz.width - 2, r.origin.y + 1) withAttributes:tiny];
            }
        }
    }

    /* 下の説明と凡例 */
    {
        NSDictionary *attrs = [NSDictionary dictionaryWithObjectsAndKeys:
                               [NSFont systemFontOfSize:13], NSFontAttributeName,
                               [NSColor controlTextColor], NSForegroundColorAttributeName, nil];
        float y = top - kb->height * unit - CAPTION_HEIGHT + 6;
        if (y < 2) {
            y = 2;
        }
        if (caption != nil) {
            [caption drawAtPoint:NSMakePoint(ox + 2, y) withAttributes:attrs];
        }
        if (heatMode && showLegend) {
            [self drawLegendAt:NSMakePoint(ox + unit * kb->width - 300, y)];
        }
    }
}

@end
