// Synthetic test windows only. Never capture the desktop or read application data.
#import <AppKit/AppKit.h>
static void label(NSString *text, int x, int y, int size) {
    [text drawAtPoint:NSMakePoint(x,y) withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:size],
        NSForegroundColorAttributeName:NSColor.blackColor}];
}
static void box(NSColor *color, CGFloat x, CGFloat y, CGFloat w, CGFloat h) {
    [color setFill]; NSRectFill(NSMakeRect(x,y,w,h));
}
int main(int argc, const char **argv) {
    @autoreleasepool {
        if (argc!=2) return 2;
        NSString *scene=[NSString stringWithUTF8String:argv[1]];
        NSImage *page = [[NSImage alloc] initWithSize:NSMakeSize(840,480)];
        [page lockFocus];
        box([NSColor colorWithRed:.16 green:.25 blue:.33 alpha:1],0,0,840,480);
        box(NSColor.whiteColor,40,30,760,420);
        if ([scene hasPrefix:@"form-"]) {
            BOOL focused=![scene isEqual:@"form-empty"], written=[scene isEqual:@"form-written"];
            label(@"Draft   /   New project",95,370,27);
            label(@"Project name",96,295,22);
            box(focused?NSColor.systemBlueColor:NSColor.lightGrayColor,95,222,650,58);
            box(NSColor.whiteColor,98,225,644,52);
            if (written) label(@"Ocean 42",112,236,24);
            if (focused) box(NSColor.blackColor,written?225:110,236,2,28);
            label(@"Notes",96,150,22);
            box(NSColor.lightGrayColor,95,77,650,58);
            box(NSColor.whiteColor,98,80,644,52);
        } else if ([scene isEqual:@"notes"]) {
            label(@"Notes    |    Untitled",70,380,29);
            label(@"Meeting agenda: ocean research",70,302,23);
        } else {
            BOOL focused = [scene isEqual:@"focused"] || [scene isEqual:@"typed"];
            BOOL results = [scene isEqual:@"results"];
            label(results ? @"Browser     太空新闻 - Search results" : @"Browser     New tab",66,408,21);
            box(focused ? NSColor.systemBlueColor : NSColor.lightGrayColor,90,346,660,46);
            box(NSColor.whiteColor,93,349,654,40);
            label(results ? @"https://example.com/results" : [scene isEqual:@"typed"] ? @"太空新闻" : @"",105,357,20);
            if (focused) box(NSColor.blackColor,[scene isEqual:@"typed"]?190:105,354,2,28);
            if (results) {
                label(@"太空新闻    ·    搜索结果",88,260,26);
                label(@"太空新闻 | 新一代探测器返回观测数据",88,193,23);
                label(@"科学动态 | 空间站实验取得新进展",88,122,23);
            } else label(@"New tab",345,190,30);
        }
        [page unlockFocus];
        NSBitmapImageRep *bmp=[NSBitmapImageRep imageRepWithData:page.TIFFRepresentation];
        [[NSFileHandle fileHandleWithStandardOutput] writeData:[bmp representationUsingType:NSBitmapImageFileTypeJPEG properties:@{}]];
    }
}
