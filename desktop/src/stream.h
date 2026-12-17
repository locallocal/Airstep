// A wake-gated media track, independent of the single outstanding decision.
static NSMutableData *lead;
static BOOL streaming, streamingAudio, encoding;
static NSUInteger mediaGeneration;
static double videoAt, encodeCost;
static uint64_t latestAuthority, videoStamp;
uint64_t air_video_stamp(void) {return videoStamp;}
static BOOL decisionPicturesOnly;
static void streamMetric(const char *metric, double value) {
    if ([NSProcessInfo.processInfo.environment[@"AIRSTEP_TIMINGS"] isEqual:@"1"])
        fprintf(stderr,"stream %s=%.2f\n",metric,value);
}
static NSData *lastVideo;
static CGDirectDisplayID mediaDisplay;
static BOOL safeMedia(void) {
    if (!panel.voice.active || !panel.screen.active || !panel.screen.frame ||
        panel.screen.display!=mediaDisplay || uptime()-panel.screen.time>1.5 ||
        IsSecureEventInputEnabled()) return NO;
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
    if (AXIsProcessTrusted()) {
        pid_t pid = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
        if ([axValue(focusedField(pid),kAXSubroleAttribute) isEqual:@"AXSecureTextField"]) return NO;
    }
#endif
    return YES;
}
static void endMedia(void) {
    BOOL prior = streaming;
    streaming = streamingAudio = encoding = NO;
    mediaGeneration++;
    lead = nil;
    lastVideo = nil;
    if (prior) panel.send(Media,"end");
}
static void sendPCM(NSData *data) {
    if (!data.length) return;
    NSString *line = [@"a:" stringByAppendingString:[data base64EncodedStringWithOptions:0]];
    panel.send(Media,line.UTF8String);
}
static void acceptPCM(NSData *data) {
    if (IsSecureEventInputEnabled()) { lead=nil; return; }
    if (!streaming) {
        if (!lead) lead = NSMutableData.new;
        [lead appendData:data];
        if (lead.length>28800) [lead replaceBytesInRange:NSMakeRange(0,lead.length-28800) withBytes:NULL length:0];
    } else if (streamingAudio) {
        if (!lead) lead = NSMutableData.new;
        [lead appendData:data];
        if (lead.length>=1920) { sendPCM(lead); lead=nil; }
    }
}
static void beginMedia(BOOL final) {
    if (![panel.mode containsString:@"Realtime"]) return;
    if (!streaming) {
        mediaDisplay = panel.screen.display;
        if (!safeMedia()) { lead = nil; return; }
        streaming = streamingAudio = YES;
        videoAt = encodeCost = 0;
        latestAuthority = 0;
        panel.send(Media,"begin");
        sendPCM(lead);
        lead = nil;
    }
    if (final) { streamingAudio = NO; sendPCM(lead); lead = nil; }
}
@protocol AirFrameSource
- (uint64_t)newest;
@end
static void videoTick(void) {
    if (!streaming) return;
    if (!safeMedia()) { [panel stopTask:nil]; return; }
    if (decisionPicturesOnly) return;
    NSData *signature = panel.screen.last;
    if (encoding || uptime()<videoAt || !signature ||
        (lastVideo && !different(lastVideo,signature))) return;
    // The capture loop stays independent of encoding and network pressure.
    double started = uptime();
    videoAt = started + MIN(1.5, MAX(streamingAudio ? .50 : .58, encodeCost*4));
    uint64_t stamp = [panel.screen respondsToSelector:@selector(newest)] ?
        [(id<AirFrameSource>)panel.screen newest] : 0;
    if (stamp && stamp<=latestAuthority) return;
    encoding = YES;
    id snapshot = panel.screen.frame;
    NSUInteger generation = mediaGeneration;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        @autoreleasepool {
            NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:(__bridge CGImageRef)snapshot];
            NSData *jpg = [rep representationUsingType:NSBitmapImageFileTypeJPEG properties:@{NSImageCompressionFactor:@.52}];
            NSString *line = jpg.length && jpg.length<=1500000 ?
                [@"v:" stringByAppendingString:[jpg base64EncodedStringWithOptions:0]] : nil;
            dispatch_async(dispatch_get_main_queue(), ^{
                if (generation!=mediaGeneration) return;
                encoding = NO;
                double delay = uptime()-started;
                encodeCost = .7*encodeCost+.3*delay;
                streamMetric("background_encode_ms",1000*delay);
                if (delay<.45 && (!stamp || stamp>latestAuthority) && line && safeMedia() && panel.screen.last && !different(signature,panel.screen.last)) {
                    videoStamp = stamp;
                    lastVideo = signature;
                    panel.send(Media,line.UTF8String);
                    streamMetric("background_sent",1);
                }
            });
        }
    });
}
