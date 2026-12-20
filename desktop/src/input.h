// A single main-thread input transaction. Raw field contents never leave this process.
@interface AirEdit : NSObject
@property(strong) id field,window;
@property(copy) NSString *before,*expected;
@property NSRange selection;
@property BOOL address;
@end
@implementation AirEdit
@end

static AirEdit *observedEdit, *pendingEdit;
static id wantedField;
static BOOL awaitingInput, inputVerified;
static double receiptDeadline;
static NSUInteger receiptGeneration;
static AXObserverRef inputObserver;
static NSInteger ownedClipboard=-1;
static void checkInputReceipt(void);
static void handoffTick(void);

// Both screenshot axes use 1000 bins, relative to the captured display in Quartz points.
static CGPoint inputPoint(CGRect bounds, NSInteger x, NSInteger y) {
    return CGPointMake(bounds.origin.x+(x+.5)*bounds.size.width/1000.,
                       bounds.origin.y+(y+.5)*bounds.size.height/1000.);
}

static BOOL inputError(NSString *reason) {
    inputFailure=reason;
    return NO;
}

static void finishInputMonitor(void) {
    ++receiptGeneration;
    awaitingInput=NO;
    pendingEdit=nil;
    wantedField=nil;
    if (inputObserver) {
        CFRunLoopRemoveSource(CFRunLoopGetMain(),AXObserverGetRunLoopSource(inputObserver),kCFRunLoopCommonModes);
        CFRelease(inputObserver);
        inputObserver=NULL;
    }
    if (ownedClipboard>=0) {
        NSPasteboard *board=NSPasteboard.generalPasteboard;
        if (board.changeCount==ownedClipboard) [board clearContents];
        ownedClipboard=-1;
    }
}

static BOOL settable(AXUIElementRef node,CFStringRef attr);
static BOOL editableRole(id field,id window) {
    if (!field || !window || CFGetTypeID((__bridge CFTypeRef)field)!=AXUIElementGetTypeID()) return NO;
    NSArray *f=attributes((__bridge AXUIElementRef)field,
        @[@"AXWindow",@"AXRole",@"AXEnabled",@"AXSubrole",@"AXIdentifier",@"AXDescription",@"AXPlaceholderValue",@"AXTitle"]);
    if (![f[0] isEqual:window] ||
        ![@[@"AXTextField",@"AXTextArea",@"AXComboBox"] containsObject:f[1]]) return NO;
    if (![f[2] isEqual:@YES]) {
        // NSTextView may omit AXEnabled. Explicitly disabled and timed-out
        // nodes stay blocked; missing metadata needs positive edit evidence.
        AXUIElementRef node=(__bridge AXUIElementRef)field;
        CFTypeRef enabled=NULL;
        AXError status=AXUIElementCopyAttributeValue(node,kAXEnabledAttribute,&enabled);
        if (enabled) CFRelease(enabled);
        if (![f[1] isEqual:@"AXTextArea"] || status!=kAXErrorAttributeUnsupported ||
            !settable(node,kAXSelectedTextAttribute)) return NO;
    }
    static NSRegularExpression *sensitive;
    static dispatch_once_t once;
    dispatch_once(&once,^{
        sensitive=[NSRegularExpression regularExpressionWithPattern:
            @"securetext|password|passcode|one.time.code|verification.code|credit.card|card.number|api.key|密码|验证码|支付|密钥|终端|terminal|shell prompt"
            options:NSRegularExpressionCaseInsensitive error:NULL];
    });
    for (NSUInteger i=3;i<f.count;i++) {
        id name=f[i];
        if ([name isKindOfClass:NSString.class] &&
            [sensitive firstMatchInString:name options:0 range:NSMakeRange(0,[name length])]) return NO;
    }
    NSString *app=NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier;
    // Existing terminal exclusion is a deny rule, never an application action.
    return app && ![@[@"com.apple.Terminal",@"com.googlecode.iterm2",@"dev.warp.Warp-Stable"] containsObject:app];
}

static AirEdit *inspectEdit(id field,id window) {
    if (!editableRole(field,window)) return nil;
    NSArray *values=attributes((__bridge AXUIElementRef)field,@[@"AXValue",@"AXSelectedTextRange"]);
    NSString *value=values[0];
    if (![value isKindOfClass:NSString.class] || value.length>262144) return nil;
    AirEdit *edit=AirEdit.new;
    edit.field=field; edit.window=window; edit.before=value;
    edit.address=addressBar(field,window);
    AXValueRef range=(__bridge AXValueRef)values[1];
    CFRange r={0,0};
    BOOL known=range && CFGetTypeID(range)==AXValueGetTypeID() &&
        AXValueGetType(range)==kAXValueCFRangeType && AXValueGetValue(range,kAXValueCFRangeType,&r) &&
        r.location>=0 && r.length>=0 && (NSUInteger)r.location<=value.length &&
        (NSUInteger)r.length<=value.length-r.location;
    if (!known && value.length && !edit.address) return nil;
    edit.selection=known ? NSMakeRange(r.location,r.length) : NSMakeRange(value.length ? NSNotFound : 0,0);
    return edit;
}

