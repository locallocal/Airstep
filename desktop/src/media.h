// Only constructed for a separately authorized Realtime session. Copy from the
// audio tap into a bounded queue; conversion and IPC never run on that tap.
@interface AirPCM : NSObject
@property(strong) AVAudioConverter *converter;
@property(strong) dispatch_queue_t worker;
@property(strong) dispatch_semaphore_t capacity;
@property(copy) void (^output)(NSData *);
@end
@implementation AirPCM
- (instancetype)initWithFormat:(AVAudioFormat *)input rate:(double)rate {
    if ((self=[super init])) {
        AVAudioFormat *out = [[AVAudioFormat alloc] initWithCommonFormat:AVAudioPCMFormatInt16
            sampleRate:rate channels:1 interleaved:YES];
        self.converter = [[AVAudioConverter alloc] initFromFormat:input toFormat:out];
        if (!self.converter) return nil;
        self.worker = dispatch_queue_create("app.airstep.pcm",DISPATCH_QUEUE_SERIAL);
        self.capacity = dispatch_semaphore_create(8);
    }
    return self;
}
- (NSData *)convert:(AVAudioPCMBuffer *)buf {
    AVAudioFrameCount frames = ceil(buf.frameLength*self.converter.outputFormat.sampleRate/buf.format.sampleRate)+64;
    AVAudioPCMBuffer *out = [[AVAudioPCMBuffer alloc] initWithPCMFormat:self.converter.outputFormat frameCapacity:frames];
    __block BOOL used = NO;
    AVAudioConverterOutputStatus result = [self.converter convertToBuffer:out error:nil
        withInputFromBlock:^AVAudioBuffer *(AVAudioPacketCount count, AVAudioConverterInputStatus *status) {
            (void)count;
            if (used) { *status = AVAudioConverterInputStatus_NoDataNow; return nil; }
            used = YES;
            *status = AVAudioConverterInputStatus_HaveData;
            return buf;
        }];
    if (result==AVAudioConverterOutputStatus_Error || !out.frameLength) return nil;
    return [NSData dataWithBytes:out.int16ChannelData[0] length:out.frameLength*2];
}
- (void)push:(AVAudioPCMBuffer *)buf {
    if (!buf.frameLength || dispatch_semaphore_wait(self.capacity,DISPATCH_TIME_NOW)) return;
    AVAudioPCMBuffer *copy = [[AVAudioPCMBuffer alloc] initWithPCMFormat:buf.format frameCapacity:buf.frameLength];
    copy.frameLength = buf.frameLength;
    const AudioBufferList *src = buf.audioBufferList;
    for (UInt32 i=0;i<src->mNumberBuffers;i++) {
        AudioBuffer to = copy.mutableAudioBufferList->mBuffers[i];
        memcpy(to.mData,src->mBuffers[i].mData,MIN(to.mDataByteSize,src->mBuffers[i].mDataByteSize));
    }
    dispatch_async(self.worker, ^{
        @autoreleasepool {
            NSData *data = [self convert:copy];
            dispatch_async(dispatch_get_main_queue(), ^{
                if (data) self.output(data);
                dispatch_semaphore_signal(self.capacity);
            });
        }
    });
}
@end
