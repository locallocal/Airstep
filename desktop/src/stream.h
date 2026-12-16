// A wake-gated media track, independent of the single outstanding decision.
static NSMutableData *lead;
static BOOL streaming, streamingAudio, encoding;
static NSUInteger mediaGeneration;
static double videoAt;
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
        videoAt = 0;
        panel.send(Media,"begin");
        sendPCM(lead);
        lead = nil;
    }
    if (final) { streamingAudio = NO; sendPCM(lead); lead = nil; }
}
static void videoTick(void) {
    if (!streaming) return;
    if (!safeMedia()) { [panel stopTask:nil]; return; }
    if (encoding || uptime()<videoAt || !different(lastVideo,panel.screen.last)) return;
    videoAt = uptime()+.5;
    encoding = YES;
    lastVideo = panel.screen.last;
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
                if (line && safeMedia() && !different(lastVideo,panel.screen.last)) panel.send(Media,line.UTF8String);
            });
        }
    });
}
