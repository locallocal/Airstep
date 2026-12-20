// AppKit view binding. The Rust state machine owns all decisions and the child process.
#import <AppKit/AppKit.h>
#import <stdbool.h>
#import <Carbon/Carbon.h>
#import <os/log.h>
// Opt in for a launch only. Each event must be a compile-time literal.
// Never log speech, keys, screenshots, paths, model responses or window names.
#define AIR_STAGE(label) do { if (diagnostics) os_log(OS_LOG_DEFAULT,"Airstep stage " label); } while (0)
static BOOL diagnostics;
#import "voice.h"
#import "open.h"
#import "instruments.h"
#import "companion.h"
@class AirScreen, AirTrash;

typedef void (*AirEvent)(int, const char *);
void air_render(const char *mode, const char *text, bool idle, bool locked);
enum { Tick, Ask, AbortTask, Full, Stop, Collapse, Escape, Unlock, Quit, Media, Configure, Revise, ResumeListening };

@interface AirPanel : NSObject <NSApplicationDelegate>
@property(nonatomic, strong) NSStatusItem *item;
@property(nonatomic,copy) NSString *mode, *response, *remembered;
@property(nonatomic,strong) AirTrash *trash;
@property(nonatomic,strong) AirCompanion *companion;
@property(nonatomic) BOOL idle,compact,guide,discard,shortGuard;
@property(nonatomic) NSInteger triggerMode;
@property(nonatomic,strong) NSPanel *bar,*guard;
@property(nonatomic,copy) NSString *heard, *liveError;
@property(nonatomic) double accessCheckAt;
@property(nonatomic) double trashExpiry;
@property(nonatomic,strong) AirScreen *screen;
@property(nonatomic) BOOL locked, noScreen, external, screenAttempt;
@property(nonatomic) AirEvent send;
@property(nonatomic, strong) AirVoice *voice;
@property(nonatomic) BOOL handled, noMic, configured;

@property(nonatomic, strong) NSPanel *badge, *bubble;
@property(nonatomic, strong) NSTextField *message;
@property(nonatomic, strong) NSTimer *fade, *motion;
@property(nonatomic) NSPoint lastPointer;
@property(nonatomic) BOOL nearTarget;

- (void)stopTask:(id)sender;
- (void)resume;
- (void)startListening;
- (void)quit:(id)sender;
- (void)recognize:(NSString *)text stage:(AirStage)stage;
- (void)pause;
- (void)approve:(id)sender;
- (void)cancelGuard:(id)sender;
- (void)preferences:(id)sender;
- (void)caption:(NSString *)text;
- (void)place;
- (void)indicator;
- (BOOL)locate:(NSString *)text;
@end

#ifdef AIR_VIEW_TEST
static bool air_stop_phrase(const char *value) { (void)value; return false; }
#else
extern bool air_stop_phrase(const char *);
#endif
static AirPanel *panel;
#import "drive.h"
static BOOL displayPinned(void);
#import "screen.h"
#import "spaces.h"
static EventHotKeyRef pushKey, stopKey, approveKey;
static BOOL keysHeld[4];
static void performShortcut(UInt32 number, BOOL pressed) {
    if (number < 1 || number > 3) return;
    BOOL repeat = keysHeld[number];
    keysHeld[number] = pressed;
    if (number==1 && panel.triggerMode==2) {
        if (pressed && !repeat) [panel resume];
        else if (!pressed && repeat && panel.voice.active) {
            if (panel.voice.request) [panel.voice finishAudio];
            else if (!panel.voice.task && panel.idle) [panel pause];
        }
        return;
    }
    if (!pressed || repeat) return;
    if (number==3) { if (panel.trash) [panel approve:nil]; return; }
    if (number == 2) {
        [panel pause];
        panel.send(Escape,NULL);
        if (!panel.locked) [panel caption:@"已停止"];
    } else if (panel.voice.active) {
        [panel stopTask:nil];
        if (NSApp.modalWindow) [NSApp abortModal];
    } else if (!NSApp.modalWindow) [panel resume];
}

static OSStatus hotkey(EventHandlerCallRef next, EventRef event, void *context) {
    (void)next; (void)context;
    EventHotKeyID key = {0};
    if (GetEventParameter(event,kEventParamDirectObject,typeEventHotKeyID,NULL,sizeof key,NULL,&key)
        || key.signature != 'AirS') return eventNotHandledErr;
    BOOL pressed = GetEventKind(event) == kEventHotKeyPressed;
    performShortcut(key.id,pressed);
    return noErr;
}

