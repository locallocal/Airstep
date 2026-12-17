// Private line-delimited transport for the desktop service. TLS, framing,
// fragmentation, ping/pong and peer validation stay in Foundation.
#import <Foundation/Foundation.h>
#import <unistd.h>

@interface AirSocket : NSObject <NSURLSessionTaskDelegate>
@property(strong) NSURLSessionWebSocketTask *task;
@end
@implementation AirSocket
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task
    willPerformHTTPRedirection:(NSHTTPURLResponse *)response newRequest:(NSURLRequest *)request
    completionHandler:(void (^)(NSURLRequest *))completionHandler {
    completionHandler(nil);
}
- (void)receive {
    [self.task receiveMessageWithCompletionHandler:^(NSURLSessionWebSocketMessage *message, NSError *error) {
        @autoreleasepool {
            if (error || !message.string) _exit(2);
            NSData *data = [message.string dataUsingEncoding:NSUTF8StringEncoding];
            if (data.length>4000000) _exit(3);
            id obj = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
            if (![obj isKindOfClass:NSDictionary.class]) _exit(4);
            NSData *line = [NSJSONSerialization dataWithJSONObject:obj options:NSJSONWritingWithoutEscapingSlashes error:nil];
            if (!line || fwrite(line.bytes,1,line.length,stdout)!=line.length ||
                fputc('\n',stdout)==EOF || fflush(stdout)!=0) _exit(5);
            [self receive];
        }
    }];
}
@end

static int bridge(NSURLRequest *request) {
    @autoreleasepool {
        AirSocket *socket = [AirSocket new];
        NSURLSession *session = [NSURLSession sessionWithConfiguration:NSURLSessionConfiguration.ephemeralSessionConfiguration
            delegate:socket delegateQueue:nil];
        socket.task = [session webSocketTaskWithRequest:request];
        socket.task.maximumMessageSize = 4000000;
        [socket.task resume];
        [socket receive];
        char *line = malloc(2200000);
        if (!line) return 6;
        while (fgets(line,2200000,stdin)) {
            @autoreleasepool {
                if (!strchr(line,'\n')) return 7;
                NSString *text = [NSString stringWithUTF8String:line];
                if (!text) return 8;
                dispatch_semaphore_t done = dispatch_semaphore_create(0);
                NSURLSessionWebSocketMessage *msg = [[NSURLSessionWebSocketMessage alloc] initWithString:text];
                [socket.task sendMessage:msg completionHandler:^(NSError *error) {
                    if (error) _exit(9);
                    dispatch_semaphore_signal(done);
                }];
                if (dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC))) return 10;
            }
        }
        free(line);
        [session invalidateAndCancel];
        return 0;
    }
}

int air_realtime(void) {
    @autoreleasepool {
        // A private pipe carries the key before any JSON messages. No argv or env secret.
        char buffer[2050] = {0};
        if (!fgets(buffer,sizeof buffer,stdin) || !strchr(buffer,'\n')) return 1;
        buffer[strcspn(buffer,"\n")]=0;
        NSString *key = [NSString stringWithCString:buffer encoding:NSASCIIStringEncoding];
        memset_s(buffer,sizeof buffer,0,sizeof buffer);
        if (!key.length || [key rangeOfCharacterFromSet:NSCharacterSet.newlineCharacterSet].location!=NSNotFound) return 1;
        NSURL *url = [NSURL URLWithString:@"wss://api.openai.com/v1/realtime?model=gpt-realtime-2.1"];
        NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:url];
        [request setValue:[@"Bearer " stringByAppendingString:key] forHTTPHeaderField:@"Authorization"];
        return bridge(request);
    }
}
