/*
 * TCReviewController.h - 今回のおさらい（練習で完了した問題と説明の一覧）
 */
#import <Cocoa/Cocoa.h>

@interface TCReviewController : NSObject
{
    NSWindow    *window;
    NSTableView *table;
    NSArray     *items;   /* [問題文, 説明] の配列 */
}
- (void)showItems:(NSArray *)list genre:(NSString *)genre;
@end
