#import <ApplicationServices/ApplicationServices.h>

#import "target.h"
#import "trash.h"
static void didInput(BOOL sent);
static BOOL sameTarget(void);
static uint64_t afterStamp;
static double actionAt;
static NSString *insertText;
static id inputField, typedField, typedWindow;
static NSString *typedQuery;

static BOOL defaultBrowser(void) {
    NSURL *app = NSWorkspace.sharedWorkspace.frontmostApplication.bundleURL;
    return app && [app.standardizedURL isEqual:airDestination(7).standardizedURL];
}

static BOOL locationField(NSArray *fields, id window) {
    if (fields.count!=7 || ![fields[0] isEqual:window] ||
        ![fields[1] isEqual:@"AXTextField"] || ![fields[2] isEqual:@YES] ||
        [fields[3] isEqual:@"AXSecureTextField"]) return NO;
    // Optional attributes may be AX errors. Only match actual strings.
    for (NSUInteger i=4;i<7;i++) {
        if (![fields[i] isKindOfClass:NSString.class]) continue;
        for (NSString *part in @[@"address",@"location",@"omnibox",@"url",@"地址",@"网址",@"智能搜索"]) {
            if ([fields[i] localizedCaseInsensitiveContainsString:part]) return YES;
        }
    }
    return NO;
}

// Batch attributes per node, without caching across observations or input.
// Require a text control in the default browser's own toolbar.
static BOOL addressBar(id field, id window) {
    if (!field || !window || CFGetTypeID((__bridge CFTypeRef)field)!=AXUIElementGetTypeID() ||
        !defaultBrowser()) return NO;
    NSArray *fields = attributes((__bridge AXUIElementRef)field,
        @[@"AXWindow",@"AXRole",@"AXEnabled",@"AXSubrole",@"AXIdentifier",@"AXDescription",@"AXTitle"]);
    if (!locationField(fields,window)) return NO;
    BOOL toolbar = NO;
    for (int i=0;i<16 && field;i++) {
        if (CFGetTypeID((__bridge CFTypeRef)field)!=AXUIElementGetTypeID()) return NO;
        NSArray *node = attributes((__bridge AXUIElementRef)field,@[@"AXRole",@"AXParent"]);
        NSString *role = node[0];
        if (![role isKindOfClass:NSString.class]) return NO;
        if ([role isEqual:@"AXWebArea"] || [role isEqual:@"AXSheet"]) return NO;
        if ([role isEqual:@"AXToolbar"]) toolbar = YES;
        if ([field isEqual:window]) return toolbar;
        field=node[1];
    }
    return NO;
}
static void clearTyped(void) { typedField = typedWindow = nil; typedQuery = nil; }

// Some browser toolbars allow a value write but no selected-text write.
// Never overwrite an existing unselected address or use this in web content.
static BOOL wholeAddress(id value, CFRange range) {
    return [value isKindOfClass:NSString.class] && range.location==0 &&
        range.length>=0 && (NSUInteger)range.length==[value length];
}

// A passive monitor guards a pending command or recent navigation window.
// No key characters are retained.
typedef struct {
    int kind, value;
    BOOL cancelled;
    pid_t pid;
    AXUIElementRef window;
    CFTimeInterval expires, dispatchAt;
    CFMachPortRef tap;
    CFRunLoopSourceRef source;
} AirHandoff;

static AirHandoff handoff;
// Bind scroll to the point under the cursor at command start. Moving the
// cursor later must neither redirect the wheel nor move the user's cursor.
static CGPoint scrollAnchor;
static BOOL scrollAnchorValid;
static void rememberScrollAnchor(void) {
    CGEventRef event=CGEventCreate(NULL);
    scrollAnchorValid=event!=NULL;
    if (event) {
        scrollAnchor=CGEventGetLocation(event);
        CFRelease(event);
    }
}

static void disarm(void) {
    if (handoff.source) {
        CFRunLoopRemoveSource(CFRunLoopGetMain(), handoff.source, kCFRunLoopCommonModes);
        CFRelease(handoff.source);
    }
    if (handoff.tap) {
        CFMachPortInvalidate(handoff.tap);
        CFRelease(handoff.tap);
    }
    if (handoff.window) CFRelease(handoff.window);
    handoff = (AirHandoff){0};
    insertText = inputField = nil;
}

