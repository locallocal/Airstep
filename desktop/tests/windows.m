// Inspect on-screen window dimensions for the launched process only.
// No pixels, accessibility API, microphone, screen capture or simulated input.
#import <AppKit/AppKit.h>

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 2) return 2;
        NSTask *app = [NSTask new];
        app.executableURL = [NSURL fileURLWithPath:[NSString stringWithUTF8String:argv[1]]];
        app.arguments = @[@"--no-mic", @"--no-screen"];
        NSError *error = nil;
        if (![app launchAndReturnError:&error]) {
            NSLog(@"%@",error);
            return 2;
        }
        BOOL found = NO, unexpected = NO, near = NO;
        [NSApplication sharedApplication];
        @try {
            for (int i = 0; i < 16 && app.running; ++i) {
                [NSThread sleepForTimeInterval:0.2];
                NSArray *list = CFBridgingRelease(CGWindowListCopyWindowInfo(
                    kCGWindowListOptionOnScreenOnly, kCGNullWindowID));
                found = NO;
                for (NSDictionary *window in list) {
                    if ([window[(id)kCGWindowOwnerPID] intValue] != app.processIdentifier) continue;
                    NSDictionary *bounds = window[(id)kCGWindowBounds];
                    int w = [bounds[@"Width"] intValue], h = [bounds[@"Height"] intValue];
                    if (!i || i == 15) printf("Airstep %d x %d\n",w,h);
                    if (w == 42 && h == 42) {
                        found = YES;
                        NSPoint mouse = NSEvent.mouseLocation;
                        double x = [bounds[@"X"] doubleValue]+21;
                        double y = NSMaxY(NSScreen.screens.firstObject.frame)-[bounds[@"Y"] doubleValue]-21;
                        double distance = hypot(mouse.x-x,mouse.y-y);
                        if (distance<100 && distance>20) near=YES;
                        if (i==15) printf("badge to cursor %.1f pt\n",distance);
                    }
                    if (w > 48 || h > 48) unexpected = YES;
                }
            }
            if (!found || !near || unexpected || !app.running) return 1;
            puts("PASS: packaged Mac app starts with the badge only, sensors disabled");
        } @finally {
            if (app.running) [app terminate];
            [app waitUntilExit];
        }
    }
    return 0;
}
