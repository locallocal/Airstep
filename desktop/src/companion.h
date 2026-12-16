// A single click-through silhouette. The two cuts follow the app icon's fold.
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

- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    [NSGraphicsContext saveGraphicsState];
    NSAffineTransform *lift = [NSAffineTransform transform];
    [lift translateXBy:0 yBy:self.beat * 1.6];
    [lift concat];
    NSBezierPath *wing = NSBezierPath.bezierPath;
    [wing moveToPoint:NSMakePoint(5,30)];
    [wing curveToPoint:NSMakePoint(10,35) controlPoint1:NSMakePoint(4,34) controlPoint2:NSMakePoint(6,36)];
    [wing lineToPoint:NSMakePoint(31,28)];
    [wing curveToPoint:NSMakePoint(34,12) controlPoint1:NSMakePoint(38,26) controlPoint2:NSMakePoint(39,18)];
    [wing curveToPoint:NSMakePoint(16,10) controlPoint1:NSMakePoint(29,6) controlPoint2:NSMakePoint(21,6)];
    [wing lineToPoint:NSMakePoint(12,6)];
    [wing curveToPoint:NSMakePoint(9,8) controlPoint1:NSMakePoint(10,4) controlPoint2:NSMakePoint(9,5)];
    [wing closePath];
    [NSGraphicsContext saveGraphicsState];
    NSShadow *shadow = [NSShadow new];
    shadow.shadowBlurRadius = 3;
    shadow.shadowOffset = NSMakeSize(0,-1);
    shadow.shadowColor = [NSColor.blackColor colorWithAlphaComponent:.25];
    [shadow set];
    [[NSColor colorWithSRGBRed:.09 green:.105 blue:.12 alpha:1] setFill];
    [wing fill];
    [NSGraphicsContext restoreGraphicsState];
    [[NSColor.whiteColor colorWithAlphaComponent:.93] setStroke];
    wing.lineWidth = 1.5;
    [wing stroke];
    NSColor *ink = self.waiting ? NSColor.systemOrangeColor :
        self.hearing ? NSColor.systemMintColor : NSColor.whiteColor;
    [ink setFill];
    for (int i=0; i<2; i++) {
        CGFloat height = 7.5 + (i ? 2.2 : -2.2)*self.beat;
        NSRect eye = self.listening || self.waiting ? NSMakeRect(15+i*8,20.75-height/2,3.6,height) : NSMakeRect(14+i*8,19,5,2);
        [[NSBezierPath bezierPathWithRoundedRect:eye xRadius:1.8 yRadius:1.8] fill];
    }
    [NSGraphicsContext restoreGraphicsState];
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