static void shortcuts(void) {
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
    EventTypeSpec types[] = {{kEventClassKeyboard,kEventHotKeyPressed},{kEventClassKeyboard,kEventHotKeyReleased}};
    EventTargetRef target = GetApplicationEventTarget();
    if (InstallEventHandler(target,hotkey,2,types,NULL,NULL)) return;
    RegisterEventHotKey(kVK_Return,controlKey|optionKey,(EventHotKeyID){'AirS',3},target,0,&approveKey);
    RegisterEventHotKey(kVK_Space,controlKey|optionKey,(EventHotKeyID){'AirS',1},target,0,&pushKey);
    RegisterEventHotKey(kVK_ANSI_Period,controlKey|optionKey,(EventHotKeyID){'AirS',2},target,0,&stopKey);
#endif
}

static NSImage *mark(void) {
    BOOL external=panel.external;
    NSImage *image=[NSImage imageWithSize:NSMakeSize(18,18) flipped:YES drawingHandler:^BOOL(NSRect rect) {
        NSColor *c=external?NSColor.systemOrangeColor:NSColor.blackColor;
        steps(rect,c,c);
        return YES;
    }];
    image.template = !external;
    return image;
}

static NSString *approvalKeys(void) {
    return [NSString stringWithFormat:@"%@确认    %@取消", approveKey ? @"⌃⌥回车 " : @"菜单栏 ",
            stopKey ? @"⌃⌥. " : @"右键菜单栏 "];
}

#import "computer.h"
static BOOL displayPinned(void) { return working || streaming || waitingForFrame; }
#import "settings.h"
#import "airbar.h"
#ifdef AIR_E2E_TEST
#import "../tests/latency.inc"
#endif

@implementation AirPanel
- (void)place {
    NSPoint cursor = NSEvent.mouseLocation;
    self.lastPointer = cursor;
    BOOL target = airOutline.visible;
    self.nearTarget = target;
    NSRect anchor = target ? airOutline.frame : NSMakeRect(cursor.x,cursor.y,1,1);
    NSScreen *monitor = NSScreen.mainScreen;
    for (NSScreen *candidate in NSScreen.screens) {
        if (NSPointInRect(NSMakePoint(NSMidX(anchor),NSMidY(anchor)),candidate.frame)) monitor=candidate;
    }
    NSRect area = monitor.visibleFrame;
    NSSize size = self.bubble.frame.size;
    BOOL right;
    NSPoint origin = badgePosition(area,anchor,self.message.stringValue.length ? size.width : 0,&right);
    NSPoint current = self.badge.frame.origin;
    CGFloat dx = origin.x-current.x, dy = origin.y-current.y;
    BOOL sameSide = right ? current.x>=NSMaxX(anchor)+4 : current.x+42<=NSMinX(anchor)-4;
    BOOL captionFits = !self.message.stringValue.length || (right ?
        current.x+48+size.width<=NSMaxX(area)-4 : current.x-6-size.width>=NSMinX(area)+4);
    if (sameSide && captionFits && !target && !self.trash && self.badge.visible && NSContainsRect(area,self.badge.frame)
        && !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion &&
        hypot(dx,dy)>3 && hypot(dx,dy)<700) {
        origin = NSMakePoint(round(current.x+dx*.36),round(current.y+dy*.36));
        if (!self.motion) {
            __weak AirPanel *owner = self;
            self.motion = [NSTimer timerWithTimeInterval:1.0/60 repeats:YES block:^(NSTimer *timer) {
                if (!owner) { [timer invalidate]; return; }
                [owner place];
            }];
            [NSRunLoop.mainRunLoop addTimer:self.motion forMode:NSRunLoopCommonModes];
        }
    } else {
        [self.motion invalidate];
        self.motion = nil;
    }
    if (!NSEqualPoints(current,origin)) [self.badge setFrameOrigin:origin];
    if (!self.message.stringValue.length) return;
    CGFloat x = right ? origin.x+48 : origin.x-size.width-6;
    x = MAX(NSMinX(area)+4,MIN(NSMaxX(area)-size.width-4,x));
    CGFloat y = MIN(NSMaxY(area)-size.height-4,MAX(NSMinY(area)+4,origin.y+20-size.height/2));
    [self.bubble setFrameOrigin:NSMakePoint(x,y)];
}

- (void)indicator {
    BOOL on = self.voice.active && self.voice.engine.isRunning;
    refreshBar(self.voice.active && (on || working || streaming));
    if (self.item.button.image.template==self.external) self.item.button.image=mark();
    self.companion.listening = on;
    self.companion.waiting = self.trash != nil;
    self.companion.needsDisplay = YES;
    self.item.button.toolTip = on ? @"Airstep 正在听 · 右键停止" : @"Airstep 已暂停";
    self.item.length = NSSquareStatusItemLength;
    [self place];
}

