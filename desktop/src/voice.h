#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>
#import <Speech/Speech.h>
#import <stdatomic.h>
#import "media.h"
#import <mach/mach_time.h>

// Per-turn signal only. No PCM, transcript or device name is persisted.
// The audio thread only inspects the buffer it already receives for recognition.
@interface AirLevel : NSObject {
@public
    atomic_uint_fast64_t lastSound, firstSound;
    atomic_uint strength;
}
@end
@implementation AirLevel
@end
// A late transcript can already include part of the quiet interval. Keep a
// separate minimum for text revisions and fall back if the meter is stale.
static double endpointDelay(double quiet) {
    if (quiet<0 || quiet>.75) return .42;
    return MAX(.20,.42-quiet);
}
// A fan or steady room noise can keep lastSound moving indefinitely. A
// stable partial may end audio input, but only the recognizer can finalize it.
static double remainingEndpointDelay(double quiet, double stable) {
    if (quiet<0 || quiet>=.42 || stable>=1.5) return 0;
    return MAX(.01,MIN(.42-quiet,1.5-stable));
}
static void observeLevel(AirLevel *meter, AVAudioPCMBuffer *buf, uint64_t stamp) {
    float *const *samples = buf.floatChannelData;
    if (!samples || !buf.frameLength) return;
    NSUInteger stride = buf.stride;
    float sum = 0;
    unsigned count = 0;
    for (AVAudioFrameCount i = 0; i < buf.frameLength; i += 4) {
        float value = samples[0][i*stride];
        sum += value * value;
        count++;
    }
    atomic_store_explicit(&meter->strength,count ? (unsigned)MIN(100.,sqrt(sum/count)*900.) : 0,memory_order_relaxed);
    if (count && sum > count * 0.00001f) {
        uint_fast64_t expected=0;
        atomic_compare_exchange_strong(&meter->firstSound,&expected,stamp);
        atomic_store_explicit(&meter->lastSound,stamp,memory_order_relaxed);
    }
}

// Device-only streaming. No audio files. All state transitions on the main queue.
typedef NS_ENUM(NSInteger, AirStage) { Preparing, Listening, Partial, Final, Fault };
@interface AirVoice : NSObject
@property (strong) AVAudioEngine *engine;
@property (strong) AirLevel *level;
@property (copy) NSString *health;
@property double listeningSince, speechStart, lastRevisionAt;
@property (strong) SFSpeechRecognizer *recognizer;
@property (strong) SFSpeechAudioBufferRecognitionRequest *request;
@property (strong) SFSpeechRecognitionTask *task;
@property (strong) NSTimer *deadline, *silence;
@property (copy) NSString *language, *partial;
@property double pcmRate;
@property (copy) void (^pcm)(NSData *);
@property (copy) void (^update)(NSString *, AirStage);
@property NSUInteger serial, failures;
@property BOOL active, tapped, singleShot;
- (void)stop;
- (void)start;
- (void)finishAudio;
- (BOOL)hearing;
- (double)quietSeconds;
@end

@implementation AirVoice
- (void)endAudio {
    if (self.tapped) {
        [self.engine.inputNode removeTapOnBus:0];
        self.tapped = NO;
    }
    [self.engine stop];
    self.engine = nil;
    if (self.level) {
        uint64_t start=atomic_load(&self.level->firstSound);
        if (start) self.speechStart=[AVAudioTime secondsForHostTime:start];
    }
    self.level = nil;
    [self.request endAudio];
    self.request = nil;
}

- (void)clearTurn {
    self.serial++;
    [self.deadline invalidate];
    [self.silence invalidate];
    self.deadline = self.silence = nil;
    [self endAudio];
    [self.task cancel];
    self.task = nil;
    self.partial = nil;
}

- (void)stop {
    self.active = NO;
    self.health = nil;
    [self clearTurn];
    self.recognizer = nil;
}

- (void)fail:(NSString *)reason {
    [self stop];
    self.update(reason,Fault);
    self.health = reason;
}

