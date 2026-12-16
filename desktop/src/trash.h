// Finder only. Never interpret a model-provided filename or issue a delete key.
#import <sys/stat.h>
@interface AirTrash : NSObject
@property(strong) NSURL *url;
@property(strong) id window;
@property pid_t pid;
@property dev_t device;
@property ino_t inode;
@property struct timespec modified;
@end
@implementation AirTrash
@end

static id axValue(id item, CFStringRef name) {
    if (!item || CFGetTypeID((__bridge CFTypeRef)item)!=AXUIElementGetTypeID()) return nil;
    AXUIElementRef node = (__bridge AXUIElementRef)item;
    AXUIElementSetMessagingTimeout(node,.075);
    CFTypeRef value = NULL;
    AXUIElementCopyAttributeValue(node,name,&value);
    return CFBridgingRelease(value);
}
static id focusedField(pid_t pid) {
    id app = CFBridgingRelease(AXUIElementCreateApplication(pid));
    return axValue(app,kAXFocusedUIElementAttribute);
}
#ifdef AIR_E2E_TEST
static AirTrash *simulatedFile;
static int simulatedTrashCount;
#endif
static AirTrash *currentTrashTarget(void) {
#ifdef AIR_E2E_TEST
    return simulatedFile;
#else
    NSRunningApplication *app = NSWorkspace.sharedWorkspace.frontmostApplication;
    if (![app.bundleIdentifier isEqual:@"com.apple.finder"] || !AXIsProcessTrusted() ||
        IsSecureEventInputEnabled()) return nil;
    pid_t pid = app.processIdentifier;
    id window = CFBridgingRelease(focusedWindow(pid));
    id node = focusedField(pid);
    if (!window || !node) return nil;
    id row = nil;
    for (NSUInteger i=0;i<8 && node;i++,node=axValue(node,kAXParentAttribute)) {
        NSArray *items = axValue(node,kAXSelectedRowsAttribute) ?: axValue(node,kAXSelectedChildrenAttribute);
        if (![items isKindOfClass:NSArray.class] || !items.count) continue;
        if (items.count!=1 || ![axValue(node,kAXWindowAttribute) isEqual:window]) return nil;
        row = items.firstObject;
        break;
    }
    if (!row || ![axValue(row,kAXWindowAttribute) isEqual:window]) return nil;
    NSMutableArray *items = [NSMutableArray arrayWithObject:row];
    NSURL *url = nil;
    for (NSUInteger i=0;i<items.count;i++) {
        id value = axValue(items[i],kAXURLAttribute);
        if (value) {
            NSURL *next = [value isKindOfClass:NSURL.class] ? value :
                [value isKindOfClass:NSString.class] ? [NSURL URLWithString:value] : nil;
            if (!next.isFileURL || next.host.length || (url && ![next isEqual:url])) return nil;
            url = next;
        }
        NSArray *children = axValue(items[i],kAXChildrenAttribute);
        if ([children isKindOfClass:NSArray.class]) {
            if (items.count+children.count>24) return nil;
            [items addObjectsFromArray:children];
        }
    }
    NSString *path = url.path;
    NSString *home = [NSHomeDirectory() stringByAppendingString:@"/"];
    if (![path hasPrefix:home] || ![path isEqual:url.URLByResolvingSymlinksInPath.path]) return nil;
    NSString *relative = [path substringFromIndex:home.length];
    if (relative.length>48 || [relative hasPrefix:@"Library/"] ||
        [relative rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location!=NSNotFound) return nil;
    for (NSString *part in relative.pathComponents) if ([part hasPrefix:@"."]) return nil;
    NSNumber *local = nil;
    if (![url getResourceValue:&local forKey:NSURLVolumeIsLocalKey error:nil] || !local.boolValue) return nil;
    struct stat info;
    if (lstat(path.fileSystemRepresentation,&info) || !S_ISREG(info.st_mode) || info.st_uid!=getuid()) return nil;
    AirTrash *file = [AirTrash new];
    file.pid = pid; file.window = window; file.url = url;
    file.device = info.st_dev; file.inode = info.st_ino; file.modified = info.st_mtimespec;
    return file;
#endif
}

static BOOL moveToTrash(AirTrash *reviewed,double expires) {
    AirTrash *file = currentTrashTarget();
    if (!reviewed || !file || ![file.url isEqual:reviewed.url] || ![file.window isEqual:reviewed.window] ||
        file.pid!=reviewed.pid || file.inode!=reviewed.inode || file.device!=reviewed.device ||
        file.modified.tv_sec!=reviewed.modified.tv_sec || file.modified.tv_nsec!=reviewed.modified.tv_nsec ||
        NSProcessInfo.processInfo.systemUptime>=expires) return NO;
#ifdef AIR_E2E_TEST
    simulatedTrashCount++;
    return YES;
#else
    return [NSFileManager.defaultManager trashItemAtURL:file.url resultingItemURL:NULL error:NULL];
#endif
}