- (void)caption:(NSString *)text {
    if (!text.length) return;
    [self.fade invalidate];
    self.message.stringValue = text;
    if (self.trash) {
        [self.bubble orderOut:nil];
        [self indicator];
        showGuard();
        return;
    }
    NSSize measured = [self.message.cell cellSizeForBounds:NSMakeRect(0,0,284,500)];
    CGFloat width = MAX(52,MIN(316,ceil(measured.width)+32));
    CGFloat height = MAX(34,MIN(148,ceil(measured.height)+17));
    [self.bubble setContentSize:NSMakeSize(width,height)];
    self.message.frame = NSMakeRect(14,8,width-28,height-16);
    [self indicator];
    [self.bubble orderFrontRegardless];
    self.fade = [NSTimer scheduledTimerWithTimeInterval:text.length>24 ? 5 : 2.3 repeats:NO block:^(NSTimer *timer) {
        (void)timer;
        [panel.bubble orderOut:nil];
        panel.message.stringValue = @"";
        [panel place];
    }];
}

- (void)pause {
    invalidateTurn();
    [self.fade invalidate];
    [self.bubble orderOut:nil];
    self.message.stringValue=@"";
    self.screenAttempt = NO;
    self.liveError=nil; self.accessCheckAt=0;
    [self.screen stop];
    [self.voice stop];
    self.companion.hearing = NO;
    self.handled = NO;
    disarm();
    [self indicator];
}

- (void)resume {
    if (!preferences.window.visible && !self.locked && self.idle && !self.voice.active && !self.noMic)
        self.send(ResumeListening,NULL);
}

- (void)startListening {
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
    if (preferences.window.visible || self.locked || !self.idle || self.voice.active) return;
    if (self.triggerMode==2 && !keysHeld[1]) {
        [self caption:@"按住 ⌃⌥ 空格说话"]; return;
    }
    self.voice.singleShot=self.triggerMode==2;
    self.voice.pcm = nil;
    self.voice.pcmRate = needs16k(self.mode) ? 16000 : 24000;
    if (liveMode(self.mode)) self.voice.pcm = ^(NSData *data) { acceptPCM(data); };
    if (!self.noMic) {
        if (self.external && !self.noScreen && !liveMode(self.mode))
            self.send(Media,"warm");
        [self.voice start];
    }

#endif
}

- (BOOL)locate:(NSString *)text {
    NSString *title = text;
    id window = observedWindow;
    pid_t pid = observedPID;
    if (!window || !permittedTitle(title)) { abortTurn(@"无法核对按钮，请检查辅助功能。"); return NO; }
    NSUInteger token = turnID;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        AirMatch *match = findButton(window,pid,title);
        dispatch_async(dispatch_get_main_queue(), ^{
            if (token!=turnID || !working) return;
            if (!match || !sameTarget() || !stillVisible(match)) {
                abortTurn(@"未找到唯一可见的同名按钮，已取消。");
                return;
            }
            if (panel.guide) {
                abortTurn([@"引导 · 点击“" stringByAppendingFormat:@"%@”",title]);
                pointTo(match);
                NSUInteger serial=lookupID;
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW,3*NSEC_PER_SEC),dispatch_get_main_queue(),^{
                    if (serial==lookupID) forgetTarget();
                });
                return;
            }
            pointTo(match);
            [panel place];
            selection = match;
            air_input(4,0);
        });
    });
    return YES;
}

