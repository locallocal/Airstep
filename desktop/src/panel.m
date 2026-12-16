// AppKit view binding. The Rust state machine owns all decisions and the child process.
#import <AppKit/AppKit.h>
#import <stdbool.h>

typedef void (*AirEvent)(int, const char *);
enum { Tick, Ask, Confirm, Full, Stop, Collapse, Escape, Unlock, Quit };

@interface AirPanel : NSObject <NSApplicationDelegate>
@property(nonatomic, strong) NSStatusItem *item;
@property(nonatomic, strong) NSPanel *window;
@property(nonatomic, strong) NSTextField *mode, *input;
@property(nonatomic, strong) NSTextView *response;
@property(nonatomic, strong) NSButton *submit, *confirm, *full, *unlock;
@property(nonatomic) AirEvent send;
@end

static AirPanel *panel;

static NSTextField *label(NSString *value, CGFloat size, NSFontWeight weight, NSRect frame) {
    NSTextField *v = [NSTextField labelWithString:value];
    v.font = [NSFont systemFontOfSize:size weight:weight];
    v.frame = frame;
    return v;
}

static NSButton *button(NSString *title, SEL selector, NSRect frame) {
    NSButton *b = [NSButton buttonWithTitle:title target:panel action:selector];
    b.bezelStyle = NSBezelStyleRounded;
    b.frame = frame;
    return b;
}

static NSImage *mark(void) {
    NSImage *image = [NSImage imageWithSize:NSMakeSize(20, 18) flipped:NO
        drawingHandler:^BOOL(NSRect rect) {
            (void)rect;
            NSBezierPath *p = NSBezierPath.bezierPath;
            [p moveToPoint:NSMakePoint(1, 2)];
            [p lineToPoint:NSMakePoint(9.7, 17)];
            [p lineToPoint:NSMakePoint(13.3, 10.9)];
            [p lineToPoint:NSMakePoint(8.1, 2)];
            [p closePath];
            [p moveToPoint:NSMakePoint(10.4, 2)];
            [p lineToPoint:NSMakePoint(14.9, 9.4)];
            [p lineToPoint:NSMakePoint(19.2, 2)];
            [p closePath];
            [NSColor.blackColor setFill];
            [p fill];
            return YES;
        }];
    image.template = YES;
    return image;
}

@implementation AirPanel
- (void)applicationDidFinishLaunching:(NSNotification *)note {
    (void)note;
    self.item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
    self.item.button.image = mark();
    self.item.button.toolTip = @"Airstep · 展开或收起";
    [self.item.button setAccessibilityLabel:@"Airstep"];
    self.item.button.target = self;
    self.item.button.action = @selector(toggle:);
    [self.item.button sendActionOn:NSEventMaskLeftMouseUp | NSEventMaskRightMouseUp];

    // An accessory application has no default Edit menu. Supply standard field shortcuts.
    NSMenu *bar = [NSMenu new];
    NSMenuItem *editItem = [bar addItemWithTitle:@"编辑" action:NULL keyEquivalent:@""];
    NSMenu *edit = [[NSMenu alloc] initWithTitle:@"编辑"];
    [edit addItemWithTitle:@"剪切" action:@selector(cut:) keyEquivalent:@"x"];
    [edit addItemWithTitle:@"复制" action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:@"粘贴" action:@selector(paste:) keyEquivalent:@"v"];
    [edit addItemWithTitle:@"全选" action:@selector(selectAll:) keyEquivalent:@"a"];
    editItem.submenu = edit;
    NSApp.mainMenu = bar;

    // Keep the panel visible during F8 handoff without stealing focus back.
    self.window = [[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,388,252)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskFullSizeContentView
        backing:NSBackingStoreBuffered defer:NO];
    self.window.title = @"Airstep";
    self.window.titlebarAppearsTransparent = YES;
    self.window.titleVisibility = NSWindowTitleHidden;
    self.window.hidesOnDeactivate = NO;
    self.window.movableByWindowBackground = YES;
    self.window.floatingPanel = YES;
    self.window.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace |
                                     NSWindowCollectionBehaviorFullScreenAuxiliary;
    NSView *view = self.window.contentView;
    [view addSubview:label(@"Airstep", 18, NSFontWeightBold, NSMakeRect(18,211,100,26))];
    self.mode = label(@"启动中",12,NSFontWeightMedium,NSMakeRect(109,213,105,19));
    self.mode.textColor = NSColor.secondaryLabelColor;
    [view addSubview:self.mode];
    NSButton *stop = button(@"停止", @selector(stopTask:), NSMakeRect(234,207,68,32));
    stop.contentTintColor = NSColor.systemRedColor;
    [view addSubview:stop];
    [view addSubview:button(@"收起", @selector(toggle:), NSMakeRect(311,207,65,32))];

    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(15,116,358,80)];
    scroll.hasVerticalScroller = YES;
    scroll.drawsBackground = NO;
    self.response = [[NSTextView alloc] initWithFrame:scroll.contentView.bounds];
    self.response.editable = NO;
    self.response.drawsBackground = NO;
    self.response.font = [NSFont systemFontOfSize:14];
    self.response.textColor = NSColor.labelColor;
    self.response.string = @"正在连接本机助手…";
    self.response.textContainer.widthTracksTextView = YES;
    self.response.autoresizingMask = NSViewWidthSizable;
    scroll.documentView = self.response;
    [view addSubview:scroll];

    self.input = [[NSTextField alloc] initWithFrame:NSMakeRect(18,64,264,32)];
    self.input.bezelStyle = NSTextFieldRoundedBezel;
    self.input.placeholderString = @"输入问题或桌面指令";
    self.input.font = [NSFont systemFontOfSize:14];
    self.input.target = self;
    [(NSTextFieldCell *)self.input.cell setSendsActionOnEndEditing:NO];
    self.input.action = @selector(ask:);
    self.input.enabled = NO;
    [view addSubview:self.input];
    self.submit = button(@"发送", @selector(ask:), NSMakeRect(294,64,82,32));
    self.submit.bezelColor = NSColor.systemTealColor;
    self.submit.enabled = NO;
    [view addSubview:self.submit];
    self.full = button(@"语音与屏幕…", @selector(fullPanel:), NSMakeRect(16,13,122,33));
    self.full.enabled = NO;
    self.full.toolTip = @"在浏览器打开完整面板";
    [view addSubview:self.full];
    self.confirm = button(@"确认这一步", @selector(approve:), NSMakeRect(143,13,125,33));
    self.confirm.hidden = YES;
    self.confirm.bezelColor = NSColor.systemTealColor;
    [view addSubview:self.confirm];
    self.unlock = button(@"解除锁定", @selector(unlockTask:), self.confirm.frame);
    self.unlock.hidden = YES;
    [view addSubview:self.unlock];
    [view addSubview:button(@"退出", @selector(quit:), NSMakeRect(304,13,72,33))];

    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent *(NSEvent *event) {
        if (event.keyCode != 53) return event;
        if (!event.isARepeat) panel.send(Escape, NULL);
        return nil;
    }];
    NSTimer *timer = [NSTimer timerWithTimeInterval:0.08 repeats:YES block:^(NSTimer *t) {
        (void)t;
        panel.send(Tick, NULL);
    }];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
    self.send(Tick, NULL);
    if ([NSProcessInfo.processInfo.arguments containsObject:@"--show"]) [self toggle:nil];
