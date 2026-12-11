/*
 * TCReviewController.m - 今回のおさらい
 *
 * 練習中は説明を読む余裕がないため、終わってから問題と説明をゆっくり見返せるようにする。
 */
#import "TCReviewController.h"
#import "TCStrings.h"

@implementation TCReviewController

- (void)dealloc
{
    [table setDataSource:nil];
    [items release];
    [window release];
    [super dealloc];
}

- (void)buildWindow
{
    NSScrollView *scroll;
    NSTableColumn *c;

    window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 720, 480)
                                         styleMask:(NSTitledWindowMask | NSClosableWindowMask |
                                                    NSMiniaturizableWindowMask | NSResizableWindowMask)
                                           backing:NSBackingStoreBuffered
                                             defer:YES];
    [window setReleasedWhenClosed:NO];
    [window setMinSize:NSMakeSize(400, 200)];

    scroll = [[[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 720, 480)] autorelease];
    [scroll setHasVerticalScroller:YES];
    [scroll setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
    table = [[[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, 704, 480)] autorelease];

    c = [[[NSTableColumn alloc] initWithIdentifier:@"text"] autorelease];
    [[c headerCell] setStringValue:TCS("問題文")];
    [c setWidth:300];
    [c setEditable:NO];
    [[c dataCell] setFont:[NSFont fontWithName:@"Monaco" size:12] != nil
                          ? [NSFont fontWithName:@"Monaco" size:12] : [NSFont systemFontOfSize:12]];
    [table addTableColumn:c];

    c = [[[NSTableColumn alloc] initWithIdentifier:@"note"] autorelease];
    [[c headerCell] setStringValue:TCS("説明")];
    [c setWidth:380];
    [c setEditable:NO];
    [[c dataCell] setFont:[NSFont systemFontOfSize:13]];
    [table addTableColumn:c];

    [table setRowHeight:20];
    [table setUsesAlternatingRowBackgroundColors:YES];
    [table setAllowsColumnReordering:NO];
    [table setDataSource:(id)self];
    [scroll setDocumentView:table];
    [table setColumnAutoresizingStyle:NSTableViewUniformColumnAutoresizingStyle];
    [table sizeToFit];
    [[window contentView] addSubview:scroll];
}

- (void)showItems:(NSArray *)list genre:(NSString *)genre
{
    if (window == nil) {
        [self buildWindow];
    }
    [items release];
    items = [list copy];
    [window setTitle:[NSString stringWithFormat:TCS("今回のおさらい　%@（%u 問）"),
                      (genre != nil) ? genre : @"", (unsigned)[items count]]];
    [table reloadData];
    if (![window isVisible]) {
        [window center];
    }
    [window makeKeyAndOrderFront:nil];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)tv
{
    return (NSInteger)[items count];
}

- (id)tableView:(NSTableView *)tv objectValueForTableColumn:(NSTableColumn *)col row:(NSInteger)row
{
    NSArray *item;
    if (row < 0 || (NSUInteger)row >= [items count]) {
        return @"";
    }
    item = [items objectAtIndex:(NSUInteger)row];
    return [item objectAtIndex:[[col identifier] isEqualToString:@"text"] ? 0 : 1];
}

@end