- (void)recognize:(NSString *)text stage:(AirStage)stage {
    if (stage == Listening || stage == Preparing || stage == Fault) {
        if (working && speculative && !speechFinal) abortTurn(@"未收到完整语音，已停止。");
        if (!working) { endMedia(); spoken=nil; self.heard=nil; }
        revision++;
        self.handled = NO;
        [self indicator];
        if (stage == Preparing && SFSpeechRecognizer.authorizationStatus!=SFSpeechRecognizerAuthorizationStatusAuthorized) {
            [self caption:@"等待系统授权"];
        }
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
        if (stage == Listening && !self.noScreen && !self.screenAttempt) {
            self.screenAttempt = YES;
            [self.screen startWithPrompt:YES];
        }
#endif
        if (stage == Fault) {
            [self stopTask:nil];
            self.response = text;
            [self caption:text];
        }
        return;
    }
    if (air_stop_phrase(text.UTF8String) || [text hasSuffix:@"停止"] || [text.lowercaseString hasSuffix:@" stop"]) {
        [self stopTask:nil];
        return;
    }
    if (self.handled || NSApp.modalWindow || !self.voice.active || !text.length) return;
    if (waitingForFrame) { waitingForFrame=NO; followup=nil; }
    BOOL final = stage == Final;
    BOOL awake = self.triggerMode!=0 || [text hasPrefix:@"助手"] ||
        [text.lowercaseString hasPrefix:@"airstep "] || [text.lowercaseString hasPrefix:@"airstep,"];
    if (final) {
        if (awake) { AIR_STAGE("voice-final"); }
        else { AIR_STAGE("voice-not-addressed"); }
    }
    if (!working || (speculative && !speechFinal))
        self.heard=awake && !IsSecureEventInputEnabled()?text:nil;
    NSUInteger change = ++revision;
    if (working && speculative && !speechFinal) {
        if (!awake || (earlySent && !dispatchPending && ![text hasPrefix:submitted])) {
            self.handled = YES;
            abortTurn(earlySent ? @"指令已修改，已停止后续动作。" : @"语音已修改，已取消。");
            return;
        }
        spoken = text;
        if (final) {
            finalSpeechAt=uptime();
            beginMedia(YES);
            self.handled = speechFinal = YES;
        }
        if (earlySent && !dispatchPending) {
            if (final && feedbackReady) observeFrame(@"");
            return;
        }
        if (![text isEqual:submitted] || revising) {
            if (!revising) {
                double revoked=uptime();
                ++decisionSerial;
                disarm();
                dispatchPending=earlySent=NO;
                pendingStep=nil;
                revising=YES;
                self.send(Revise,NULL);
                timing("revision_to_revoke",revoked);
            }
            NSUInteger task=turnID;
            void (^latest)(void)=^{
                if (working && revising && task==turnID && change==revision && self.voice.active)
                    observeFrame(spoken);
            };
            if (final) latest();
            // Revoke once and keep streaming the revised utterance until final.
            else if ([self.mode containsString:@"Gemini Live"] || [self.mode containsString:@"GPT-Live"]) return;
            else dispatch_after(dispatch_time(DISPATCH_TIME_NOW,140*NSEC_PER_MSEC),dispatch_get_main_queue(),latest);
        } else if (final && waitForFinal) observeFrame(spoken);
        return;
    }
    // Keep only one final follow-up under the selected trigger policy.
    // Never carry microphone data or an approval into a later task.
    if (working && speechFinal && !self.trash) {
        followup=nil;
        if (final && awake && !IsSecureEventInputEnabled() && ![text isEqual:spoken] && text.length<=1000) {
            followup=text;
            followupUntil=uptime()+10;
            AIR_STAGE("followup-queued");
            [self caption:@"完成当前任务后继续…"];
        }
        return;
    }
    if (working || !self.idle) { self.handled = YES; return; }
    if (final) self.handled = YES;
    if (![self.mode hasPrefix:@"Computer Use"]) {
        if (final) [self caption:@"需要视觉模型 · 请在菜单栏的“模型与服务”中设置。"];
        return;
    }
    if (!awake) {
        spoken=nil;
        endMedia();
        if (final) [self caption:@"请以“助手”开头，唤醒后才会发送转写和画面。"];
        return;
    }
    if (final && self.screen.active && self.screen.scene && !self.screen.frame &&
        !IsSecureEventInputEnabled() && [self.screen scopeCurrent] && [self.screen displayCurrent]) {
        turnDisplay=self.screen.display;
        waitForFreshFrame(text,uptime()+1.5);
        [self caption:@"正在获取当前画面…"];
        return;
    }
    if (!self.screen.active || !self.screen.frame || ![self.screen scopeCurrent] || ![self.screen displayCurrent]) {
        if (final) { AIR_STAGE("screen-not-ready"); }
        if (final) [self caption:self.screen.needsPermission ?
            @"没有发送指令 · 请在系统设置的“屏幕与系统音频录制”中允许 Airstep，按系统提示重新打开。" :
            self.screen.problem ?: @"未获取到可用画面，请切回目标应用再说一次。"];
        return;
    }
    if (self.external && !self.handled && !spoken && !liveMode(self.mode)) {
        panel.send(Media,"warm");
        spoken = text;
    }
    self.liveError=nil;
    // A queued transcript (including a delayed Space switch) has no retained
    // audio. Don't open a billed Live session that cannot delegate a request.
    if (final && !streaming && !lead.length && [self.mode containsString:@"GPT-Live"]) {
        self.liveError=@"GPT-Live · 没有保留这句原声，请重新说一次。";
        [self caption:self.liveError];
        return;
    }
    if (!streaming) rememberScrollAnchor();
    beginMedia(final);
    if (liveMode(self.mode) && !streaming) {
        if (final) [self caption:@"实时输入尚未就绪，请检查画面和焦点后重试。"];
        return;
    }
    double speechStart=self.voice.speechStart;
    if (self.voice.level) {
        uint64_t first=atomic_load(&self.voice.level->firstSound);
        if (first) speechStart=[AVAudioTime secondsForHostTime:first];
    }
    void (^begin)(void) = ^{
        if (change!=revision || working || !self.idle || !self.voice.active || NSApp.modalWindow) return;
        ++turnID;
        if (!resumeRequest) completedSteps=NSMutableArray.new;
        forgetResume();
        speechAt=speechStart;
        finalSpeechAt=final ? uptime() : 0;
        spoken = text;
        speechFinal = final;
        working = YES;
        turnDisplay = self.screen.display;
        [self caption:final ? @"正在看屏幕…" : @"边听边看…"];
        observeFrame(text);
    };
    if (final) begin();
    // Autonomous duplex calls cannot be revised by injecting a new text turn.
    else if (self.guide || self.triggerMode==2 || [self.mode containsString:@"Duplex"] || [self.mode containsString:@"Doubao"]) return;
    else if (text.length >= (self.external ? 6 : 4))
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,140*NSEC_PER_MSEC),dispatch_get_main_queue(),begin);
}

