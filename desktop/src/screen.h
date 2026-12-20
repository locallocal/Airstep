#import <ScreenCaptureKit/ScreenCaptureKit.h>
#import <Vision/Vision.h>

// Full display under the pointer, pinned for each task. No microphone stream, audio capture, files,
// network or model transport. Retain at most one downscaled frame on main.
static NSData *fingerprint(CGImageRef image) {
    NSMutableData *pixels = [NSMutableData dataWithLength:192*108];
    CGColorSpaceRef gray = CGColorSpaceCreateDeviceGray();
    CGContextRef ctx = CGBitmapContextCreate(pixels.mutableBytes,192,108,8,192,gray,(CGBitmapInfo)kCGImageAlphaNone);
    CGColorSpaceRelease(gray);
    if (!ctx) return nil;
    CGContextDrawImage(ctx,CGRectMake(0,0,192,108),image);
    CGContextRelease(ctx);
    return pixels;
}
static BOOL different(NSData *a, NSData *b) {
    if (!a || !b || a.length!=b.length) return NO;
    const uint8_t *x = a.bytes, *y = b.bytes;
    NSUInteger changed = 0;
    for (NSUInteger i=0;i<a.length;i++) if (abs(x[i]-y[i])>10) changed++;
    return changed >= 8;
}

#import "frames.h"

@interface AirScreen : NSObject
@property(strong) id frame, filter, stream, sink;
@property uint64_t newest, actionStamp;
@property double restartAt;
@property NSUInteger streamSerial, scene;
@property(strong) NSData *last, *before;
@property(strong) NSTimer *timer;
@property(copy) void (^report)(NSString *);
@property(copy) void (^frameChanged)(void);
@property NSUInteger generation, check;
@property BOOL active, busy, needsPermission;
@property(copy) NSString *problem;

@property CGDirectDisplayID display;
@property double time, refresh, started;
@property NSRect bounds;
- (BOOL)scopeCurrent;
- (void)sceneChanged;
- (BOOL)displayCurrent;
- (void)stop;
- (void)sample;
- (void)sampleAfterInput:(BOOL)force;
@end
@implementation AirScreen
- (BOOL)displayCurrent {
#if defined(AIR_E2E_TEST) || defined(AIR_VIEW_TEST)
    return YES;
#else
    return displayPinned() || NSPointInRect(NSEvent.mouseLocation,self.bounds);
#endif
}
- (BOOL)scopeCurrent {
#if defined(AIR_E2E_TEST) || defined(AIR_VIEW_TEST)
    return YES;
#else
    NSString *app=NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier;
    return ![app isEqual:@"com.apple.keychainaccess"] && ![app isEqual:@"com.apple.Passwords"];
#endif
}
// Keep the display stream alive across Spaces. Drop queued pre-switch
// frames without changing the display filter or restarting the encoder.
- (void)sceneChanged {
    if (!self.active) return;
    self.scene++;
    self.frame=self.last=self.before=nil;
    self.newest=mach_absolute_time();
    self.time=0;
    self.check++;
#if !defined(AIR_VIEW_TEST) && !defined(AIR_E2E_TEST)
    NSUInteger scene=self.scene;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,60*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
        if (self.active && self.scene==scene && !self.frame) [self sampleAfterInput:YES];
    });