- (NSTimer *)after:(double)delay run:(void (^)(void))block {
    NSUInteger token = self.serial;
    NSTimer *timer = [NSTimer timerWithTimeInterval:delay repeats:NO block:^(NSTimer *t) {
        (void)t;
        if (token == self.serial && self.active) block();
    }];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
    return timer;
}

- (void)nextTurn:(BOOL)error {
    if (!self.active) return;
    if (self.partial.length) self.health = @"没有最终转写，请停顿后再说";
    else if (error) self.health = @"设备端语音识别中断，正在重试";
    [self clearTurn];
    if (self.singleShot) return;
    self.failures = error ? self.failures + 1 : 0;
    if (self.failures >= 3) {
        [self fail:@"设备端识别连续失败，已暂停。请检查听写语言和麦克风。"];
        return;
    }
    self.deadline = [self after:error ? 1.0 : 0.035 run:^{ [self capture]; }];
}

- (void)finishAudio {
    if (!self.request) return;
    [self.silence invalidate];
    [self.deadline invalidate];
    [self endAudio];
    self.deadline = [self after:3 run:^{ [self nextTurn:NO]; }];
}

- (void)endIfQuiet {
    if (!self.request || self.singleShot || !self.partial.length) return;
    double stable = NSProcessInfo.processInfo.systemUptime-self.lastRevisionAt;
    double delay = remainingEndpointDelay([self quietSeconds],stable);
    if (delay>0) {
        self.silence = [self after:delay run:^{ [self endIfQuiet]; }];
    } else {
        if (stable>=1.5) { AIR_STAGE("voice-stable-end"); }
        [self finishAudio];
    }
}

- (void)transcript:(NSString *)text final:(BOOL)final token:(NSUInteger)token {
    if (token != self.serial || !self.active) return;
    if (final) {
        if (text.length) {
            self.partial = nil;
            self.failures = 0;
            self.update(text,Final);
        }
        if (token == self.serial) [self nextTurn:NO];
    } else if (text.length && self.request && ![text isEqualToString:self.partial]) {
        self.failures = 0;
        self.health = @"已收到语音，正在识别";
        self.partial = text;
        self.lastRevisionAt = NSProcessInfo.processInfo.systemUptime;
        [self.silence invalidate];
        self.update(text,Partial);
        if (token != self.serial) return;
        // Endpoint on quiet audio, independent of the words being spoken.
        if (!self.singleShot) self.silence = [self after:endpointDelay([self quietSeconds]) run:^{ [self endIfQuiet]; }];
    }
}

