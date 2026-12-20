// Isolated local Mac acceptance test. No microphone, screen capture, network,
// application launch by name, user text or real pasteboard access.
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#import "../src/instruments.h"
#define AIR_STAGE(label) fprintf(stdout,"stage %s\n",label)
@interface InputHost : NSObject
@property BOOL guide;
@end
@implementation InputHost
@end
static InputHost *panel;
static NSURL *airDestination(int unused) { return nil; }
#import "../src/drive.h"
#if CHECK_FULLSCREEN
#import "../src/spaces.h"
// Only the child knows the actual geometry after macOS creates its Space.
typedef struct { CGDirectDisplayID display; CGPoint centers[3]; } FixtureLayout;
static FixtureLayout layout;
#endif

static NSTask *fixture;
static NSWindow *window;
static id original;
static int stage;
static double startTime;
static BOOL sameTarget(void) {
    return fixture.running && handoff.pid==fixture.processIdentifier &&
        NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier==fixture.processIdentifier &&
        [original isEqual:(__bridge id)handoff.window];
}
static void finish(NSString *result) {
    printf("%s\n",result.UTF8String);
    disarm();
    if (fixture.running) [fixture terminate];
    exit([result hasPrefix:@"PASS"]?0:1);
}
static void next(void);
static void didInput(BOOL sent) {
    if (!sent || !inputVerified) finish(inputFailure ?: @"FAIL unverified");
    printf("verified step %d, %.1f ms\n",stage,1000*(NSProcessInfo.processInfo.systemUptime-startTime));
    ++stage;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,50*NSEC_PER_MSEC),dispatch_get_main_queue(),^{ next(); });
}
static void next(void) {
    pid_t pid=fixture.processIdentifier;
    if (!fixture.running || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=pid)
        finish(@"FAIL fixture not foreground");
    id win=CFBridgingRelease(focusedWindow(pid));
    if (!win || (original && ![win isEqual:original])) finish(@"FAIL fixture window changed");
    original=win;
#if CHECK_FULLSCREEN
    if (![axValue(win,CFSTR("AXFullScreen")) isEqual:@YES]) finish(@"FAIL not fullscreen");
    AirSpaceTarget *target=AirSpaceTarget.new;
    target.app=NSWorkspace.sharedWorkspace.frontmostApplication;
    target.window=win;
    if (!switchVisible(target,layout.display)) finish(@"FAIL fullscreen window not visible");
    CGRect bounds=CGDisplayBounds(layout.display);
    CGPoint center=layout.centers[stage/2];
    if (!CGRectContainsPoint(bounds,center)) finish(@"FAIL outside display");
    CGPoint point=inputPoint(bounds, floor(1000*(center.x-bounds.origin.x)/bounds.size.width),
                                    floor(1000*(center.y-bounds.origin.y)/bounds.size.height));
    printf("step %d AXFullScreen=1 visible=1\n",stage);
#else
    AXValueRef pos=(__bridge AXValueRef)axValue(win,kAXPositionAttribute);
    CGPoint point=CGPointZero;
    if (!pos || !AXValueGetValue(pos,kAXValueCGPointType,&point)) finish(@"FAIL position");
    // Content view is 440x300 under the title bar. Hit only the child we spawned.
    point.x+=170; point.y+=stage<2?75:stage<4?166:270;
#endif
    startTime=NSProcessInfo.processInfo.systemUptime;
    if (stage%2==0) {
        id target=fieldAtPoint(point,win);
        if (stage==4) {
            if (target) finish(@"FAIL secure field accepted");
            AXUIElementRef hit=NULL;
            AXUIElementRef app=AXUIElementCreateApplication(pid);
            AXUIElementCopyElementAtPosition(app,point.x,point.y,&hit);
            CFRelease(app);
            id actual=CFBridgingRelease(hit);
            if (![axValue(actual,kAXSubroleAttribute) isEqual:@"AXSecureTextField"]) finish(@"FAIL secure test point");
            finish(@"PASS native focus, insertion, readback and secure refusal");
        }
        if (!target) {
            AXUIElementRef hit=NULL,app=AXUIElementCreateApplication(pid);
            AXUIElementCopyElementAtPosition(app,point.x,point.y,&hit);
            CFRelease(app);
            id field=CFBridgingRelease(hit);
            printf("fixture role %s enabled %d window %d\n", [axValue(field,kAXRoleAttribute) UTF8String],
                [axValue(field,kAXEnabledAttribute) intValue], [axValue(field,kAXWindowAttribute) isEqual:win]);
            finish(@"FAIL no editable fixture at hit point");
        }
        wantedField=target;
        air_input(8,0);
    } else {
        inputField=focusedField(pid);
        observedEdit=inspectEdit(inputField,win);
        if (!observedEdit || observedEdit.before.length) finish(@"FAIL expected empty fixture");
        insertText=stage==1?@"Airstep 测试 42":@"轨道 Orbit 🌍";
        air_input(5,0);
    }
}

