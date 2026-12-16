#import <AppKit/AppKit.h>

// Place discriminants are defined in airstep/computer.py. Resolve on this Mac, never
// execute speech as a command or navigate to a caller-provided URL.
static NSURL *airDestination(int place) {
    if (place == 0) return NSFileManager.defaultManager.homeDirectoryForCurrentUser;
    if (place == 8) return [NSURL fileURLWithPath:@"/Applications" isDirectory:YES];
    if (place == 7) {
        // Ask Launch Services for the handler only. No request is sent.
        return [NSWorkspace.sharedWorkspace URLForApplicationToOpenURL:[NSURL URLWithString:@"https://example.invalid/"]];
    }
    NSSearchPathDirectory dirs[] = {0,NSDesktopDirectory,NSDocumentDirectory,NSDownloadsDirectory,
        NSPicturesDirectory,NSMusicDirectory,NSMoviesDirectory};
    if (place < 1 || place > 6) return nil;
    return [NSFileManager.defaultManager URLsForDirectory:dirs[place] inDomains:NSUserDomainMask].firstObject;
}

#ifdef AIR_E2E_TEST
static int simulatedOpenCount, simulatedPlace;
static NSString *simulatedURL;
static double firstActionAt;
#endif
void air_open(int place, const char *web, void *context, void (*done)(void *, bool)) {
#ifdef AIR_E2E_TEST
    firstActionAt = NSProcessInfo.processInfo.systemUptime;
    simulatedOpenCount++;
    simulatedPlace = place;
    simulatedURL = web ? [NSString stringWithUTF8String:web] : nil;
    done(context,true); return;
#endif
    NSWorkspace *ws = NSWorkspace.sharedWorkspace;
    NSURL *url = web ? [NSURL URLWithString:[NSString stringWithUTF8String:web]] : nil;
    if (place == 9 && (![url.scheme isEqual:@"https"] || !url.host.length || url.user || url.password || url.port)) {
        done(context,false); return;
    }
    NSURL *destination = airDestination(place == 9 ? 7 : place);
    if (!destination.isFileURL) { done(context,false); return; }
    NSWorkspaceOpenConfiguration *config = NSWorkspaceOpenConfiguration.configuration;
    config.promptsUserIfNeeded = NO;
    config.addsToRecentItems = NO;
    void (^finish)(NSRunningApplication *,NSError *) = ^(NSRunningApplication *app,NSError *error) {
        done(context,app != nil && !error);
    };
    if (place == 9) {
        config.activates = YES;
        [ws openURLs:@[url] withApplicationAtURL:destination configuration:config completionHandler:finish];
    } else if (place == 7) {
        // Activation alone can leave a running browser without a visible
        // window. Request a blank page, never a spoken or remote URL.
        config.activates = YES;
        [ws openURLs:@[[NSURL URLWithString:@"about:blank"]] withApplicationAtURL:destination
            configuration:config completionHandler:^(NSRunningApplication *app, NSError *error) {
                if (app && !error) {
                    finish(app,nil);
                    return;
                }
                [ws openApplicationAtURL:destination configuration:config completionHandler:finish];
            }];
    } else {
        NSURL *finder = [ws URLForApplicationWithBundleIdentifier:@"com.apple.finder"];
        if (!finder) { done(context,false); return; }
        [ws openURLs:@[destination] withApplicationAtURL:finder configuration:config completionHandler:finish];
    }
}
