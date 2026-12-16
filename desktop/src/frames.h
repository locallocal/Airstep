#import <VideoToolbox/VideoToolbox.h>
#import <mach/mach_time.h>

// A busy UI must not retain a queue of IOSurfaces. Convert one buffer on
// the serial capture queue and replace the pending frame before main drains it.
API_AVAILABLE(macos(14.0))
@interface AirFrames : NSObject <SCStreamOutput, SCStreamDelegate>
- (void)consume:(CMSampleBufferRef)sample;
@property(copy) void (^deliver)(id,NSData *,uint64_t);
@property(copy) void (^failed)(void);
@property(strong) id latest;
@property(strong) NSData *signature;
@property uint64_t stamp;
@end

@implementation AirFrames
- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error {
    (void)stream; (void)error;
    dispatch_async(dispatch_get_main_queue(), self.failed);
}
- (void)stream:(SCStream *)stream didOutputSampleBuffer:(CMSampleBufferRef)sample ofType:(SCStreamOutputType)type {
    (void)stream;
    if (type == SCStreamOutputTypeScreen) [self consume:sample];
}
- (void)consume:(CMSampleBufferRef)sample {
    if (!CMSampleBufferIsValid(sample)) return;
    NSArray *items = (__bridge NSArray *)CMSampleBufferGetSampleAttachmentsArray(sample,false);
    NSDictionary *meta = items.firstObject;
    NSNumber *status = meta[SCStreamFrameInfoStatus];
    uint64_t stamp = [meta[SCStreamFrameInfoDisplayTime] unsignedLongLongValue];
    if (!stamp || !status || status.integerValue != SCFrameStatusComplete) return;
    CVPixelBufferRef pixel = CMSampleBufferGetImageBuffer(sample);
    CGImageRef image = NULL;
    if (!pixel || VTCreateCGImageFromCVPixelBuffer(pixel,NULL,&image) != noErr || !image) return;
    id snapshot = CFBridgingRelease(image);
    NSData *signature = fingerprint(image);
    if (!signature) return;
    @synchronized (self) {
        BOOL pending = self.latest != nil;
        self.latest = snapshot;
        self.signature = signature;
        self.stamp = stamp;
        if (pending) return;
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        id frame;
        NSData *signature;
        uint64_t stamp;
        @synchronized (self) {
            frame = self.latest;
            signature = self.signature;
            stamp = self.stamp;
            self.latest = self.signature = nil;
        }
        self.deliver(frame, signature, stamp);
    });
}
@end
