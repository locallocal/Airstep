// Resolve one named navigation button in the foreground accessibility tree.
// No value attributes, screenshots, clipboard, OCR uploads or free-form actions.
@interface AirMatch : NSObject
@property(strong) id element, window;
@property(copy) NSString *title;
@property pid_t pid;
@property CGRect rect;
@end
@implementation AirMatch
@end
static AirMatch *selection;
static NSPanel *airOutline;
static NSUInteger lookupID;

static void forgetTarget(void) {
    lookupID++;
    selection = nil;
    [airOutline orderOut:nil];
}

static AXUIElementRef focusedWindow(pid_t pid);
static BOOL permittedTitle(NSString *title) {
    return [@[@"搜索",@"查找",@"后退",@"返回",@"前进",@"主页",@"帮助",@"上一页",@"下一页",
        @"search",@"find",@"back",@"forward",@"home",@"help",@"previous page",@"next page"]
        containsObject:title.lowercaseString];
}

static NSArray *attributes(AXUIElementRef node, NSArray *keys) {
    CFArrayRef values = NULL;
    AXUIElementSetMessagingTimeout(node,0.08);
    AXError error = AXUIElementCopyMultipleAttributeValues(node,(__bridge CFArrayRef)keys,0,&values);
    NSArray *result = CFBridgingRelease(values);
    return error==kAXErrorSuccess && result.count==keys.count ? result : nil;
}

static BOOL matchesButton(NSArray *fields, NSString *title) {
    if (![fields[0] isEqual:(__bridge NSString *)kAXButtonRole] || ![fields[3] isEqual:@YES]) return NO;
    NSString *name = [fields[1] isKindOfClass:NSString.class] && [fields[1] length] ? fields[1] : fields[2];
    return [name isKindOfClass:NSString.class] && [name caseInsensitiveCompare:title]==NSOrderedSame;
}

static CGRect buttonFrame(NSArray *fields) {
    AXValueRef point = (__bridge AXValueRef)fields[4], size = (__bridge AXValueRef)fields[5];
    CGRect rect = CGRectZero;
    if (!point || !size || CFGetTypeID(point)!=AXValueGetTypeID() || CFGetTypeID(size)!=AXValueGetTypeID()
        || !AXValueGetValue(point,kAXValueCGPointType,&rect.origin) || !AXValueGetValue(size,kAXValueCGSizeType,&rect.size)
        || CGRectIsEmpty(rect) || CGRectIsInfinite(rect) || rect.size.width>1000 || rect.size.height>300) return CGRectZero;
    return rect;
}

static NSArray *buttonFields(AXUIElementRef element) {
    return attributes(element, @[@"AXRole",@"AXTitle",@"AXDescription",@"AXEnabled",@"AXPosition",@"AXSize",@"AXWindow"]);
}

static AirMatch *findButton(id window, pid_t pid, NSString *title) {
    NSMutableArray *queue = [NSMutableArray arrayWithObject:window];
    AirMatch *found = nil;
    double end = NSProcessInfo.processInfo.systemUptime + 1.8;
    for (NSUInteger i=0; i<queue.count; i++) {
        if (NSProcessInfo.processInfo.systemUptime > end) return nil;
        AXUIElementRef node = (__bridge AXUIElementRef)queue[i];
        NSArray *values = attributes(node,@[@"AXRole",@"AXChildren"]);
        if (!values) return nil;
        if ([values[0] isEqual:@"AXButton"]) {
            NSArray *fields = buttonFields(node);
            if (fields && matchesButton(fields,title) && [fields[6] isEqual:window]) {
                if (found) return nil;
                found = [AirMatch new];
                found.element = queue[i];
                found.window = window;
                found.pid = pid;
                found.title = title;
                found.rect = buttonFrame(fields);
                if (CGRectIsEmpty(found.rect)) return nil;
            }
        }
        if ([values[1] isKindOfClass:NSArray.class]) {
            for (id child in values[1]) {
                if (queue.count >= 600 || CFGetTypeID((__bridge CFTypeRef)child)!=AXUIElementGetTypeID()) return nil;
                [queue addObject:child];
            }
        }
    }
    return found;
}

static void pointTo(AirMatch *match) {
    NSRect rect = match.rect;
    rect.origin.y = NSMaxY(NSScreen.screens.firstObject.frame)-NSMaxY(rect);
    if (!airOutline) {
        airOutline = [[NSPanel alloc] initWithContentRect:rect
            styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
            backing:NSBackingStoreBuffered defer:NO];
        airOutline.opaque = NO;
        airOutline.backgroundColor = NSColor.clearColor;
        airOutline.hidesOnDeactivate = NO;
        airOutline.ignoresMouseEvents = YES;
        airOutline.level = NSFloatingWindowLevel;
        airOutline.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
        airOutline.contentView.wantsLayer = YES;
        airOutline.contentView.layer.cornerRadius = 9;
        airOutline.contentView.layer.borderWidth = 3;
        airOutline.contentView.layer.borderColor = NSColor.systemTealColor.CGColor;
    }
    [airOutline setFrame:NSInsetRect(rect,-4,-4) display:YES];
    [airOutline orderFrontRegardless];
}

static BOOL stillVisible(AirMatch *match) {
    if (!match || !permittedTitle(match.title)) return NO;
    NSArray *fields = buttonFields((__bridge AXUIElementRef)match.element);
    if (!fields || !matchesButton(fields,match.title) || ![fields[6] isEqual:match.window] ||
        !CGRectEqualToRect(buttonFrame(fields),match.rect)) return NO;
    AXUIElementRef system = AXUIElementCreateSystemWide(), hit = NULL;
    AXUIElementSetMessagingTimeout(system,.1);
    AXUIElementCopyElementAtPosition(system,CGRectGetMidX(match.rect),CGRectGetMidY(match.rect),&hit);
    CFRelease(system);
    id element = CFBridgingRelease(hit);
    return element && [element isEqual:match.element];
}