- (void)preferences:(id)sender {
    (void)sender;
    if (NSApp.currentEvent.type==NSEventTypeRightMouseUp) { [self stopTask:nil]; return; }
    NSMenu *menu = [NSMenu new];
    NSString *audio = self.voice.active ? @"正在听" : @"麦克风已关闭";
    NSString *visual = self.screen.active ? @"显示器全屏" : @"画面关闭";
    [menu addItemWithTitle:[NSString stringWithFormat:@"%@ · %@",audio,visual] action:NULL keyEquivalent:@""];
    [menu addItemWithTitle:self.voice.diagnostic action:NULL keyEquivalent:@""];
    NSString *problem=self.screen.problem ?: self.liveError;
    if (problem.length) [menu addItemWithTitle:problem action:NULL keyEquivalent:@""];
    [menu addItemWithTitle:self.remembered ?: self.mode ?: @"正在连接" action:NULL keyEquivalent:@""];
    [menu addItem:NSMenuItem.separatorItem];
    NSArray *options = @[@"普通话", @"English (US)", @"模型与服务…",
        @"停止", self.locked ? @"解锁" : @"恢复监听", @"系统权限…", @"退出 Airstep"];
    for (NSInteger i=1;i<8;i++) {
        if (i==4) [menu addItem:NSMenuItem.separatorItem];
        NSMenuItem *entry = [menu addItemWithTitle:options[i-1] action:@selector(option:) keyEquivalent:@""];
        entry.target = self;
        entry.tag = i;
        if (i==1 || i==2) entry.state = [self.voice.language isEqualToString:i==1 ? @"zh-CN" : @"en-US"];
        if ((preferences.window.visible && (i<=3 || i==5)) || (i<4 && !self.idle) || (i==5 && !self.locked && (self.voice.active || self.noMic))) entry.action=NULL;
    }
    if (self.trash) {
        NSMenuItem *review = [menu insertItemWithTitle:@"确认移到废纸篓" action:@selector(approve:) keyEquivalent:@"" atIndex:2];
        review.target = self;
    }
    if (heldGoal && uptime()<resumeUntil && self.idle && !self.locked) {
        NSMenuItem *again=[menu insertItemWithTitle:@"重新看屏并继续上次任务" action:@selector(continueTask:) keyEquivalent:@"" atIndex:2];
        again.target=self;
    }
    [menu popUpMenuPositioningItem:nil atLocation:NSEvent.mouseLocation inView:nil];
}

- (void)handlePointerOrKey:(NSEventType)type {
    if (type==NSEventTypeMouseMoved) {
        if (!self.motion && !self.trash) [self place];
        return;
    }
    if (type==NSEventTypeKeyDown && (working || streaming || waitingForFrame) && !self.trash) [self takeOver];
}

