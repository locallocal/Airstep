// Click-through cursor badge with a signal beacon.
@interface AirCompanion : NSView
@property(nonatomic) BOOL listening, waiting, hearing;
@property(nonatomic, strong) NSTimer *pulse;
@property(nonatomic) double beat;
@end

@implementation AirCompanion
- (void)setHearing:(BOOL)hearing {
    if (_hearing == hearing) return;
    _hearing = hearing;
    [self.pulse invalidate];
    self.pulse = nil;
    self.beat = 0;
    self.needsDisplay = YES;
    if (!hearing || NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) return;
    __weak AirCompanion *owner = self;
    double start = NSProcessInfo.processInfo.systemUptime;
    self.pulse = [NSTimer timerWithTimeInterval:1.0/30 repeats:YES block:^(NSTimer *timer) {
        AirCompanion *view = owner;
        if (!view || !view.hearing) { [timer invalidate]; return; }
        view.beat = sin((NSProcessInfo.processInfo.systemUptime-start)*14);
        view.needsDisplay = YES;
    }];
    [NSRunLoop.mainRunLoop addTimer:self.pulse forMode:NSRunLoopCommonModes];
}

- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)dirty {
    CGFloat y=4+self.beat*1.4;
    NSColor *beacon=self.waiting?amber():self.listening?signalRed():muted();
    box(NSMakeRect(4,y,34,34),10,tint(0x15181E),[NSColor.whiteColor colorWithAlphaComponent:.6]);
    steps(NSMakeRect(9,y+5,24,24),tint(0xF2F4F8),beacon);
    if (self.hearing) light(29.25,y+8.75,3.1+self.beat*.7,beacon,YES);
}
@end

static NSPanel *floating(NSSize size) {
    NSPanel *window = [[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,size.width,size.height)
        styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
        backing:NSBackingStoreBuffered defer:NO];
    window.opaque = NO;
    window.animationBehavior = NSWindowAnimationBehaviorNone;
    window.backgroundColor = NSColor.clearColor;
    window.ignoresMouseEvents = YES;
    window.hidesOnDeactivate = NO;
    window.level = NSFloatingWindowLevel;
    window.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces |
        NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorIgnoresCycle;
    window.sharingType = NSWindowSharingNone;
    return window;
}


// The badge travels independently of the system cursor. Keep both the
// caption and badge on the same side of the point or highlighted control.
static NSPoint badgePosition(NSRect area, NSRect anchor, CGFloat bubbleWidth, BOOL *right) {
    CGFloat room = 66 + (bubbleWidth>0 ? bubbleWidth+4 : 0);
    CGFloat leftSpace = NSMinX(anchor)-NSMinX(area);
    CGFloat rightSpace = NSMaxX(area)-NSMaxX(anchor);
    *right = rightSpace>=room || rightSpace>=leftSpace;
    CGFloat x = *right ? NSMaxX(anchor)+15 : NSMinX(anchor)-57;
    CGFloat y = NSMinY(anchor)-42;
    if (y<NSMinY(area)+5) y = NSMaxY(anchor)+5;
    return NSMakePoint(MAX(NSMinX(area)+4,MIN(NSMaxX(area)-46,x)),
                       MAX(NSMinY(area)+4,MIN(NSMaxY(area)-46,y)));
}
