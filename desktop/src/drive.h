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

// Browser capability comes from Launch Services, not an application-name preset.
static BOOL frontBrowser(void) {
    NSURL *app=NSWorkspace.sharedWorkspace.frontmostApplication.bundleURL.standardizedURL;
    if (!app) return NO;
    if ([app isEqual:airDestination(7).standardizedURL]) return YES;
    for (NSString *scheme in @[@"https://example.invalid/",@"http://example.invalid/"]) {
        NSArray *handlers=[NSWorkspace.sharedWorkspace URLsForApplicationsToOpenURL:[NSURL URLWithString:scheme]];
        if (![handlers containsObject:app]) return NO;
    }
    return YES;
}

static BOOL locationField(NSArray *fields, id window) {
    if (fields.count<7 || ![fields[0] isEqual:window] ||
        ![@[@"AXTextField",@"AXComboBox"] containsObject:fields[1]] ||
        ![fields[2] isEqual:@YES] || [fields[3] isEqual:@"AXSecureTextField"]) return NO;
    for (NSUInteger i=4;i<fields.count;i++) {
        if (![fields[i] isKindOfClass:NSString.class]) continue;
        for (NSString *part in @[@"address",@"location",@"omnibox",@"url",@"地址",@"網址",@"网址",@"智能搜索",@"智慧型搜尋"]) {
            if ([fields[i] localizedCaseInsensitiveContainsString:part]) return YES;
        }
    }
    return NO;
}

// Native browser chrome need not expose an AXToolbar. Walk to the observed
// window and never allow a page or a dialog to supply its own "Address" field.
static BOOL browserContainer(NSString *role) {
    return [role isKindOfClass:NSString.class] &&
        ![@[@"AXWebArea",@"AXSheet",@"AXDialog",@"AXPopover",@"AXMenu"] containsObject:role];
}

static BOOL addressBar(id field, id window) {
    if (!field || !window || CFGetTypeID((__bridge CFTypeRef)field)!=AXUIElementGetTypeID()) return NO;
    NSArray *fields=attributes((__bridge AXUIElementRef)field,
        @[@"AXWindow",@"AXRole",@"AXEnabled",@"AXSubrole",@"AXIdentifier",@"AXDescription",@"AXTitle",
          @"AXPlaceholderValue",@"AXHelp",@"AXRoleDescription"]);
    if (!locationField(fields,window) || !frontBrowser()) return NO;
    for (int i=0;i<32 && field;i++) {
        if ([field isEqual:window]) return YES;
        if (CFGetTypeID((__bridge CFTypeRef)field)!=AXUIElementGetTypeID()) return NO;
        NSArray *node=attributes((__bridge AXUIElementRef)field,@[@"AXRole",@"AXParent"]);
        if (!browserContainer(node[0])) return NO;
        field=node[1];
    }
    return NO;
}
static void clearTyped(void) { typedField = typedWindow = nil; typedQuery = nil; }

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

static void finishInputMonitor(void);
static void disarm(void) {
    finishInputMonitor();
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

// Tag Quartz packets because a downstream monitor may not retain the sender PID.
// Never infer takeover from pointer motion, a mouse button, a scroll tail,
// a modifier transition or a key release from before the task.
static int64_t eventStamp(void) {
    static int64_t stamp;
    static dispatch_once_t once;
    dispatch_once(&once,^{ arc4random_buf(&stamp,sizeof stamp); stamp|=1; });
    return stamp;
}

static BOOL manualKey(CGEventType type,CGEventRef event) {
    return type==kCGEventKeyDown && event &&
        CGEventGetIntegerValueField(event,kCGEventSourceUnixProcessID)!=getpid() &&
        CGEventGetIntegerValueField(event,kCGEventSourceUserData)!=eventStamp();
}

static void postInput(CGEventRef event) {
    CGEventSetIntegerValueField(event,kCGEventSourceUserData,eventStamp());
    CGEventPost(kCGHIDEventTap,event);
}

// Leaving Command on the final key-up can latch it in the session and
// block the next input. Apply modifiers only to the shortcut's key-down.
static void shortcutFlags(CGEventRef down, CGEventRef up, CGEventFlags flags) {
    CGEventSetFlags(down,flags);
    CGEventSetFlags(up,0);
}

static NSString *inputFailure;
static void cancelInput(NSString *reason) {
    handoff.cancelled=YES;
    inputFailure=reason;
}

static CGEventRef observe(CGEventTapProxy proxy, CGEventType type, CGEventRef event, void *data) {
    (void)proxy; (void)data;
    if (!handoff.kind || handoff.cancelled) return event;
    if (type==kCGEventTapDisabledByTimeout || type==kCGEventTapDisabledByUserInput || !event)
        cancelInput(@"输入暂停 · 键盘监听已中断");
    else if (manualKey(type,event))
        cancelInput(@"检测到键盘输入，任务已暂停");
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
    // Some apps publish a focused control before AXFocusedWindow is ready.
    if (!value) {
        id field=focusedField(pid);
        id parent=axValue(field,kAXWindowAttribute);
        pid_t owner=0;
        if (parent && CFGetTypeID((__bridge CFTypeRef)parent)==AXUIElementGetTypeID() &&
            AXUIElementGetPid((__bridge AXUIElementRef)parent,&owner)==kAXErrorSuccess && owner==pid)
            value=CFBridgingRetain(parent);
    }
    if (value && CFGetTypeID(value) != AXUIElementGetTypeID()) {
        CFRelease(value);
        value = NULL;
    }
    return (AXUIElementRef)value;
}

#import "input.h"
#ifdef AIR_E2E_TEST
static int simulatedDirect, simulatedKind;
static NSString *simulatedText;
#endif
void air_input(int kind, int arg) {
    if (!kind || panel.guide) { disarm(); return; }
    if (handoff.kind) return;
    inputFailure=nil; inputVerified=NO;
    handoff.kind = kind;
    handoff.value = arg;
    double now = NSProcessInfo.processInfo.systemUptime;
    handoff.expires = now + 0.8;
    handoff.dispatchAt = now + 0.008;
    // Give the main loop a chance to process stop, focus and input events.
    // The timer in panel.m is also a fallback for a delayed main queue.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,9*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
        handoffTick();
    });
