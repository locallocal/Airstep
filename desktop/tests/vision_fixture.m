#import <AppKit/AppKit.h>
int main(void) {
    @autoreleasepool {
        NSImage *page = [[NSImage alloc] initWithSize:NSMakeSize(510,160)];
        [page lockFocus];
        [NSColor.whiteColor setFill];
        NSRectFill(NSMakeRect(0,0,510,160));
        [@"AIRSTEP   搜索" drawAtPoint:NSMakePoint(40,60) withAttributes:@{
            NSFontAttributeName: [NSFont systemFontOfSize:44],
            NSForegroundColorAttributeName: NSColor.blackColor}];
        [page unlockFocus];
        NSBitmapImageRep *bmp = [NSBitmapImageRep imageRepWithData:page.TIFFRepresentation];
        NSData *jpeg = [bmp representationUsingType:NSBitmapImageFileTypeJPEG properties:@{}];
        [NSFileHandle.fileHandleWithStandardOutput writeData:jpeg];
    }
    return 0;
}