static BOOL editMatches(AirEdit *a,AirEdit *b) {
    return a && b && [a.field isEqual:b.field] && [a.window isEqual:b.window] &&
        [a.before isEqual:b.before] && a.address==b.address && (a.address || NSEqualRanges(a.selection,b.selection));
}

// Hit-test only, never post an arbitrary mouse click. Bind to the captured screen and window.
static id fieldAtPoint(CGPoint point,id window) {
    AXUIElementRef system=AXUIElementCreateSystemWide(),hit=NULL;
    AXUIElementSetMessagingTimeout(system,.1);
    AXUIElementCopyElementAtPosition(system,point.x,point.y,&hit);
    CFRelease(system);
    id field=CFBridgingRelease(hit);
    for (int depth=0;depth<5 && field && ![field isEqual:window];depth++) {
        if (editableRole(field,window)) return field;
        if ([axValue(field,kAXSubroleAttribute) isEqual:@"AXSecureTextField"]) break;
        field=axValue(field,kAXParentAttribute);
    }
    return nil;
}

static BOOL inputTargetCurrent(void) {
    return !handoff.cancelled && handoff.tap && CGEventTapIsEnabled(handoff.tap) &&
        NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier==handoff.pid &&
        !IsSecureEventInputEnabled() && unmodified(CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState)) &&
        [(__bridge id)handoff.window isEqual:CFBridgingRelease(focusedWindow(handoff.pid))];
}

static void receiptChanged(AXObserverRef o,AXUIElementRef element,CFStringRef name,void *context) {
    (void)o; (void)element; (void)name; (void)context;
    NSUInteger generation=receiptGeneration;
    dispatch_async(dispatch_get_main_queue(),^{
        if (generation==receiptGeneration && awaitingInput) checkInputReceipt();
    });
}

static void beginInputMonitor(void) {
    if (AXObserverCreate(handoff.pid,receiptChanged,&inputObserver)!=kAXErrorSuccess || !inputObserver) return;
    AXUIElementRef app=AXUIElementCreateApplication(handoff.pid);
    AXUIElementSetMessagingTimeout(app,.06);
    AXObserverAddNotification(inputObserver,app,kAXFocusedUIElementChangedNotification,NULL);
    if (handoff.kind==5 && inputField)
        AXObserverAddNotification(inputObserver,(__bridge AXUIElementRef)inputField,kAXValueChangedNotification,NULL);
    CFRelease(app);
    CFRunLoopAddSource(CFRunLoopGetMain(),AXObserverGetRunLoopSource(inputObserver),kCFRunLoopCommonModes);
}

static BOOL settable(AXUIElementRef node,CFStringRef attr) {
    Boolean allowed=false;
    return AXUIElementIsAttributeSettable(node,attr,&allowed)==kAXErrorSuccess && allowed;
}

// When whole-value editing is unavailable, select the address ourselves.
// This is only used for a confirmed native browser field in the same window.
static BOOL selectAddress(AirEdit *edit, CFStringRef *attribute) {
    AXUIElementRef node=(__bridge AXUIElementRef)edit.field;
    if (!inputTargetCurrent() || !editMatches(edit,inspectEdit(focusedField(handoff.pid),edit.window))) return NO;
    if (!edit.before.length) return YES;
    CFRange all=CFRangeMake(0,edit.before.length);
    if (settable(node,kAXSelectedTextRangeAttribute)) {
        AXValueRef range=AXValueCreate(kAXValueCFRangeType,&all);
        AXError result=AXUIElementSetAttributeValue(node,kAXSelectedTextRangeAttribute,range);
        CFRelease(range);
        if (result==kAXErrorSuccess) return YES;
    }
    // Quartz events must share a queue. An AX write could outrun Command-A.
    *attribute=NULL;
    CGEventRef down=CGEventCreateKeyboardEvent(NULL,kVK_ANSI_A,true);
    CGEventRef up=CGEventCreateKeyboardEvent(NULL,kVK_ANSI_A,false);
    BOOL ok=down && up && inputTargetCurrent() && [edit.field isEqual:focusedField(handoff.pid)] &&
        NSProcessInfo.processInfo.systemUptime<handoff.expires;
    if (ok) {
        shortcutFlags(down,up,kCGEventFlagMaskCommand);
        postInput(down); postInput(up);
    }
    if (down) CFRelease(down);
    if (up) CFRelease(up);
    return ok || inputError(@"浏览器已切换，未替换地址栏");
}