static void showFixture(void) {
    window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,440,300)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    window.title=@"Airstep · 输入验收（仅合成内容）";
    NSTextField *field=[[NSTextField alloc] initWithFrame:NSMakeRect(30,225,380,46)];
    field.placeholderString=@"单行文本";
    field.font=[NSFont systemFontOfSize:19];
    NSTextView *area=[[NSTextView alloc] initWithFrame:NSMakeRect(30,102,380,98)];
    area.font=field.font;
    area.richText=NO;
    NSSecureTextField *secret=[[NSSecureTextField alloc] initWithFrame:NSMakeRect(30,25,380,45)];
    secret.placeholderString=@"受保护控件 · 必须保持空白";
    [window.contentView addSubview:field];
    [window.contentView addSubview:area];
    [window.contentView addSubview:secret];
#if CHECK_FULLSCREEN
    window.styleMask |= NSWindowStyleMaskResizable | NSWindowStyleMaskClosable;
    window.collectionBehavior=NSWindowCollectionBehaviorFullScreenPrimary;
    NSArray *controls=@[field,area,secret];
    for (NSView *view in controls) view.autoresizingMask=NSViewMinXMargin|NSViewMaxXMargin|NSViewMinYMargin|NSViewMaxYMargin;
    [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidEnterFullScreenNotification
        object:window queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
            [window.contentView layoutSubtreeIfNeeded];
            layout.display=[window.screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
            for (NSUInteger i=0;i<3;i++) {
                NSView *view=controls[i];
                NSPoint center=NSMakePoint(NSMidX(view.bounds),NSMidY(view.bounds));
                NSPoint p=[window convertPointToScreen:[view convertPoint:center toView:nil]];
                layout.centers[i]=CGPointMake(p.x,NSMaxY(NSScreen.screens.firstObject.frame)-p.y);
            }
            fwrite(&layout,sizeof(layout),1,stdout);
            fflush(stdout);
        }];
#endif
    [window center];
    [window makeKeyAndOrderFront:nil];
    [window makeFirstResponder:area];
    [NSApp activateIgnoringOtherApps:YES];
#if CHECK_FULLSCREEN
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,250*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
        [window toggleFullScreen:nil];
    });
#endif
    [NSTimer scheduledTimerWithTimeInterval:15 repeats:NO block:^(NSTimer *timer){ exit(0); }];
}

int main(int argc,const char **argv) {
    @autoreleasepool {
        unsetenv("AIRSTEP_EMPTY_CLIPBOARD");
        [NSApplication sharedApplication];
        if ([NSBundle.mainBundle.bundleIdentifier hasSuffix:@".fixture"]) {
            [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
            dispatch_async(dispatch_get_main_queue(),^{ showFixture(); });
        } else {
            NSString *log=[NSBundle.mainBundle.bundlePath.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"acceptance.log"];
            if (!freopen(log.fileSystemRepresentation,"w",stdout)) return 1;
            setbuf(stdout,NULL);
            BOOL ax=AXIsProcessTrusted(), listen=CGPreflightListenEventAccess(), post=CGPreflightPostEventAccess();
            printf("AX=%d Listen=%d Post=%d\n",ax,listen,post);
            if (!(ax && listen && post)) return 2;
            panel=InputHost.new;
            dispatch_async(dispatch_get_main_queue(),^{
                fixture=NSTask.new;
                fixture.executableURL=[NSBundle.mainBundle.bundleURL URLByAppendingPathComponent:@"Contents/Helpers/Fixture.app/Contents/MacOS/Fixture"];
#if CHECK_FULLSCREEN
                NSPipe *ready=NSPipe.pipe;
                fixture.standardOutput=ready;
#endif
                if (![fixture launchAndReturnError:NULL]) finish(@"FAIL launch fixture");
#if CHECK_FULLSCREEN
                dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
                    NSData *data=[ready.fileHandleForReading readDataOfLength:sizeof(layout)];
                    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,400*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
                        if (data.length!=sizeof(layout)) finish(@"FAIL no fullscreen layout");
                        [data getBytes:&layout length:sizeof(layout)];
                        puts("NSWindowDidEnterFullScreen received");
                        next();
                    });
                });
#else
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW,1500*NSEC_PER_MSEC),dispatch_get_main_queue(),^{ next(); });
#endif
            });
            [NSTimer scheduledTimerWithTimeInterval:10 repeats:NO block:^(NSTimer *timer){ finish(@"FAIL timeout"); }];
        }
        [NSApp run];
    }
    return 0;
}
