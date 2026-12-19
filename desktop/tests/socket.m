// Loopback-only entry point for the same Foundation transport as the Mac app.
#import "../src/realtime.m"
int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc!=2) return 2;
        for (NSString *mode in @[@"--gemini-live-stdio",@"--gemini-duplex-stdio",
                                @"--doubao-live-stdio",@"--qwen-live-stdio",@"--realtime-stdio"]) {
            NSURLRequest *r = liveRequest(mode,@"synthetic-key",@"ws-fixture");
            assert([r.URL.scheme isEqual:@"wss"] && ![r.URL.absoluteString containsString:@"synthetic-key"]);
            if ([mode containsString:@"gemini"]) {
                assert([[r valueForHTTPHeaderField:@"x-goog-api-key"] isEqual:@"synthetic-key"]);
                assert([r.URL.host isEqual:@"generativelanguage.googleapis.com"]);
            } else if ([mode containsString:@"doubao"]) {
                assert([[r valueForHTTPHeaderField:@"X-Api-Key"] isEqual:@"synthetic-key"]);
                assert([r.URL.host isEqual:@"openspeech.bytedance.com"]);
            } else {
                assert([[r valueForHTTPHeaderField:@"Authorization"] isEqual:@"Bearer synthetic-key"]);
            }
        }
        assert(!liveRequest(@"--qwen-live-stdio",@"synthetic-key",@"evil.com/path"));
        assert(!liveRequest(@"--minicpm-live-stdio",@"synthetic-key",@"1234"));
        assert(!liveRequest(@"--minicpm-live-stdio",@"",@"1234@evil"));
        assert([liveRequest(@"--minicpm-live-stdio",@"",@"1234").URL.host isEqual:@"127.0.0.1"]);
        NSString *url = [NSString stringWithFormat:@"ws://127.0.0.1:%d/",atoi(argv[1])];
        return bridge([NSURLRequest requestWithURL:[NSURL URLWithString:url]]);
    }
}