- (void)takeOver {
    AIR_STAGE("takeover");
    NSString *goal=spoken;
    NSArray *history=completedSteps.copy;
    BOOL mayResume=speechFinal && history.count && history.count<6 && !pendingStep && !panel.trash;
    CGDirectDisplayID display=turnDisplay;
    abortTurn(mayResume ? @"检测到键盘输入 · 20 秒内可从菜单继续" : @"检测到键盘输入，任务已停止");
    if (mayResume) {
        heldDisplay=display;
        heldStamp=panel.screen.newest;
        heldGoal=goal;
        heldActions=history;
        resumeUntil=uptime()+20;
    }
}

- (void)continueTask:(id)sender {
    if (heldGoal && self.screen.newest<=heldStamp) { [self caption:@"等待新画面后再试。"]; return; }
    if (!heldGoal || working || !self.idle || !self.voice.active || self.locked || uptime()>=resumeUntil ||
        !self.screen.active || !self.screen.frame || self.screen.display!=heldDisplay || IsSecureEventInputEnabled()) {
        forgetResume();
        [self caption:@"任务已过期或目标已变化，请重新说出指令。"];
        return;
    }
    NSString *goal=heldGoal;
    completedSteps=heldActions.mutableCopy;
    forgetResume();
    // Re-observe without including microphone audio recorded during takeover.
    lead=nil;
    resumeRequest=YES;
    self.handled=NO;
    [self recognize:goal stage:Final];
    if (!working) resumeRequest=NO;
}

- (void)option:(NSMenuItem *)item {
    switch (item.tag) {
        case 1: case 2: {
            BOOL active = self.voice.active;
            [self pause];
            self.voice.language = item.tag==1 ? @"zh-CN" : @"en-US";
            [NSUserDefaults.standardUserDefaults setObject:self.voice.language forKey:@"spokenLanguage"];
            if (active) [self resume];
            break;
        }
        case 3:
            [self pause];
            self.send(Full,NULL);
            break;
        case 4: [self stopTask:nil]; break;
        case 5:
            if (self.locked) self.send(Unlock,NULL);
            else [self resume];
            break;
        case 6:
            [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy"]];
            break;
        case 7: [self quit:nil]; break;
    }
}

- (void)applicationDidFinishLaunching:(NSNotification *)note {
    (void)note;
    for (NSString *event in @[NSWorkspaceWillSleepNotification, NSWorkspaceSessionDidResignActiveNotification,
                              NSWorkspaceScreensDidSleepNotification]) {
        [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:event object:nil
            queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
                (void)note;
                [panel stopTask:nil];
            }];
    }
    diagnostics=[NSProcessInfo.processInfo.environment[@"AIRSTEP_DIAGNOSTICS"] isEqual:@"1"];
    AIR_STAGE("started");
    self.item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
    self.item.button.image = mark();
    self.item.button.imagePosition = NSImageLeft;
    self.item.button.toolTip = @"Airstep · 菜单";
    [self.item.button setAccessibilityLabel:@"Airstep"];
    self.item.button.target = self;
    self.item.button.action = @selector(preferences:);
    [self.item.button sendActionOn:NSEventMaskLeftMouseUp | NSEventMaskRightMouseUp];

    self.badge = floating(NSMakeSize(42,42));
    self.badge.hasShadow = NO;
    self.companion = [[AirCompanion alloc] initWithFrame:self.badge.contentView.bounds];
    self.badge.contentView = self.companion;
    [self place];
    [self.badge orderFrontRegardless];
    self.bubble = floating(NSMakeSize(160,34));
    InstrumentSurface *surface=[[InstrumentSurface alloc] initWithFrame:self.bubble.contentView.bounds];
    surface.paint=^(NSRect r) {
        metal(r,10);
        box(NSMakeRect(5,NSMidY(r)-7,3,14),1,signalRed(),nil);
    };
    self.message = [NSTextField wrappingLabelWithString:@""];
    self.message.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
    self.message.textColor = ink();
    self.message.maximumNumberOfLines = 7;
    self.message.lineBreakMode = NSLineBreakByWordWrapping;
    [surface addSubview:self.message];
    self.bubble.contentView = surface;
    self.voice = [AirVoice new];
    shortcuts();
    NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
    self.voice.language = [[prefs stringForKey:@"spokenLanguage"] isEqualToString:@"en-US"] ? @"en-US" : @"zh-CN";
    self.noMic = [NSProcessInfo.processInfo.arguments containsObject:@"--no-mic"];
    self.noScreen = self.noMic || [NSProcessInfo.processInfo.arguments containsObject:@"--no-screen"];
    ceramic=[prefs boolForKey:@"ceramicConsole"];
    self.message.textColor=ink();
    buildInstruments();
    self.discard=YES;
    self.triggerMode=1;
    self.screen = [AirScreen new];
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
    for (NSNotificationName name in @[NSWorkspaceDidActivateApplicationNotification,NSWorkspaceActiveSpaceDidChangeNotification]) {
        [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:name object:nil
            queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *n) {
                (void)n;
                [panel.screen sceneChanged];
            }];
    }
