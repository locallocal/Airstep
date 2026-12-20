// Local acceptance test. Never use an existing profile, press Return, or read a page.
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#import "../src/instruments.h"
#import "../src/open.h"
#define AIR_STAGE(label) puts(label)
@interface AddressHost : NSObject
@property BOOL guide;
@end
@implementation AddressHost
@end
static AddressHost *panel;
#import "../src/drive.h"

static NSTask *browser;
static NSURL *profile;
static id original;
static int step;
static double started;
static BOOL sameTarget(void) {
    return browser.running && handoff.pid==browser.processIdentifier &&
        NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier==browser.processIdentifier &&
        [original isEqual:(__bridge id)handoff.window];
}
static void finish(NSString *result) {
    disarm();
    puts(result.UTF8String);
    if (browser.running) {
        [browser terminate];
        for (int i=0;i<60 && browser.running;i++) [NSThread sleepForTimeInterval:.05];
    }
    if (!browser.running && profile) [NSFileManager.defaultManager removeItemAtURL:profile error:NULL];
    exit([result hasPrefix:@"PASS"] ? 0 : 1);
}
static void runStep(void);
static void didInput(BOOL sent) {
    if (!sent || !inputVerified) {
        if (browser.running && NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier==browser.processIdentifier) {
            id field=focusedField(browser.processIdentifier);
            for (int i=0;field && i<16;i++) {
                id role=axValue(field,kAXRoleAttribute);
                if (![role isKindOfClass:NSString.class]) break;
                printf("role %s\n",[role UTF8String]);
                if ([role isEqual:@"AXWindow"]) break;
                field=axValue(field,kAXParentAttribute);
            }
        }
        finish(inputFailure ?: @"FAIL no receipt");
    }
    printf("verified step %d %.1f ms\n",step,(NSProcessInfo.processInfo.systemUptime-started)*1000);
    ++step;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,200*NSEC_PER_MSEC),dispatch_get_main_queue(),^{ runStep(); });
}
static void runStep(void) {
    if (!browser.running) finish(@"FAIL isolated browser closed");
    pid_t pid=browser.processIdentifier;
    id window=CFBridgingRelease(focusedWindow(pid));
    if (!original && !window) {
        NSRunningApplication *instance=[NSRunningApplication runningApplicationWithProcessIdentifier:pid];
        [instance activateWithOptions:0];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,150*NSEC_PER_MSEC),dispatch_get_main_queue(),^{ runStep(); });
        return;
    }
    if (!window || (original && ![original isEqual:window])) finish(@"FAIL isolated window changed");
    original=window;
    started=NSProcessInfo.processInfo.systemUptime;
    if (step==0) { air_input(6,0); return; }
    inputField=focusedField(pid);
    observedEdit=inspectEdit(inputField,window);
    if (!observedEdit.address || ![inputField isEqual:receiptField]) finish(@"FAIL address identity");
    printf("native address role %s, selected range known %d, AXValue writable %d\n",
        [axValue(inputField,kAXRoleAttribute) UTF8String], observedEdit.selection.location!=NSNotFound,
        settable((__bridge AXUIElementRef)inputField,kAXValueAttribute));
    if (step>1 && (![observedEdit.before isEqual:typedQuery] || ![typedWindow isEqual:window]))
        finish(@"FAIL changed after readback");
    if (step==3) finish(@"PASS address focus, literal write, replacement without reselecting, no Return");
    if (step==2) printf("previous text fully selected %d\n",NSEqualRanges(observedEdit.selection,NSMakeRange(0,observedEdit.before.length)));
    insertText=step==1 ? @"Airstep Orbit 42" : @"太空新闻 42";
    air_input(5,0);
}
int main(void) {
    @autoreleasepool {
        unsetenv("AIRSTEP_EMPTY_CLIPBOARD");
        [NSApplication sharedApplication];
        panel=AddressHost.new;
        NSString *log=[NSBundle.mainBundle.bundlePath.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"acceptance.log"];
        if (!freopen(log.fileSystemRepresentation,"w",stdout)) return 1;
        setbuf(stdout,NULL);
        printf("AX=%d Listen=%d Post=%d\n",AXIsProcessTrusted(),CGPreflightListenEventAccess(),CGPreflightPostEventAccess());
        if (!canDrive()) return 2;
        NSFileManager *fm=NSFileManager.defaultManager;
        profile=[fm.temporaryDirectory URLByAppendingPathComponent:NSUUID.UUID.UUIDString];
        NSURL *dir=[profile URLByAppendingPathComponent:@"Default"];
        if (![fm createDirectoryAtURL:dir withIntermediateDirectories:YES attributes:nil error:NULL] ||
            ![@"{\"search\":{\"suggest_enabled\":false}}" writeToURL:[dir URLByAppendingPathComponent:@"Preferences"]
                atomically:YES encoding:NSUTF8StringEncoding error:NULL]) return 3;
        browser=NSTask.new;
        browser.executableURL=[NSURL fileURLWithPath:@"/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"];
        browser.arguments=@[[@"--user-data-dir=" stringByAppendingString:profile.path],@"--no-first-run",
            @"--no-default-browser-check",@"--disable-background-networking",@"--disable-sync",
            @"--disable-extensions",@"--disable-component-update",@"--disable-default-apps",
            @"--host-resolver-rules=MAP * ~NOTFOUND",@"--proxy-server=http://127.0.0.1:1",@"about:blank"];
        browser.standardOutput=browser.standardError=NSFileHandle.fileHandleWithNullDevice;
        if (![browser launchAndReturnError:NULL]) finish(@"FAIL launch");
        [NSTimer scheduledTimerWithTimeInterval:.08 repeats:YES block:^(NSTimer *t){handoffTick();}];
        [NSTimer scheduledTimerWithTimeInterval:2 repeats:NO block:^(NSTimer *t){runStep();}];
        [NSTimer scheduledTimerWithTimeInterval:15 repeats:NO block:^(NSTimer *t){finish(@"FAIL timeout");}];
        [NSApp run];
    }
    return 0;
}
