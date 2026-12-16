// Loopback-only entry point for the same Foundation transport as the Mac app.
#import "../src/realtime.m"
int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc!=2) return 2;
        NSString *url = [NSString stringWithFormat:@"ws://127.0.0.1:%d/",atoi(argv[1])];
        return bridge([NSURLRequest requestWithURL:[NSURL URLWithString:url]]);
    }
}