static BOOL canDrive(void) {
    return AXIsProcessTrusted() && CGPreflightListenEventAccess() && CGPreflightPostEventAccess();
}

static BOOL unmodified(CGEventFlags flags) {
    return !(flags & (kCGEventFlagMaskCommand | kCGEventFlagMaskControl |
                     kCGEventFlagMaskAlternate | kCGEventFlagMaskShift));
}

static CGEventRef observe(CGEventTapProxy proxy, CGEventType type, CGEventRef event, void *data) {
    (void)proxy; (void)data;
    if (!handoff.kind || handoff.cancelled) return event;
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput || !event) {
        handoff.cancelled = YES;
        return event;
    }
    if (type==kCGEventMouseMoved) return event;
    if (CGEventGetIntegerValueField(event,kCGEventSourceUnixProcessID) != getpid())
        handoff.cancelled = YES;
    return event;
}

static AXUIElementRef focusedWindow(pid_t pid) {
    if (pid <= 0 || pid == NSProcessInfo.processInfo.processIdentifier ||
        NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != pid) return NULL;
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    AXUIElementSetMessagingTimeout(app,.15);
    CFTypeRef value = NULL;
    AXUIElementCopyAttributeValue(app,kAXFocusedWindowAttribute,&value);
    CFRelease(app);
    if (value && CFGetTypeID(value) != AXUIElementGetTypeID()) {
        CFRelease(value);
        value = NULL;
    }
    return (AXUIElementRef)value;
}

static void handoffTick(void);
#ifdef AIR_E2E_TEST
static int simulatedDirect, simulatedKind;
static NSString *simulatedText;
#endif
void air_input(int kind, int arg) {
    if (!kind || panel.guide) { disarm(); return; }
    if (handoff.kind) return;
    handoff.kind = kind;
    handoff.value = arg;
    double now = NSProcessInfo.processInfo.systemUptime;
    handoff.expires = now + 0.8;
    handoff.dispatchAt = now + 0.025;
    // Give the main loop a chance to process stop, focus and input events.
    // The timer in panel.m is also a fallback for a delayed main queue.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,26*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
        handoffTick();
    });
#if defined(AIR_E2E_TEST) || defined(AIR_VIEW_TEST)
    return;
#endif
    if (!canDrive() || IsSecureEventInputEnabled() ||
        !unmodified(CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState))) {
        handoff.cancelled = YES;
        return;
    }
    handoff.pid = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
    CGEventMask events = CGEventMaskBit(kCGEventKeyDown) | CGEventMaskBit(kCGEventKeyUp) |
        CGEventMaskBit(kCGEventFlagsChanged) |
        CGEventMaskBit(kCGEventLeftMouseDown) | CGEventMaskBit(kCGEventLeftMouseUp) |
        CGEventMaskBit(kCGEventRightMouseDown) | CGEventMaskBit(kCGEventRightMouseUp) |
        CGEventMaskBit(kCGEventOtherMouseDown) | CGEventMaskBit(kCGEventOtherMouseUp) |
        CGEventMaskBit(kCGEventLeftMouseDragged) | CGEventMaskBit(kCGEventRightMouseDragged) |
        CGEventMaskBit(kCGEventOtherMouseDragged) | CGEventMaskBit(kCGEventScrollWheel);
    handoff.tap = CGEventTapCreate(kCGSessionEventTap,kCGHeadInsertEventTap,
        kCGEventTapOptionListenOnly,events,observe,NULL);
    if (!handoff.tap) { handoff.cancelled = YES; return; }
    handoff.source = CFMachPortCreateRunLoopSource(NULL,handoff.tap,0);
    if (!handoff.source) { handoff.cancelled = YES; return; }
    CFRunLoopAddSource(CFRunLoopGetMain(),handoff.source,kCFRunLoopCommonModes);
    CGEventTapEnable(handoff.tap,true);
    handoff.window = focusedWindow(handoff.pid);
    if (!handoff.window) handoff.cancelled = YES;
}

