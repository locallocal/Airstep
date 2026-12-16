// Explicit manual smoke test only. Opens /Applications and activates the
// default browser with a blank page. Does not read any window or folder contents.
#import "../src/open.h"
static bool done, accepted;
static void complete(void *unused, bool ok) {
    (void)unused;
    dispatch_async(dispatch_get_main_queue(), ^{ accepted=ok; done=true; });
}
int main(int argc, const char *argv[]) {
    @autoreleasepool {
        if (argc != 2 || strcmp(argv[1],"--open-applications-and-browser")) return 2;
        [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyAccessory];
        NSWorkspace *ws = NSWorkspace.sharedWorkspace;
        NSRunningApplication *previous = ws.frontmostApplication;
        int result = 0;
        for (NSNumber *target in @[@8,@7]) {
            int place = target.intValue;
            NSURL *expected = place == 7 ? airDestination(place) : [ws URLForApplicationWithBundleIdentifier:@"com.apple.finder"];
            if (!expected) return 1;
            done = accepted = false;
            double start = NSProcessInfo.processInfo.systemUptime;
            air_open(place,NULL,NULL,complete);
            double elapsed = 0;
            BOOL active = NO;
            do {
                [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.005]];
                elapsed = NSProcessInfo.processInfo.systemUptime-start;
                active = [ws.frontmostApplication.bundleURL.standardizedURL isEqual:expected.standardizedURL];
            } while (!(done && active) && elapsed < 6);
            printf("%s accepted=%d frontmost=%d observed_ms=%.1f\n",
                place==7 ? "browser" : "applications",accepted,active,elapsed*1000);
            if (!accepted || !active) result=1;
        }
        [previous activateWithOptions:0];
        return result;
    }
}