#ifdef AIR_E2E_TEST
#import "../tests/native.inc"
#endif
#ifdef AIR_VIEW_TEST
    dispatch_async(dispatch_get_main_queue(), ^{
        NSCAssert(!panel.window.visible && panel.item.button.image != nil, @"icon-only startup");
        [panel.item.button performClick:nil];
        NSCAssert(panel.window.visible, @"expand");
        panel.input.stringValue = @"向下滚动";
        [panel.submit performClick:nil];
        NSCAssert(!panel.confirm.hidden, @"confirmation must be a separate button");
        [panel stopTask:nil];
        [panel toggle:nil];
        NSCAssert(!panel.window.visible, @"collapse");
        [panel quit:nil];
    });
#endif
}
- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)visible {
    (void)app;
    if (!visible && self.window && !self.window.visible) [self toggle:nil];
    return YES;
}
- (void)toggle:(id)sender {
    (void)sender;
    if (self.window.visible) {
        self.send(Collapse, NULL);
        [self.window orderOut:nil];
        return;
    }
    NSWindow *icon = self.item.button.window;
    NSRect visible = (icon.screen ?: NSScreen.mainScreen).visibleFrame;
    CGFloat x = MAX(NSMinX(visible)+8, MIN(NSMidX(icon.frame)-194, NSMaxX(visible)-396));
    [self.window setFrameTopLeftPoint:NSMakePoint(x, NSMaxY(visible)-5)];
    [NSApp activateIgnoringOtherApps:YES];
    [self.window makeKeyAndOrderFront:nil];
    if (self.input.enabled) [self.window makeFirstResponder:self.input];
}
- (void)ask:(id)sender {
    (void)sender;
    if (!self.input.enabled) return;
    NSString *text = self.input.stringValue;
    self.send(Ask, text.UTF8String);
    if (!self.input.enabled) self.input.stringValue = @"";
}
- (void)approve:(id)sender { (void)sender; self.send(Confirm, NULL); }
- (void)stopTask:(id)sender { (void)sender; self.send(Stop, NULL); }
- (void)unlockTask:(id)sender { (void)sender; self.send(Unlock, NULL); }
- (void)fullPanel:(id)sender {
    (void)sender;
    self.send(Full, NULL);
    [self.window orderOut:nil];
}
- (void)quit:(id)sender {
    (void)sender;
    self.send(Quit, NULL);
    [NSApp stop:nil];
    // A timer or accessibility action may run outside sendEvent:. Wake the
    // AppKit event loop so Rust can reap the child even with no more clicks.
    [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
        location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil
        subtype:0 data1:0 data2:0] atStart:YES];
}
@end

void air_render(const char *mode, const char *text, bool idle, bool confirm, bool locked) {
    panel.mode.stringValue = [NSString stringWithUTF8String:mode];
    panel.mode.textColor = [panel.mode.stringValue isEqualToString:@"仅预演"] ?
        NSColor.systemTealColor : NSColor.systemOrangeColor;
    panel.response.string = [NSString stringWithUTF8String:text];
    [panel.response scrollRangeToVisible:NSMakeRange(0, 0)];
    panel.input.enabled = panel.submit.enabled = panel.full.enabled = idle;
    panel.confirm.hidden = !confirm;
    panel.unlock.hidden = !locked;
    if (panel.window.keyWindow && idle) [panel.window makeFirstResponder:panel.input];
}

void air_run(AirEvent callback) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory];
        panel = AirPanel.new;
        panel.send = callback;
        app.delegate = panel;
        [app run];
    }
}
