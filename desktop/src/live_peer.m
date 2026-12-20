// The isolated WebKit process supplies the system WebRTC stack only. No URL
// navigation, API key, microphone, display capture or speaker is exposed to JS.
#import <AppKit/AppKit.h>
#import <WebKit/WebKit.h>
#import <unistd.h>

@interface AirPeer : NSObject <WKScriptMessageHandler,WKNavigationDelegate>
@property(strong) NSPanel *host;
@property(strong) WKWebView *view;
@property(copy) NSString *source;
@end
@implementation AirPeer
- (void)userContentController:(WKUserContentController *)controller didReceiveScriptMessage:(WKScriptMessage *)msg {
    if (!msg.frameInfo.mainFrame || ![msg.body isKindOfClass:NSDictionary.class]) _exit(2);
    NSData *line=[NSJSONSerialization dataWithJSONObject:msg.body options:0 error:nil];
    if (!line || line.length>131072 || fwrite(line.bytes,1,line.length,stdout)!=line.length ||
        fputc('\n',stdout)==EOF || fflush(stdout)!=0) _exit(3);
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView *)view { _exit(4); }
- (void)webView:(WKWebView *)view didFinishNavigation:(WKNavigation *)navigation {
    [view evaluateJavaScript:self.source completionHandler:^(id value,NSError *error){
        if (error) _exit(5);
    }];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        char *line=malloc(2100000);
        if (!line) _exit(6);
        while (fgets(line,2100000,stdin)) {
            @autoreleasepool {
                if (!strchr(line,'\n')) _exit(7);
                NSData *raw=[NSData dataWithBytes:line length:strlen(line)];
                id packet=[NSJSONSerialization JSONObjectWithData:raw options:0 error:nil];
                if (![packet isKindOfClass:NSDictionary.class]) _exit(8);
                dispatch_semaphore_t done=dispatch_semaphore_create(0);
                dispatch_async(dispatch_get_main_queue(),^{
                    [view callAsyncJavaScript:@"await window.airReceive(packet)" arguments:@{@"packet":packet}
                        inFrame:nil inContentWorld:WKContentWorld.pageWorld completionHandler:^(id result,NSError *err){
                            if (err) _exit(9);
                            dispatch_semaphore_signal(done);
                        }];
                });
                if (dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC))) _exit(10);
            }
        }
        _exit(0);
    });
}
@end

int air_peer(const char *source) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        AirPeer *peer=AirPeer.new;
        peer.source=[NSString stringWithUTF8String:source];
        WKWebViewConfiguration *config=WKWebViewConfiguration.new;
        config.websiteDataStore=WKWebsiteDataStore.nonPersistentDataStore;
        config.mediaTypesRequiringUserActionForPlayback=WKAudiovisualMediaTypeNone;
        if (@available(macOS 14.0,*)) config.preferences.inactiveSchedulingPolicy=WKInactiveSchedulingPolicyNone;
        config.defaultWebpagePreferences.allowsContentJavaScript=YES;
        [config.userContentController addScriptMessageHandler:peer name:@"air"];
        peer.view=[[WKWebView alloc] initWithFrame:NSMakeRect(0,0,16,16) configuration:config];
        peer.view.navigationDelegate=peer;
        peer.host=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,1,1)
            styleMask:NSWindowStyleMaskNonactivatingPanel|NSWindowStyleMaskBorderless
            backing:NSBackingStoreBuffered defer:NO];
        peer.host.ignoresMouseEvents=YES;
        peer.host.opaque=NO;
        peer.host.backgroundColor=NSColor.clearColor;
        peer.host.hasShadow=NO;
        peer.host.hidesOnDeactivate=NO;
        peer.host.contentView=peer.view;
        peer.host.alphaValue=0;
        [peer.host orderFrontRegardless];
        [peer.view loadHTMLString:@"<!doctype html><meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; img-src data:\">"
            baseURL:[NSURL URLWithString:@"https://localhost/"]];
        [NSApp run];
        return 0;
    }
}
