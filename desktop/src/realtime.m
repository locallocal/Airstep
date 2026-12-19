// Private line-delimited transport for the desktop service. TLS, framing,
// fragmentation, ping/pong and peer validation stay in Foundation.
#import <Foundation/Foundation.h>
#import <unistd.h>

// Pass only numeric status and a fixed diagnostic flag. Never emit the raw
// peer reason, NSError, headers or URL. They can include private data.
static void socketFailed(NSURLSessionWebSocketTask *task, int result) {
    NSInteger http=[task.response isKindOfClass:NSHTTPURLResponse.class] ?
        ((NSHTTPURLResponse *)task.response).statusCode : 0;
    BOOL depleted=NO;
    if (task.closeCode==1011 && task.closeReason.length) {
        NSString *reason=[[NSString alloc] initWithData:task.closeReason encoding:NSUTF8StringEncoding];
        depleted=[reason.lowercaseString containsString:@"prepayment credits are depleted"];
    }
    fprintf(stdout,"{\"_airstepSocket\":{\"http\":%ld,\"close\":%ld,\"prepaidEmpty\":%s}}\n",
            (long)http,(long)task.closeCode,depleted?"true":"false");
    fflush(stdout);
    _exit(result);
}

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
            if (error || !message) socketFailed(self.task,2);
            NSData *data = message.type==NSURLSessionWebSocketMessageTypeData ?
                message.data : [message.string dataUsingEncoding:NSUTF8StringEncoding];
            if (!data.length || data.length>4000000) _exit(3);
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
        char *line = malloc(12000000);
        if (!line) return 6;
        while (fgets(line,12000000,stdin)) {
            @autoreleasepool {
                if (!strchr(line,'\n')) return 7;
                NSString *text = [NSString stringWithUTF8String:line];
                if (!text) return 8;
                dispatch_semaphore_t done = dispatch_semaphore_create(0);
                NSURLSessionWebSocketMessage *msg = [[NSURLSessionWebSocketMessage alloc] initWithString:text];
                [socket.task sendMessage:msg completionHandler:^(NSError *error) {
                    if (error) socketFailed(socket.task,9);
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

static NSMutableURLRequest *liveRequest(NSString *kind, NSString *key, NSString *scope) {
    NSString *address = nil, *header = @"Authorization";
    if ([kind isEqual:@"--minicpm-live-stdio"] || [kind isEqual:@"--minicpm-video-stdio"]) {
        NSInteger port = scope.integerValue;
        if (key.length || port<1 || port>65535 || ![scope isEqual:@(port).stringValue]) return nil;
        address = [NSString stringWithFormat:@"ws://127.0.0.1:%ld/v1/realtime?mode=%@",(long)port,
            [kind isEqual:@"--minicpm-video-stdio"] ? @"video" : @"chat"];
        header = nil;
    } else if (!key.length || [key rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location!=NSNotFound) {
        return nil;
    } else if ([kind isEqual:@"--gemini-live-stdio"] || [kind isEqual:@"--gemini-duplex-stdio"]) {
        address = [kind isEqual:@"--gemini-live-stdio"] ?
            @"wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent" :
            @"wss://generativelanguage.googleapis.com/v1beta/interactions/live";
        header = @"x-goog-api-key";
    } else if ([kind isEqual:@"--doubao-live-stdio"]) {
        address = @"wss://openspeech.bytedance.com/api/v3/realtime";
        header = @"X-Api-Key";
    } else if ([kind isEqual:@"--qwen-live-stdio"]) {
        if (![scope length] || [scope rangeOfString:@"^[a-z0-9][a-z0-9-]{0,61}[a-z0-9]$" options:NSRegularExpressionSearch].location==NSNotFound) return nil;
        address = [NSString stringWithFormat:@"wss://%@.cn-beijing.maas.aliyuncs.com/api-ws/v1/realtime?model=qwen3.8-omni-flash-realtime",scope];
    } else if ([kind isEqual:@"--realtime-stdio"]) {
        address = @"wss://api.openai.com/v1/realtime?model=gpt-realtime-2.1";
    } else return nil;
    NSMutableURLRequest *request = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:address]];
    if ([header isEqual:@"Authorization"]) key = [@"Bearer " stringByAppendingString:key];
    if (header) [request setValue:key forHTTPHeaderField:header];
    return request;
}

int air_realtime(const char *mode) {
    @autoreleasepool {
        // First line is private. Do not put credentials in URLs, argv or environment.
        char buffer[2200] = {0};
        if (!fgets(buffer,sizeof buffer,stdin) || !strchr(buffer,'\n')) return 1;
        buffer[strcspn(buffer,"\n")]=0;
        NSString *line = [NSString stringWithCString:buffer encoding:NSASCIIStringEncoding];
        memset_s(buffer,sizeof buffer,0,sizeof buffer);
        NSArray *parts = [line componentsSeparatedByString:@"\t"];
        if (!parts.count || parts.count>2) return 1;
        NSURLRequest *request = liveRequest([NSString stringWithUTF8String:mode],parts[0],parts.count==2 ? parts[1] : @"");
        return request ? bridge(request) : 1;
    }
}
