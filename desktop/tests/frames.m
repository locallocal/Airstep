#import <Carbon/Carbon.h>
// Synthetic 1440 x 900 BGRA samples only. No capture session or permission prompts.
#import <AppKit/AppKit.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#import <Vision/Vision.h>
#import <mach/mach_time.h>
static NSUInteger lookupID;
@interface AirMatch : NSObject
@property CGRect rect;
@end
@implementation AirMatch
@end
static void pointTo(AirMatch *match) { (void)match; }
static void forgetTarget(void) { lookupID++; }
static BOOL displayPinned(void) { return YES; }
#import "../src/screen.h"

static void emit(AirFrames *sink, uint64_t stamp, uint8_t level, SCFrameStatus status) API_AVAILABLE(macos(14.0)) {
    CVPixelBufferRef pixel = NULL;
    NSCAssert(CVPixelBufferCreate(NULL,1440,900,kCVPixelFormatType_32BGRA,NULL,&pixel)==0,@"buffer");
    CVPixelBufferLockBaseAddress(pixel,0);
    memset(CVPixelBufferGetBaseAddress(pixel),level,CVPixelBufferGetBytesPerRow(pixel)*900);
    CVPixelBufferUnlockBaseAddress(pixel,0);
    CMVideoFormatDescriptionRef format = NULL;
    NSCAssert(CMVideoFormatDescriptionCreateForImageBuffer(NULL,pixel,&format)==0,@"format");
    CMSampleTimingInfo timing = {CMTimeMake(1,30),CMTimeMake(stamp,30),kCMTimeInvalid};
    CMSampleBufferRef sample = NULL;
    NSCAssert(CMSampleBufferCreateReadyWithImageBuffer(NULL,pixel,format,&timing,&sample)==0,@"sample");
    NSMutableDictionary *meta = [(__bridge NSArray *)CMSampleBufferGetSampleAttachmentsArray(sample,true) firstObject];
    meta[SCStreamFrameInfoDisplayTime] = @(stamp);
    meta[SCStreamFrameInfoStatus] = @(status);
    [sink consume:sample];
    CFRelease(sample);
    CFRelease(format);
    CVPixelBufferRelease(pixel);
}
int main(void) {
    @autoreleasepool {
        if (@available(macOS 14.0,*)) {
            AirScreen *screen = [AirScreen new];
            screen.active = YES;
            screen.bounds = NSMakeRect(-100000,-100000,200000,200000);
            __block int count = 0, reports = 0, changes = 0;
            screen.frameChanged = ^{ changes++; };
            screen.report = ^(NSString *s) { (void)s; reports++; };
            AirFrames *sink = [AirFrames new];
            sink.deliver = ^(id image, NSData *sig, uint64_t stamp) {
                count++;
                [screen accept:image signature:sig stamp:stamp];
            };
            void (^drain)(void) = ^{
                [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.03]];
            };
            emit(sink,1,255,SCFrameStatusComplete);
            emit(sink,2,0,SCFrameStatusComplete);
            emit(sink,3,255,SCFrameStatusIdle);
            drain();
            NSCAssert(count == 1 && screen.newest == 2 && screen.last.length==192*108, @"newest complete frame");
            [screen accept:screen.frame signature:screen.last stamp:1];
            NSCAssert(changes==1,@"rejected frames must not wake the feedback loop");
            screen.before = screen.last;
            screen.actionStamp = 5;
            emit(sink,4,255,SCFrameStatusComplete);
            drain();
            NSCAssert(reports==0, @"pre-action frame is not verification");
            emit(sink,6,255,SCFrameStatusComplete);
            drain();
            NSCAssert(reports==1 && !screen.before, @"post-action change");
            emit(sink,7,255,SCFrameStatusComplete);
            [screen sceneChanged];
            drain();
            NSCAssert(!screen.frame && !screen.last && changes==3,@"Space transition revokes queued frames");
            emit(sink,mach_absolute_time(),33,SCFrameStatusComplete);
            drain();
            NSCAssert(screen.frame && changes==4,@"new Space can deliver a fresh frame");
            emit(sink,mach_absolute_time(),44,SCFrameStatusComplete);
            [screen stop];
            drain();
            NSCAssert(!screen.frame && !screen.last && reports==1 && changes==4, @"no resurrection");
            puts("PASS: newest complete frame only, stale frame rejected, change verified, stop revokes queued delivery");
            return 0;
        }
        return 77;
    }
}