#endif
    self.screen.report = ^(NSString *status) {
        if (panel.screen.needsPermission) { AIR_STAGE("missing-capture-permission"); }
        if (!panel.trash) [panel caption:status];
    };
    self.voice.update = ^(NSString *text, AirStage stage) { [panel recognize:text stage:stage]; };
    [self indicator];
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
    if (!self.noMic) [NSEvent addGlobalMonitorForEventsMatchingMask:NSEventMaskKeyDown|NSEventMaskMouseMoved handler:^(NSEvent *event) {
        if (event.type==NSEventTypeMouseMoved) {
            [panel handlePointerOrKey:event.type];
            return;
        }
        if (!manualKey(kCGEventKeyDown,event.CGEvent)) return;
        if (event.keyCode==kVK_Escape) {
            if (!event.isARepeat && !preferences.window.visible) {
                performShortcut(2,YES);
                performShortcut(2,NO);
            }
            return;
        }
        [panel handlePointerOrKey:event.type];
    }];
#endif
    NSTimer *timer = [NSTimer timerWithTimeInterval:0.08 repeats:YES block:^(NSTimer *t) {
        (void)t;
        panel.send(Tick, NULL);
        if (heldGoal && uptime()>=resumeUntil) forgetResume();
        if (panel.voice.singleShot && panel.voice.active && !panel.voice.request && !panel.voice.task &&
            !keysHeld[1] && !working && !panel.trash) [panel pause];
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
        // Recheck an existing system grant without repeating the permission prompt.
        // A rejected command is never saved for replay when the grant arrives.
        if (panel.screen.needsPermission && panel.voice.active && !panel.noScreen &&
            !panel.locked && !working && !preferences.window.visible && uptime()>=panel.accessCheckAt) {
            panel.accessCheckAt=uptime()+2;
            if (CGPreflightScreenCaptureAccess()) {
                lead=nil;
                [panel.screen startWithPrompt:NO];
                // Drop the current utterance, including any pre-grant audio.
                if (panel.voice.task) [panel.voice nextTurn:NO];
                if (panel.screen.active) [panel caption:@"屏幕权限已生效，请重新说出指令。"];
            }
        }
#endif
        checkFollowup();
        videoTick();
        tickInstruments();
        BOOL signal = panel.voice.hearing;
        if (signal != panel.companion.hearing) {
            panel.companion.hearing = signal;
            panel.companion.needsDisplay = YES;
        }
        handoffTick();
        if (!panel.motion && !panel.trash && (panel.nearTarget!=airOutline.visible ||
            !NSEqualPoints(panel.lastPointer,NSEvent.mouseLocation))) [panel place];
        if (panel.trash && NSProcessInfo.processInfo.systemUptime >= panel.trashExpiry) {
            abortTurn(@"删除确认已过期，未执行。");
        }
    }];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
    self.send(Tick, NULL);
    if ([NSProcessInfo.processInfo.arguments containsObject:@"--show"]) [self caption:@"Airstep"];
#ifdef AIR_E2E_TEST
#import "../tests/native.inc"
#endif
#ifdef AIR_VIEW_TEST
    dispatch_async(dispatch_get_main_queue(), ^{
        NSCAssert(panel.badge.visible && panel.item.button.image != nil, @"icon-only startup");
        NSCAssert(!panel.trash, @"no pending trash");
        [panel stopTask:nil];
        [panel quit:nil];
    });
#endif
}
- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)visible {
    (void)app; (void)visible;
    if (!self.trash) [self caption:self.voice.active ? @"正在听" : @"已暂停"];
    return YES;
}
- (void)cancelGuard:(id)sender {
    if (self.trash) abortTurn(@"已取消，文件未移动。");
}
- (void)approve:(id)sender {
    (void)sender;
    AirTrash *file = self.trash;
    if (!file) return;
    self.trash = nil;
    BOOL ok = working && self.voice.active && moveToTrash(file,self.trashExpiry);
    invalidateTurn();
    self.send(AbortTask,NULL);
    [self caption:ok ? @"已移到废纸篓" : @"目标已变、过期或无法移到废纸篓，未执行。"];
}
- (void)stopTask:(id)sender {
    (void)sender;
    double start=uptime();
    [self pause];
    self.send(Stop,NULL);
    timing("stop_to_revoked",start);
    [self caption:@"已停止"];
}
- (void)quit:(id)sender {
    (void)sender;
    [self pause];
    [self.motion invalidate];
    self.send(Quit, NULL);
    if (pushKey) UnregisterEventHotKey(pushKey);
    if (stopKey) UnregisterEventHotKey(stopKey);
    if (approveKey) UnregisterEventHotKey(approveKey);
    [NSApp stop:nil];
    // A timer or accessibility action may run outside sendEvent:. Wake the
    // AppKit event loop so Rust can reap the child even with no more clicks.
    [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
        location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil
        subtype:0 data1:0 data2:0] atStart:YES];
}
@end