#if defined(AIR_E2E_TEST) || defined(AIR_VIEW_TEST)
    return;
#endif
    if (!canDrive()) { cancelInput(@"输入暂停 · 请检查辅助功能和输入监控"); return; }
    if (IsSecureEventInputEnabled()) { cancelInput(@"当前为安全输入模式，已停止"); return; }
    handoff.pid = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
    CGEventMask events = CGEventMaskBit(kCGEventKeyDown);
    handoff.tap = CGEventTapCreate(kCGSessionEventTap,kCGHeadInsertEventTap,
        kCGEventTapOptionListenOnly,events,observe,NULL);
    if (!handoff.tap) { cancelInput(@"输入暂停 · 无法启动键盘监听"); return; }
    handoff.source = CFMachPortCreateRunLoopSource(NULL,handoff.tap,0);
    if (!handoff.source) { cancelInput(@"输入暂停 · 无法连接键盘监听"); return; }
    CFRunLoopAddSource(CFRunLoopGetMain(),handoff.source,kCFRunLoopCommonModes);
    CGEventTapEnable(handoff.tap,true);
    handoff.window = focusedWindow(handoff.pid);
    if (kind==5 || kind==6 || kind==8) beginInputMonitor();
}

static BOOL performGesture(void) {
    AXUIElementRef current = focusedWindow(handoff.pid);
    BOOL same = current && handoff.window && CFEqual(current,handoff.window);
    if (current) CFRelease(current);
    if (!same || !canDrive() || IsSecureEventInputEnabled()) return inputError(@"输入已取消 · 目标窗口改变或受保护");
    if (handoff.kind==8) {
        if (!wantedField || !editableRole(wantedField,(__bridge id)handoff.window) ||
            !inputTargetCurrent() || NSProcessInfo.processInfo.systemUptime>=handoff.expires)
            return inputError(@"无法确认目标输入框");
        actionAt=NSProcessInfo.processInfo.systemUptime;
        afterStamp=mach_absolute_time();
        if ([wantedField isEqual:focusedField(handoff.pid)]) return YES;
        AXError result=AXUIElementSetAttributeValue((__bridge AXUIElementRef)wantedField,kAXFocusedAttribute,kCFBooleanTrue);
        return result==kAXErrorSuccess || result==kAXErrorCannotComplete || inputError(@"目标控件拒绝聚焦");
    }
    if (handoff.kind==6 || handoff.kind==7) {
        BOOL submit = handoff.kind==7;
        if (!frontBrowser()) return inputError(@"当前窗口不是浏览器，请切回浏览器");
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
            shortcutFlags(down,up,submit ? 0 : kCGEventFlagMaskCommand);
            actionAt = NSProcessInfo.processInfo.systemUptime;
            afterStamp = mach_absolute_time();
            postInput(down);
            postInput(up);
        }
        if (down) CFRelease(down);
        if (up) CFRelease(up);
        clearTyped();
        return ok;
    }
    if (handoff.kind==5) return dispatchText(observedEdit,insertText);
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
        postInput(first);
        if (last) postInput(last);
    }
    if (first) CFRelease(first);
    if (last) CFRelease(last);
    return ok;
}

// Bind the acknowledgment to the next decision frame, even if only the caret moved.
static id receiptField, receiptWindow;
static NSString *receiptValue;
static void clearReceipt(void) {
    inputVerified=NO;
    receiptField=receiptWindow=receiptValue=nil;
}