#endif
}
- (void)endStream {
    self.streamSerial++;
    if (@available(macOS 14.0,*)) {
        SCStream *stream = self.stream;
        self.stream = self.sink = nil;
        [stream stopCaptureWithCompletionHandler:nil];
    }
}
- (void)accept:(id)frame signature:(NSData *)signature stamp:(uint64_t)stamp {
    if (!self.active || stamp <= self.newest) return;
    if (![self scopeCurrent] || IsSecureEventInputEnabled() || ![self displayCurrent]) {
        self.frame = self.last = self.before = nil;
        self.newest = mach_absolute_time();
        self.check++;
        return;
    }
    self.newest = stamp;
    self.frame = frame;
    self.time = NSProcessInfo.processInfo.systemUptime;
    self.last = signature;
    if (self.frameChanged) self.frameChanged();
    if (self.before && stamp > self.actionStamp && different(self.before,signature)) {
        self.before = nil;
        self.report(@"已检测到画面变化");
    }
}
- (void)beginStream:(SCStreamConfiguration *)config API_AVAILABLE(macos(14.0)) {
    self.restartAt = NSProcessInfo.processInfo.systemUptime+2;
    config.minimumFrameInterval = CMTimeMake(1,30);
    config.queueDepth = 4;
    config.pixelFormat = kCVPixelFormatType_32BGRA;
    AirFrames *sink = [AirFrames new];
    __weak AirScreen *owner = self;
    NSUInteger serial=++self.streamSerial;
    sink.deliver = ^(id frame, NSData *signature, uint64_t stamp) {
        AirScreen *screen = owner;
        if (screen.streamSerial==serial && screen.stream)
            [screen accept:frame signature:signature stamp:stamp];
    };
    sink.failed = ^{
        AirScreen *screen = owner;
        if (screen.streamSerial==serial) {
            [screen endStream];
            screen.restartAt=NSProcessInfo.processInfo.systemUptime+.5;
        }
    };
    SCStream *stream = [[SCStream alloc] initWithFilter:self.filter configuration:config delegate:sink];
    dispatch_queue_t queue = dispatch_queue_create("local.airstep.frames",DISPATCH_QUEUE_SERIAL);
    if (![stream addStreamOutput:sink type:SCStreamOutputTypeScreen sampleHandlerQueue:queue error:nil]) return;
    self.stream = stream;
    self.sink = sink;
    [stream startCaptureWithCompletionHandler:^(NSError *error) {
        if (error) dispatch_async(dispatch_get_main_queue(),sink.failed);
    }];
}
- (void)stop {
    self.generation++;
    self.check++;
    [self endStream];
    self.newest = 0;
    self.restartAt = 0;
    self.active = self.busy = self.needsPermission = NO;
    self.problem=nil;
    [self.timer invalidate];
    self.timer = nil;
    self.frame = self.filter = nil;
    self.before = self.last = nil;
    self.time = self.refresh = 0;
}
- (void)missingAccess {
    [self stop];
    self.needsPermission=YES;
    self.problem=@"请允许屏幕录制";
    self.report(@"缺少屏幕录制权限 · 系统设置 → 隐私与安全性 → 屏幕与系统音频录制 → Airstep");
}
- (void)startWithPrompt:(BOOL)prompt {
    [self stop];
    if (@available(macOS 14.0,*)) {
        if (!CGPreflightScreenCaptureAccess()) {
            // Only reached by a user-launched, microphone-authorized session.
            // The system owns the decision. Never attempt to set permissions.
            if (prompt && ![NSUserDefaults.standardUserDefaults boolForKey:@"requestedScreenAccess"]) {
                [NSUserDefaults.standardUserDefaults setBool:YES forKey:@"requestedScreenAccess"];
                CGRequestScreenCaptureAccess();
            }
        }
        if (!CGPreflightScreenCaptureAccess()) {
            [self missingAccess];
            return;
        }
        self.active = YES;
        self.timer = [NSTimer scheduledTimerWithTimeInterval:0.65 repeats:YES block:^(NSTimer *timer) {
            (void)timer;
            [self sample];
        }];
        [self sample];
    } else {
        self.problem=@"画面识别需要 macOS 14+";
        self.report(self.problem);
    }
}
- (void)unavailable {
    [self stop];
    self.problem=@"画面采集已暂停";
    self.report(@"画面采集已暂停 · 请检查权限或显示器，停止后恢复监听");
}
- (void)sample {
    [self sampleAfterInput:NO];
}
- (void)sampleAfterInput:(BOOL)force {
    if (@available(macOS 14.0,*)) {
        if (!self.active) return;
        double now = NSProcessInfo.processInfo.systemUptime;
        if (!CGPreflightScreenCaptureAccess()) { [self missingAccess]; return; }
        if (![self scopeCurrent]) return;
        if (self.busy) {
            if (now-self.started > 7) [self unavailable];
            return;
        }
        if (IsSecureEventInputEnabled()) {
            self.frame = self.last = self.before = nil;
            self.newest = mach_absolute_time();
            self.check++;
            return;
        }
        // A turn stays on its original display even when the mouse crosses screens.
        BOOL pinned=displayPinned();
        NSScreen *monitor = nil;
        for (NSScreen *screen in NSScreen.screens) {
            if (pinned ? [screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue]==self.display :
                NSPointInRect(NSEvent.mouseLocation,screen.frame)) { monitor=screen; break; }
        }
        if (!monitor || (pinned && !NSEqualRects(self.bounds,monitor.frame))) {
            self.frame=self.last=nil;
            if (pinned) [self unavailable];
            return;
        }
        CGDirectDisplayID display = [monitor.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
        if (self.display != display || !NSEqualRects(self.bounds,monitor.frame)) {
            self.generation++;
            [self endStream];
            self.restartAt = 0;
            self.display = display;
            self.bounds = monitor.frame;
            self.filter = self.frame = self.last = self.before = nil;
            self.check++;
        }
        // Idle displays may stop producing stream frames. Keep a fresh OCR
        // baseline via snapshots only when the stream is idle or unavailable.
        if (!force && self.stream && now - self.time < 0.58) return;
        NSUInteger token = self.generation;
        self.busy = YES;
        self.started = now;
        if (!self.filter || (!self.stream && now-self.refresh>15)) {
            [SCShareableContent getShareableContentExcludingDesktopWindows:NO onScreenWindowsOnly:YES
                completionHandler:^(SCShareableContent *content,NSError *error) {
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (token!=self.generation) return;
                    self.busy = NO;
                    SCDisplay *chosen = nil;
                    for (SCDisplay *d in content.displays) if (d.displayID==display) chosen=d;
                    if (!chosen || error) { [self unavailable]; return; }
                    NSMutableArray *excluded = [NSMutableArray array];
                    for (SCRunningApplication *app in content.applications) {
                        if (app.processID==getpid() || [@[@"com.apple.keychainaccess",@"com.apple.Passwords"]
                            containsObject:app.bundleIdentifier]) [excluded addObject:app];
                    }
                    self.filter = [[SCContentFilter alloc] initWithDisplay:chosen
                        excludingApplications:excluded exceptingWindows:@[]];
                    if (!self.filter) { [self unavailable]; return; }
                    self.refresh = NSProcessInfo.processInfo.systemUptime;
                    [self sample];
                });
            }];
            return;
        }
        SCStreamConfiguration *config = [SCStreamConfiguration new];
        CGFloat scale = MIN(1,1440.0/MAX(self.bounds.size.width,self.bounds.size.height));
        config.width = MAX(2,round(self.bounds.size.width*scale));
        config.height = MAX(2,round(self.bounds.size.height*scale));
        config.showsCursor = NO;
        config.capturesAudio = NO;
        if (!self.stream && now>=self.restartAt) [self beginStream:config];
        uint64_t requested = mach_absolute_time();
        [SCScreenshotManager captureImageWithFilter:self.filter configuration:config
            completionHandler:^(CGImageRef image, NSError *error) {
            id snapshot = (__bridge id)image;
            NSData *signature = image ? fingerprint(image) : nil;
            dispatch_async(dispatch_get_main_queue(), ^{
                if (token!=self.generation) return;
                self.busy = NO;
                if (error || !signature) {
                    if (!self.stream) [self unavailable];
                    return;
                }
                [self accept:snapshot signature:signature stamp:requested];
            });
        }];
    }
}
- (void)verifyChange {
    if (!self.active || !self.last || NSProcessInfo.processInfo.systemUptime-self.time>1.5) {
        self.report(@"输入已发出 · 无可用画面核对");
        return;
    }
    self.actionStamp = mach_absolute_time();
    self.before = self.last;
    if (!self.stream) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,32*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
            if (self.before && !self.stream) [self sample];
        });
    }
    NSUInteger token = ++self.check;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),dispatch_get_main_queue(),^{
        if (token!=self.check || !self.before) return;
        self.before = nil;
        self.report(@"未检测到明显变化 · 请核对目标");
    });
}
- (void)find:(NSString *)name {
    if (IsSecureEventInputEnabled() || !self.active || !self.frame || NSProcessInfo.processInfo.systemUptime-self.time > 1.5) {
        self.report(@"没有可用的屏幕画面 · 请检查屏幕录制权限");
        return;
    }
    NSUInteger token = self.generation, request = ++lookupID;
    NSRect bounds = self.bounds;
    id snapshot = self.frame;
    NSData *base = self.last;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        VNRecognizeTextRequest *ocr = [VNRecognizeTextRequest new];
        ocr.recognitionLanguages = @[@"zh-Hans",@"en-US"];
        VNImageRequestHandler *handler = [[VNImageRequestHandler alloc]
            initWithCGImage:(__bridge CGImageRef)snapshot options:@{}];
        CGRect rect = CGRectZero;
        NSUInteger count = 0;
        if ([handler performRequests:@[ocr] error:nil]) {
            for (VNRecognizedTextObservation *line in ocr.results) {
                VNRecognizedText *best = [line topCandidates:1].firstObject;
                if (best.confidence >= .6 && [best.string localizedCaseInsensitiveContainsString:name]) {
                    rect = line.boundingBox;
                    count++;
                }
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            if (token!=self.generation || request!=lookupID || !self.active) return;
            if (count!=1 || !self.last || different(base,self.last) || IsSecureEventInputEnabled()) {
                self.report(@"没有唯一、稳定的文字匹配");
                return;
            }
            AirMatch *mark = [AirMatch new];
            mark.rect = CGRectMake(NSMinX(bounds)+rect.origin.x*bounds.size.width,
                NSMaxY(NSScreen.screens.firstObject.frame)-NSMinY(bounds)-CGRectGetMaxY(rect)*bounds.size.height,
                rect.size.width*bounds.size.width,rect.size.height*bounds.size.height);
            pointTo(mark);
            self.report(@"已标出匹配文字");
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,4*NSEC_PER_SEC),dispatch_get_main_queue(),^{
                if (request==lookupID) forgetTarget();
            });
        });
    });
}
@end