static BOOL performGesture(void) {
    AXUIElementRef current = focusedWindow(handoff.pid);
    BOOL same = current && handoff.window && CFEqual(current,handoff.window);
    if (current) CFRelease(current);
    if (!same || !canDrive() || IsSecureEventInputEnabled()) return NO;
    if (handoff.kind==6 || handoff.kind==7) {
        BOOL submit = handoff.kind==7;
        if (!defaultBrowser()) return NO;
        if (submit) {
            id field = focusedField(handoff.pid);
            if (!typedQuery.length || ![typedField isEqual:field] ||
                ![typedWindow isEqual:(__bridge id)handoff.window] || !addressBar(field,typedWindow) ||
                ![typedQuery isEqual:axValue(field,kAXValueAttribute)] ||
                ![focusedField(handoff.pid) isEqual:field]) {
                AIR_STAGE("submit-binding-mismatch");
                return NO;
            }
        }
        CGKeyCode key = submit ? kVK_Return : kVK_ANSI_L;
        CGEventRef down = CGEventCreateKeyboardEvent(NULL,key,true);
        CGEventRef up = CGEventCreateKeyboardEvent(NULL,key,false);
        BOOL ok = down && up && !handoff.cancelled && handoff.tap && CGEventTapIsEnabled(handoff.tap)
            && unmodified(CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState))
            && !IsSecureEventInputEnabled() && NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier==handoff.pid
            && NSProcessInfo.processInfo.systemUptime<handoff.expires;
        if (ok) {
            CGEventSetFlags(down,submit ? 0 : kCGEventFlagMaskCommand);
            CGEventSetFlags(up,submit ? 0 : kCGEventFlagMaskCommand);
            actionAt = NSProcessInfo.processInfo.systemUptime;
            afterStamp = mach_absolute_time();
            CGEventPost(kCGHIDEventTap,down);
            CGEventPost(kCGHIDEventTap,up);
        }
        if (down) CFRelease(down);
        if (up) CFRelease(up);
        clearTyped();
        return ok;
    }
    if (handoff.kind == 5) {
        id field = focusedField(handoff.pid);
        NSString *role = axValue(field,kAXRoleAttribute);
        NSString *subrole = axValue(field,kAXSubroleAttribute);
        NSString *app = NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier;
        if (!field || ![field isEqual:inputField] || !insertText.length ||
            ![@[@"AXTextField",@"AXTextArea"] containsObject:role] ||
            [subrole isEqual:@"AXSecureTextField"] || ![axValue(field,kAXWindowAttribute) isEqual:(__bridge id)handoff.window] ||
            ![axValue(field,kAXEnabledAttribute) isEqual:@YES] ||
            [@[@"com.apple.Terminal",@"com.googlecode.iterm2",@"dev.warp.Warp-Stable"] containsObject:app]) return NO;
        AXUIElementRef node = (__bridge AXUIElementRef)field;
        BOOL address = addressBar(field,(__bridge id)handoff.window);
        if (address && [insertText rangeOfCharacterFromSet:
                [NSCharacterSet characterSetWithCharactersInString:@":/\\@?#.。"]].location!=NSNotFound) return NO;
        Boolean editable = false;
        NSValue *range = axValue(field,kAXSelectedTextRangeAttribute);
        CFRange selectionRange;
        if (!range || CFGetTypeID((__bridge CFTypeRef)range)!=AXValueGetTypeID() ||
            !AXValueGetValue((__bridge AXValueRef)range,kAXValueCFRangeType,&selectionRange) ||
            (!address && selectionRange.length!=0)) {
            AIR_STAGE("selection-unavailable");
            return NO;
        }
        CFStringRef attribute = kAXSelectedTextAttribute;
        if (AXUIElementIsAttributeSettable(node,attribute,&editable)!=kAXErrorSuccess || !editable) {
            attribute = kAXValueAttribute;
            if (!address || !wholeAddress(axValue(field,kAXValueAttribute),selectionRange) ||
                AXUIElementIsAttributeSettable(node,attribute,&editable)!=kAXErrorSuccess || !editable) {
                AIR_STAGE("text-not-writable");
                return NO;
            }
            AIR_STAGE("address-value");
        }
        if (![focusedField(handoff.pid) isEqual:field] || handoff.cancelled || IsSecureEventInputEnabled() ||
            !handoff.tap || !CGEventTapIsEnabled(handoff.tap) ||
            !unmodified(CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState)) ||
            NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=handoff.pid ||
            NSProcessInfo.processInfo.systemUptime>=handoff.expires) return NO;
        actionAt = NSProcessInfo.processInfo.systemUptime;
        afterStamp = mach_absolute_time();
        BOOL ok = AXUIElementSetAttributeValue(node,attribute,(__bridge CFStringRef)insertText)==kAXErrorSuccess;
        if (!ok) { AIR_STAGE("text-write-failed"); }
        if (ok && address) {
            typedField = field;
            typedWindow = (__bridge id)handoff.window;
            typedQuery = insertText;
        }
        return ok;
    }
    if (handoff.kind == 4) {
        AirMatch *match = selection;
        if (!match || match.pid != handoff.pid || ![match.window isEqual:(__bridge id)handoff.window]
            || !stillVisible(match) || handoff.cancelled || !handoff.tap || !CGEventTapIsEnabled(handoff.tap)
            || IsSecureEventInputEnabled() || !unmodified(CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState))
            || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != handoff.pid
            || NSProcessInfo.processInfo.systemUptime >= handoff.expires) return NO;
        actionAt = NSProcessInfo.processInfo.systemUptime;
        afterStamp = mach_absolute_time();
        return AXUIElementPerformAction((__bridge AXUIElementRef)match.element,kAXPressAction)==kAXErrorSuccess;
    }
    if (handoff.kind == 1) {
        if (!scrollAnchorValid) return NO;
        AXUIElementRef system = AXUIElementCreateSystemWide(), hit = NULL;
        AXUIElementSetMessagingTimeout(system, .15);
        AXUIElementCopyElementAtPosition(system,scrollAnchor.x,scrollAnchor.y,&hit);
        CFRelease(system);
        if (!hit) return NO;
        CFTypeRef target = NULL;
        AXUIElementSetMessagingTimeout(hit,.15);
        AXUIElementCopyAttributeValue(hit,kAXWindowAttribute,&target);
        BOOL inside = target && CFEqual(target,handoff.window);
        if (target) CFRelease(target);
        CFRelease(hit);
        if (!inside) return NO;
    }
    CGEventRef first = NULL, last = NULL;
    switch (handoff.kind) {
        case 1:
            if (handoff.value == 0 || handoff.value < -5 || handoff.value > 5) return NO;
            first = CGEventCreateScrollWheelEvent(NULL,kCGScrollEventUnitLine,1,handoff.value);
            if (first) CGEventSetLocation(first,scrollAnchor);
            break;
        case 2:
            switch (handoff.value) {
                case 48: case 116: case 121: case 123: case 124: case 125: case 126: break;
                default: return NO;
            }
            first = CGEventCreateKeyboardEvent(NULL,handoff.value,true);
            last = CGEventCreateKeyboardEvent(NULL,handoff.value,false);
            break;
        default: return NO;
    }
    BOOL ok = first && (handoff.kind==1 || last) && !handoff.cancelled &&
        handoff.tap && CGEventTapIsEnabled(handoff.tap) && !IsSecureEventInputEnabled() &&
        unmodified(CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState)) &&
        NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier == handoff.pid &&
        NSProcessInfo.processInfo.systemUptime < handoff.expires;
    if (ok) {
        actionAt = NSProcessInfo.processInfo.systemUptime;
        afterStamp = mach_absolute_time();
        CGEventPost(kCGHIDEventTap, first);
        if (last) CGEventPost(kCGHIDEventTap, last);
    }
    if (first) CFRelease(first);
    if (last) CFRelease(last);
    return ok;
}

static void handoffTick(void) {
    if (!handoff.kind) return;
    double now = NSProcessInfo.processInfo.systemUptime;
    if (!handoff.cancelled && now < handoff.dispatchAt) return;
#ifdef AIR_E2E_TEST
    BOOL sent = !handoff.cancelled && now < handoff.expires;
    if (sent) { actionAt=now; simulatedDirect++; simulatedKind = handoff.kind; simulatedText = insertText; }
#else
    BOOL sent = !handoff.cancelled && handoff.tap && CGEventTapIsEnabled(handoff.tap) &&
                now < handoff.expires && sameTarget() && performGesture();
#endif
    disarm();
    didInput(sent);
}