static void checkInputReceipt(void) {
    if (!awaitingInput) return;
    // A posted shortcut can briefly report its own modifiers. Readback
    // posts nothing, so only check identity, monitoring and secure input.
    id window=(__bridge id)handoff.window;
    BOOL valid=!handoff.cancelled && handoff.tap && CGEventTapIsEnabled(handoff.tap) &&
        !IsSecureEventInputEnabled() &&
        NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier==handoff.pid;
    id current=valid ? CFBridgingRelease(focusedWindow(handoff.pid)) : nil;
    if (current && ![current isEqual:window]) valid=NO;
    id field=valid && current ? focusedField(handoff.pid) : nil;
    BOOL written=handoff.kind==5;
    BOOL matched=NO;
    if (written) {
        if (field && ![pendingEdit.field isEqual:field]) {
            valid=NO;
            inputFailure=@"写入后焦点已变化，未重复输入";
        }
        if (valid && field && editableRole(field,window) &&
            [pendingEdit.expected isEqual:axValue(field,kAXValueAttribute)]) {
            matched=YES;
            if (pendingEdit.address) {
                typedWindow=window; typedField=field; typedQuery=insertText;
            }
        }
    } else if (field && (handoff.kind==6 || [wantedField isEqual:field])) {
        AirEdit *edit=inspectEdit(field,window);
        matched=edit && (handoff.kind==8 || edit.address);
    }
    if (matched && !handoff.cancelled && CGEventTapIsEnabled(handoff.tap) && !IsSecureEventInputEnabled() &&
        [window isEqual:CFBridgingRelease(focusedWindow(handoff.pid))] && [field isEqual:focusedField(handoff.pid)]) {
        receiptField=field;
        receiptWindow=window;
        receiptValue=written ? pendingEdit.expected : nil;
        afterStamp=mach_absolute_time();
        inputVerified=YES;
        AIR_STAGE("input-verified");
        disarm();
        didInput(YES);
        return;
    }
    if (!valid || NSProcessInfo.processInfo.systemUptime>=receiptDeadline) {
        if (!inputFailure) {
            if (!handoff.tap || !CGEventTapIsEnabled(handoff.tap)) inputFailure=@"输入暂停 · 键盘监听已中断";
            else if (IsSecureEventInputEnabled()) inputFailure=@"当前为安全输入模式，已停止";
            else if (!valid) inputFailure=@"输入目标窗口已切换，已停止";
            else if (!current) inputFailure=@"暂时无法读取目标窗口，未重复操作";
            else if (written) inputFailure=@"未能核实写入结果，未重复输入";
            else if (handoff.kind!=6) inputFailure=@"文本框未获得可编辑焦点";
            else if (!field) inputFailure=@"浏览器未返回焦点，请检查辅助功能权限";
            else if (!addressBar(field,window)) inputFailure=@"浏览器焦点未移到地址栏";
            else inputFailure=@"浏览器未返回可编辑的地址栏内容";
        }
        disarm();
        didInput(NO);
        return;
    }
    NSUInteger generation=++receiptGeneration;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,16*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
        if (generation==receiptGeneration) checkInputReceipt();
    });
}

static void handoffTick(void) {
    if (!handoff.kind || awaitingInput) return;
    double now = NSProcessInfo.processInfo.systemUptime;
    if (!handoff.cancelled && now < handoff.dispatchAt) return;
#ifdef AIR_E2E_TEST
    BOOL sent = !handoff.cancelled && now < handoff.expires;
    if (sent) { actionAt=now; simulatedDirect++; simulatedKind = handoff.kind; simulatedText = insertText; }
#else
    BOOL sent=NO;
    if (!inputFailure) {
        if (handoff.cancelled || !handoff.tap || !CGEventTapIsEnabled(handoff.tap))
            inputFailure=@"输入暂停 · 键盘监听已中断";
        else if (NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=handoff.pid)
            inputFailure=@"目标应用已切换，已停止";
        else if (IsSecureEventInputEnabled()) inputFailure=@"当前为安全输入模式，已停止";
        else {
            if (!handoff.window) handoff.window=focusedWindow(handoff.pid);
            BOOL held=!unmodified(CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState));
            if ((!handoff.window || held) && now<handoff.expires) {
                // The regular main-loop tick retries only the preflight. A
                // gesture that might already have landed is never sent twice.
                return;
            }
            if (!handoff.window) inputFailure=@"未找到目标应用的活动窗口";
            else if (held) inputFailure=@"请松开修饰键后重试";
            else if (now>=handoff.expires) inputFailure=@"输入检查超时";
            else if (!sameTarget()) inputFailure=@"派发前窗口、焦点或画面已改变";
            else sent=performGesture();
        }
    }
    if (sent && (handoff.kind==5 || handoff.kind==6 || handoff.kind==8)) {
        awaitingInput=YES;
        receiptDeadline=NSProcessInfo.processInfo.systemUptime+(handoff.kind==6 ? 1.5 : .65);
        checkInputReceipt();
        return;
    }
#endif
    disarm();
    didInput(sent);
}