- (void)capture {
    if (!self.active) return;
    if (SFSpeechRecognizer.authorizationStatus != SFSpeechRecognizerAuthorizationStatusAuthorized ||
        [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio] != AVAuthorizationStatusAuthorized) {
        [self fail:@"请检查系统设置中的麦克风和语音识别权限。"];
        return;
    }
    if (!self.recognizer.supportsOnDeviceRecognition) {
        [self fail:@"此语言的设备端识别不可用，请点菜单栏阶梯图标切换语言。"];
        return;
    }
    if (!self.recognizer.available) { [self nextTurn:YES]; return; }
    NSUInteger token = self.serial;
    SFSpeechAudioBufferRecognitionRequest *audio = [SFSpeechAudioBufferRecognitionRequest new];
    audio.requiresOnDeviceRecognition = YES;
    audio.shouldReportPartialResults = YES;
    audio.taskHint = SFSpeechRecognitionTaskHintDictation;
    audio.contextualStrings = @[@"停止", @"Airstep"];
    self.request = audio;
    @try {
        self.engine = [AVAudioEngine new];
        AVAudioInputNode *input = self.engine.inputNode;
        AVAudioFormat *format = [input outputFormatForBus:0];
        if (!format.channelCount || format.sampleRate <= 0) {
            [self fail:@"没有可用的麦克风。"];
            return;
        }
        AirLevel *meter = [AirLevel new];
        self.speechStart=0;
        self.level = meter;
        self.listeningSince = NSProcessInfo.processInfo.systemUptime;
        AirPCM *track = self.pcm ? [[AirPCM alloc] initWithFormat:format rate:self.pcmRate] : nil;
        if (self.pcm && !track) { [self fail:@"音频转换不可用。"]; return; }
        track.output = ^(NSData *data) {
            if (token==self.serial && self.active && self.pcm) self.pcm(data);
        };
        AVAudioNodeTapBlock tap = ^(AVAudioPCMBuffer *buf, AVAudioTime *time) {
            (void)time;
            observeLevel(meter,buf,mach_absolute_time());
            [audio appendAudioPCMBuffer:buf];
            [track push:buf];
        };
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 270000
        if (@available(macOS 27.0,*)) {
            NSError *problem = nil;
            if (![input installTapOnBus:0 bufferSize:1024 format:format error:&problem block:tap]) {
                [self fail:@"音频输入不可用，请检查麦克风。"];
                return;
            }
        } else
#endif
        {
            // Only for SDKs or systems predating the error-reporting overload.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            [input installTapOnBus:0 bufferSize:1024 format:format block:tap];
#pragma clang diagnostic pop
        }
        self.tapped = YES;
        if (![self.engine startAndReturnError:nil]) {
            [self fail:@"无法启动录音，请检查设备。"];
            return;
        }
        self.task = [self.recognizer recognitionTaskWithRequest:audio resultHandler:^(SFSpeechRecognitionResult *result, NSError *error) {
            dispatch_async(dispatch_get_main_queue(), ^{
                if (token != self.serial || !self.active) return;
                if (error && !result.isFinal) { [self nextTurn:error.code != 1110]; return; }
                [self transcript:result.bestTranscription.formattedString final:result.isFinal token:token];
            });
        }];
    } @catch (NSException *exception) {
        (void)exception;
        [self fail:@"音频设备异常，已暂停。"];
        return;
    }
    self.update(@"正在听",Listening);
    self.deadline = [self after:45 run:^{ [self finishAudio]; }];
}

- (double)quietSeconds {
    AirLevel *level = self.level;
    if (!level) return -1;
    uint64_t last = atomic_load_explicit(&level->lastSound,memory_order_relaxed);
    if (!last) return -1;
    return [AVAudioTime secondsForHostTime:mach_absolute_time()-last];
}
- (BOOL)hearing {
    double quiet=[self quietSeconds];
    return quiet>=0 && quiet<.30;
}

- (NSString *)diagnostic {
    if (!self.active) return self.health ?: @"麦克风已关闭";
    if (self.hearing) return @"检测到声音";
    AirLevel *level = self.level;
    if (level && !atomic_load_explicit(&level->lastSound,memory_order_relaxed)
        && NSProcessInfo.processInfo.systemUptime-self.listeningSince > 5)
        return @"未检测到声音，请检查系统输入设备";
    return self.health ?: @"等待语音指令";
}

- (void)start {
    [self stop];
    self.failures = 0;
    if (![NSBundle.mainBundle objectForInfoDictionaryKey:@"NSSpeechRecognitionUsageDescription"] ||
        ![NSBundle.mainBundle objectForInfoDictionaryKey:@"NSMicrophoneUsageDescription"]) {
        self.update(@"语音控制请从 Airstep.app 启动。",Fault);
        return;
    }
    self.active = YES;
    NSUInteger token = self.serial;
    self.update(@"等待麦克风与语音识别许可",Preparing);
    [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus status) {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (token != self.serial) return;
            if (status != SFSpeechRecognizerAuthorizationStatusAuthorized) {
                [self fail:@"语音识别未授权。请检查系统设置 → 隐私与安全性。"];
                return;
            }
            self.recognizer = [[SFSpeechRecognizer alloc] initWithLocale:[NSLocale localeWithLocaleIdentifier:self.language]];
            [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted) {
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (token != self.serial) return;
                    if (granted) [self capture];
                    else [self fail:@"麦克风未授权。请检查系统设置 → 隐私与安全性。"];
                });
            }];
        });
    }];
}
@end