void air_render(const char *mode, const char *text, bool idle, bool locked) {
    panel.mode = [NSString stringWithUTF8String:mode];
    panel.external = [panel.mode containsString:@"外部"] || [panel.mode containsString:@"本机网关"];
    panel.response = [NSString stringWithUTF8String:text];
    panel.locked = locked;
    panel.idle = idle;
    BOOL changed = [panel.response hasPrefix:@"服务设置"];
    BOOL stop = locked || [panel.response isEqual:@"已停止。"] || [panel.response hasPrefix:@"已停止 · 任务超时"] || [panel.response hasPrefix:@"本机服务已断开"];
    if (stop || (changed && panel.configured)) [panel pause];
    if (stop && preferences.busy) [preferences fail:@"配置被中断，请重新打开设置核对。"];
    if (idle && working) {
        if ([panel.response hasPrefix:@"GPT-Live · "]) {
            panel.liveError=panel.response;
            AIR_STAGE("gpt-live-error");
        } else if ([panel.response hasPrefix:@"Gemini Live · "]) {
            panel.liveError=panel.response;
            if ([panel.response containsString:@"预付额度已耗尽"]) { AIR_STAGE("prepaid-exhausted"); }
            else if ([panel.response containsString:@"1011"]) { AIR_STAGE("live-1011"); }
            else if ([panel.response containsString:@"没有调用动作"]) { AIR_STAGE("missing-tool"); }
            else if ([panel.response containsString:@"重复了"]) { AIR_STAGE("duplicate-step"); }
            else if ([panel.response containsString:@"编号不符"]) { AIR_STAGE("wrong-request"); }
            else if ([panel.response containsString:@"媒体未就绪"]) { AIR_STAGE("media-inactive"); }
            else if ([panel.response containsString:@"撤销"]) { AIR_STAGE("tool-revoked"); }
            else if ([panel.response containsString:@"服务端已打断"]) { AIR_STAGE("live-interrupted"); }
            else if ([panel.response containsString:@"字段无效"]) { AIR_STAGE("invalid-fields"); }
            else { AIR_STAGE("live-error"); }
        } else if ([panel.response hasPrefix:@"仅回答，未操作 · "]) { AIR_STAGE("answer-only"); }
        else if ([panel.response hasPrefix:@"模型判断 · "]) { AIR_STAGE("model-finished"); }
        else if ([panel.response hasPrefix:@"模型未确认"]) { AIR_STAGE("unverified"); }
        else if ([panel.response hasPrefix:@"没有可核对的地址栏"]) { AIR_STAGE("missing-address"); }
        else if ([panel.response hasPrefix:@"实时决策超时"]) { AIR_STAGE("decision-timeout"); }
        else if ([panel.response hasPrefix:@"已停止 · "]) {
            AIR_STAGE("model-declined");
            if ([panel.mode containsString:@"GPT-Live"] && !completedSteps.count && !stop)
                panel.liveError=@"GPT-Live · 模型选择停止，未执行动作。";
        }
        else { AIR_STAGE("model-stopped"); }
        NSString *next=uptime()<followupUntil && [panel.response hasPrefix:@"模型判断 · "] ? followup : nil;
        timing("final_to_result",finalSpeechAt);
        invalidateTurn();
        if (next) waitForFreshFrame(next,MIN(followupUntil,uptime()+2));
    }
    if (panel.configured && !panel.trash && !preferences.window.visible) [panel caption:panel.response];
    if (locked) [panel caption:@"已锁定 · 菜单栏可解锁"];
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
    if (idle && !panel.configured) {
        panel.configured=YES;
        [panel caption:panel.response];
    }
#endif
    [panel indicator];
}

// Called by the pipe reader. UI state stays on the AppKit main queue.
void air_wake(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        if (panel.message && panel.send) panel.send(Tick, NULL);
    });
}

void air_run(AirEvent callback) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory];
        panel = AirPanel.new;
        panel.send = callback;
        app.delegate = panel;
        [app run];
    }
}
