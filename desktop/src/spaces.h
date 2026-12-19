// macOS Spaces are navigated via running apps and their public AX windows.
// Never send a process inventory, private window titles or Space IDs to a model.
@interface AirSpaceTarget : NSObject
@property(strong) NSRunningApplication *app;
@property(strong) id window;
@end
@implementation AirSpaceTarget
@end

static AirSpaceTarget *switching;
static BOOL eligibleApplication(NSRunningApplication *app) {
    return app && !app.terminated && app.processIdentifier!=getpid() && app.localizedName.length &&
        app.activationPolicy==NSApplicationActivationPolicyRegular &&
        ![@[@"com.apple.Passwords",@"com.apple.keychainaccess"] containsObject:app.bundleIdentifier ?: @""];
}

static NSArray *fullScreenWindows(NSRunningApplication *app) {
    if (!AXIsProcessTrusted() || !eligibleApplication(app)) return @[];
    id root=CFBridgingRelease(AXUIElementCreateApplication(app.processIdentifier));
    id windows=axValue(root,kAXWindowsAttribute);
    if (![windows isKindOfClass:NSArray.class]) return @[];
    NSMutableArray *result=NSMutableArray.new;
    for (id window in windows) {
        if ([axValue(window,CFSTR("AXFullScreen")) isEqual:@YES]) [result addObject:window];
    }
    return result;
}

// Match spoken application names locally. A short name must uniquely match
// the last word of a running app name. Never resolve a file, scheme or command.
static NSInteger appMatch(NSString *name,NSString *request) {
    if (!name.length || !request.length) return 0;
    if ([name caseInsensitiveCompare:request]==NSOrderedSame) return 2;
    return [name.lowercaseString hasSuffix:[@" " stringByAppendingString:request.lowercaseString]] ? 1 : 0;
}

static AirSpaceTarget *runningTarget(NSString *name) {
    NSRunningApplication *match=nil;
    NSInteger best=0;
    for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
        if (!eligibleApplication(app)) continue;
        NSInteger score=appMatch(app.localizedName,name);
        if (score>best) { best=score; match=app; }
        else if (score==best) match=nil;
    }
    if (!match) return nil;
    AirSpaceTarget *target=AirSpaceTarget.new;
    target.app=match;
    // An app already in front must keep its current window, including a fullscreen Space.
    if (match.active) return target;
    NSArray *windows=fullScreenWindows(match);
    if (windows.count==1) target.window=windows.firstObject;
    return target;
}

static BOOL activateTarget(AirSpaceTarget *target) {
    if (!eligibleApplication(target.app)) return NO;
    if (target.window && ![fullScreenWindows(target.app) containsObject:target.window]) return NO;
    if (!target.app.active && ![target.app activateWithOptions:NSApplicationActivateIgnoringOtherApps]) return NO;
    if (target.window) {
        AXUIElementRef node=(__bridge AXUIElementRef)target.window;
        AXUIElementPerformAction(node,kAXRaiseAction);
    }
    return YES;
}

static BOOL switchVisible(AirSpaceTarget *target,CGDirectDisplayID display) {
    if (!target.app.active || target.app.terminated) return NO;
    id window=CFBridgingRelease(focusedWindow(target.app.processIdentifier));
    if (target.window && ![target.window isEqual:window]) return NO;
    if (!window) return !AXIsProcessTrusted();
    AXValueRef pos=(__bridge AXValueRef)axValue(window,kAXPositionAttribute);
    AXValueRef size=(__bridge AXValueRef)axValue(window,kAXSizeAttribute);
    CGPoint p; CGSize s;
    if (!pos || !size || CFGetTypeID(pos)!=AXValueGetTypeID() || CFGetTypeID(size)!=AXValueGetTypeID() ||
        !AXValueGetValue(pos,kAXValueCGPointType,&p) || !AXValueGetValue(size,kAXValueCGSizeType,&s)) return NO;
    return CGRectIntersectsRect((CGRect){p,s},CGDisplayBounds(display));
}