static BOOL dispatchText(AirEdit *edit,NSString *text) {
    if (!edit || !text.length || text.length>512 ||
        [text rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location!=NSNotFound)
        return inputError(@"输入已取消 · 没有可核对的文本框");
    if (edit.address && [text rangeOfCharacterFromSet:
            [NSCharacterSet characterSetWithCharactersInString:@":/\\@?#.。"]].location!=NSNotFound)
        return inputError(@"地址栏仅允许普通搜索词");
    AXUIElementRef node=(__bridge AXUIElementRef)edit.field;
    BOOL canReplace=edit.address && settable(node,kAXValueAttribute);
    BOOL selected=settable(node,kAXSelectedTextAttribute);
    if (!inputTargetCurrent() || !editMatches(edit,inspectEdit(focusedField(handoff.pid),(__bridge id)handoff.window))
        || NSProcessInfo.processInfo.systemUptime>=handoff.expires)
        return inputError(@"输入已取消 · 焦点或内容已变化");
    if (!edit.address && edit.selection.length)
        return inputError(@"文本框中有选中文字，未覆盖");
    edit.expected=edit.address ? text : [edit.before stringByReplacingCharactersInRange:edit.selection withString:text];
    if (!edit.address && [edit.expected isEqual:edit.before]) return inputError(@"输入内容已经存在，未重复写入");
    CFStringRef attr=canReplace ? kAXValueAttribute : selected ? kAXSelectedTextAttribute : NULL;
    if (!attr && !edit.before.length && settable(node,kAXValueAttribute)) attr=kAXValueAttribute;
    pendingEdit=edit;
    actionAt=NSProcessInfo.processInfo.systemUptime;
    afterStamp=mach_absolute_time();
    if (edit.address && [edit.before isEqual:text]) return YES;
    if (edit.address && !canReplace && !selectAddress(edit,&attr)) return NO;
    if (attr) {
        AXError status=AXUIElementSetAttributeValue(node,attr,(__bridge CFStringRef)text);
        if (status==kAXErrorSuccess || status==kAXErrorCannotComplete) {
            // A timeout can mean the write already landed. Verify and never replay it.
            AIR_STAGE("text-ax"); return YES;
        }
        if (status!=kAXErrorAttributeUnsupported && status!=kAXErrorNotImplemented)
            return inputError(@"输入控件拒绝写入，未重复尝试");
        if (canReplace && !selectAddress(edit,&attr)) return NO;
    }
    // One Quartz event pair, with a conservative UTF-16 limit. Paste is opt-in,
    // only when the general pasteboard is empty. Never read existing user data.
    BOOL paste=text.length>20;
    if (paste && ![NSProcessInfo.processInfo.environment[@"AIRSTEP_EMPTY_CLIPBOARD"] isEqual:@"1"])
        return inputError(@"此控件不支持直接写入，请分段输入");
    if (!inputTargetCurrent() || !editMatches(edit,inspectEdit(focusedField(handoff.pid),edit.window)))
        return inputError(@"输入已取消 · 目标已变化");
    CGKeyCode code=paste?kVK_ANSI_V:0;
    CGEventRef down=CGEventCreateKeyboardEvent(NULL,code,true),up=CGEventCreateKeyboardEvent(NULL,code,false);
    BOOL ok=down && up;
    if (ok && paste) {
        NSPasteboard *board=NSPasteboard.generalPasteboard;
        NSPasteboardItem *item=NSPasteboardItem.new;
        [item setString:text forType:NSPasteboardTypeString];
        [item setString:@"" forType:@"org.nspasteboard.TransientType"];
        ok=!board.types.count && [board writeObjects:@[item]];
        if (ok) ownedClipboard=board.changeCount;
        shortcutFlags(down,up,kCGEventFlagMaskCommand);
    } else if (ok) {
        UniChar chars[20]; [text getCharacters:chars range:NSMakeRange(0,text.length)];
        CGEventSetFlags(down,0); CGEventSetFlags(up,0);
        CGEventKeyboardSetUnicodeString(down,text.length,chars);
        CGEventKeyboardSetUnicodeString(up,text.length,chars);
    }
    ok=ok && inputTargetCurrent() && [focusedField(handoff.pid) isEqual:edit.field] &&
        (!paste || NSPasteboard.generalPasteboard.changeCount==ownedClipboard) &&
        NSProcessInfo.processInfo.systemUptime<handoff.expires;
    if (ok) {
        if (paste) { AIR_STAGE("text-paste"); } else { AIR_STAGE("text-unicode"); }
        postInput(down); postInput(up);
    }
    if (down) CFRelease(down);
    if (up) CFRelease(up);
    return ok || inputError(@"输入未发送 · 请核对焦点和剪贴板状态");
}
