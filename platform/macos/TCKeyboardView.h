/*
 * TCKeyboardView.h - キーボードの絵（次のキーの案内・ヒートマップ）
 */
#import <Cocoa/Cocoa.h>

#include "tc_keyboard.h"

@interface TCKeyboardView : NSView
{
    const tc_keyboard *kb;
    BOOL           heatMode;     /* YES: ヒートマップ  NO: 運指の案内 */
    size_t         targetKey;    /* 案内するキー（(size_t)-1 はなし） */
    size_t         shiftKey;     /* 一緒に押す Shift（(size_t)-1 はなし） */
    unsigned char *levels;       /* キーごとの tc_weak_level（ヒートマップ用） */
    NSArray       *keyTexts;     /* キーごとの小さな補足（NSString または NSNull） */
    NSString      *caption;      /* 下に表示する説明 */
    BOOL           showLegend;   /* ヒートマップの凡例を表示するか */
}
- (void)setKeyboard:(const tc_keyboard *)k;
- (const tc_keyboard *)keyboard;
/* 運指の案内。cp が 0 またはキーボードで打てない文字なら、指の色分けだけを表示する */
- (void)showGuideForChar:(uint32_t)cp;
/* ヒートマップ。lv はキーの数だけの tc_weak_level、texts はキーごとの補足（nil 可） */
- (void)showLevels:(const unsigned char *)lv texts:(NSArray *)texts legend:(BOOL)legend;
- (void)setCaption:(NSString *)s;
@end
