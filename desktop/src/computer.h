// All task decisions come from the visual model. The client owns permission,
// observation freshness, interruption, target identity and the delete gate.
static NSUInteger turnID;
static BOOL working, speculative, speechFinal, earlySent, waitForFinal, feedbackReady;
static NSString *spoken, *submitted;
static NSUInteger revision, decisionSerial;
static uint64_t observedStamp, heldStamp;
static BOOL revising, resumeRequest, dispatchPending;
static double speechAt, proposedAt, observationTime, finalSpeechAt, followupUntil, resumeUntil;
static NSString *followup, *heldGoal, *pendingStep;
static NSArray *heldActions;
static NSMutableArray *completedSteps;
static CGDirectDisplayID heldDisplay;
static void forgetResume(void) { heldActions=nil; heldGoal=nil; resumeUntil=0; }
static NSData *baseline, *candidate;
static CGDirectDisplayID turnDisplay;
static pid_t observedPID;
static id observedWindow, observedField;
static double feedbackDeadline, settleAt, feedbackWake, nextSample;
static BOOL candidateSubtle;
static NSUInteger feedbackTimer;
static void endFeedback(void) {
    panel.screen.frameChanged = nil;
    candidate = nil;
    feedbackWake = 0;
    ++feedbackTimer;
}
static double uptime(void) { return NSProcessInfo.processInfo.systemUptime; }

static double finalAt, capturedAt, sentAt;
static void timing(const char *name, double start) {
    if (start && [NSProcessInfo.processInfo.environment[@"AIRSTEP_TIMINGS"] isEqual:@"1"])
        fprintf(stderr,"computer_use %s_ms=%.2f\n",name,1000*(uptime()-start));
}

#import "stream.h"
#import "feedback.h"
static void invalidateTurn(void) {
    endFeedback();
    endMedia();
    forgetResume();
    revising=resumeRequest=dispatchPending=NO;
    speechAt=proposedAt=finalSpeechAt=sentAt=finalAt=0;
    pendingStep=followup=nil;
    completedSteps=nil;
    ++decisionSerial;
    ++turnID;
    revision++;
    spoken = submitted = nil;
    speculative = speechFinal = earlySent = waitForFinal = feedbackReady = NO;
    working = NO;
    panel.trash = nil;
    baseline = candidate = nil;
    observedWindow = observedField = nil;
    clearTyped();
    forgetTarget();
    disarm();
}

static void abortTurn(NSString *reason) {
    panel.handled = YES;
    invalidateTurn();
    panel.send(AbortTask,NULL);
    [panel caption:reason];
}

static BOOL sameTarget(void) {
#ifdef AIR_E2E_TEST
    return working;
#else
    AirScreen *s = panel.screen;
    if (!working || !s.active || !s.frame || !s.last || !baseline || s.display!=turnDisplay ||
        !NSPointInRect(NSEvent.mouseLocation,s.bounds) || IsSecureEventInputEnabled() ||
        uptime()-s.time>1.5 || different(baseline,s.last) ||
        NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=observedPID) return NO;
    if (s.newest<observedStamp || uptime()-capturedAt>25) return NO;
    if (observedWindow && ![observedWindow isEqual:CFBridgingRelease(focusedWindow(observedPID))]) return NO;
    if (observedField && ![observedField isEqual:focusedField(observedPID)]) return NO;
    return YES;
#endif
}

static void observeFrame(NSString *goal) {
    if (!working) return;
    AirScreen *screen = panel.screen;
    if (!screen.frame || !screen.last || screen.display!=turnDisplay || uptime()-screen.time>1.5 ||
        IsSecureEventInputEnabled()) { abortTurn(@"未获取到新画面，已取消。"); return; }
    capturedAt = uptime();
    observedStamp = screen.newest;
    latestAuthority = observedStamp;
    NSUInteger serial=++decisionSerial;
    NSUInteger utterance=revision;
    uint64_t frame=observedStamp;
    double captureTime=[AVAudioTime secondsForHostTime:frame];
    observationTime = frame ? captureTime : screen.time;
    NSArray *resumeSteps=resumeRequest ? completedSteps.copy : nil;
    resumeRequest=revising=NO;
    if (goal.length) finalAt = capturedAt;
    else timing("dispatch_to_stable_frame",actionAt);
    baseline = screen.last;
    observedPID = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
    observedWindow = observedField = nil;
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
    if (AXIsProcessTrusted()) {
        observedWindow = CFBridgingRelease(focusedWindow(observedPID));
        observedField = focusedField(observedPID);
        if ([axValue(observedField,kAXSubroleAttribute) isEqual:@"AXSecureTextField"]) {
            abortTurn(@"密码输入中，已取消。"); return;
        }
    }
#endif
    observedPatch=[NSProcessInfo.processInfo.environment[@"AIRSTEP_TIMINGS"] isEqual:@"1"] ?
        patchForField(observedField,turnDisplay) : CGRectZero;
    NSString *focus = @"unknown";
#ifdef AIR_E2E_TEST
    if (!goal.length && (simulatedKind==6 || simulatedKind==5)) focus = @"address";
#else
    if (addressBar(observedField,observedWindow)) focus = @"address";
    else if (observedField && [@[@"AXTextField",@"AXTextArea"] containsObject:axValue(observedField,kAXRoleAttribute)]) focus = @"text";
#endif
    BOOL partial = goal.length && !speechFinal;
    NSString *extension = nil;
    if (goal.length) {
        submitted = goal;
        speculative = partial;
        waitForFinal = NO;
    } else if (earlySent) {
        extension = spoken;
        earlySent = NO;
        speculative = NO;
    }
    BOOL smallJPEG = [panel.mode containsString:@"Qwen Realtime"];
    id snapshot = screen.frame;
    NSUInteger token = turnID;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        @autoreleasepool {
            NSBitmapImageRep *image = [[NSBitmapImageRep alloc] initWithCGImage:(__bridge CGImageRef)snapshot];
            NSData *jpg = [image representationUsingType:NSBitmapImageFileTypeJPEG
                properties:@{NSImageCompressionFactor:@0.68}];
            if (smallJPEG) {
                for (NSNumber *quality in @[@.50,@.36,@.24,@.12]) {
                    if (jpg.length<=196608) break;
                    jpg = [image representationUsingType:NSBitmapImageFileTypeJPEG
                        properties:@{NSImageCompressionFactor:quality}];
                }
            }
            NSString *packet = nil;
            if (jpg && jpg.length<=(smallJPEG ? 196608 : 1500000)) {
                NSMutableDictionary *data = [@{@"goal":goal, @"partial":@(partial),
                    @"frame":@(frame), @"captureTime":@(captureTime), @"task":@(token), @"revision":@(utterance),
                    @"decision":@(serial), @"focus":focus, @"jpeg":[jpg base64EncodedStringWithOptions:0]} mutableCopy];
                if (resumeSteps) data[@"resumeSteps"]=resumeSteps;
                if (extension) data[@"finalGoal"] = extension;
                NSData *json = [NSJSONSerialization dataWithJSONObject:data options:NSJSONWritingWithoutEscapingSlashes error:nil];
                packet = [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                if (token!=turnID || serial!=decisionSerial || !working) return;
                if (!packet || !sameTarget()) { abortTurn(@"画面已变或无法编码，请重试。"); return; }
                timing("observation_to_request",capturedAt);
                if (streaming) lastVideo=baseline;
                sentAt = uptime();
                panel.send(Ask,packet.UTF8String);
            });
        }
    });
}

static void checkFeedback(void) {
    AirScreen *screen = panel.screen;
    if (!working || !screen.frameChanged) return;
    double now = uptime();
    if (now>=feedbackDeadline || !screen.active || screen.display!=turnDisplay) {
        abortTurn(@"未观察到稳定的新画面，无法验证。");
        return;
    }
    // Start measuring stability on frame arrival, including during the
    // grace period for small changes. No action can use a pre-input frame.
    double wake = feedbackDeadline;
    if (screen.newest>afterStamp && screen.frame && screen.last && ![screen.last isEqual:baseline]) {
        BOOL subtle = !different(baseline,screen.last);
        if (!candidate || subtle!=candidateSubtle || different(candidate,screen.last) ||
            (subtle && ![candidate isEqual:screen.last])) {
            if (!candidate) timing("dispatch_to_first_change",actionAt);
            candidate = screen.last;
            candidateSubtle = subtle;
            settleAt = now+.040;
        }
        double ready = subtle ? MAX(settleAt,actionAt+.120) : settleAt;
        if (now>=ready) {
            endFeedback();
            shadowFeedback(screen.last);
            if (earlySent && !speechFinal) {
                feedbackReady = YES;
                [panel caption:@"正在听后半句…"];
            } else observeFrame(@"");
            return;
        }
        wake = MIN(wake,ready);
    } else candidate = nil;
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
    if (!screen.stream && !screen.busy && now>=nextSample) {
        nextSample=now+.032;
        [screen sample];
    }
    // Retain a watchdog for idle streams, capture errors and display changes.
    wake = MIN(wake,now+(screen.stream ? .100 : .032));
#endif
    if (feedbackWake && feedbackWake<=wake) return;
    feedbackWake = wake;
    NSUInteger token = ++feedbackTimer;
    double delay = MAX(.001,wake-uptime());
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)(delay*NSEC_PER_SEC)),dispatch_get_main_queue(),^{
        if (token!=feedbackTimer) return;
        feedbackWake=0;
        checkFeedback();
    });
}
static void didInput(BOOL sent) {
    if (!working) return;
    if (!sent) { abortTurn(@"没有执行 · 请检查辅助功能、输入监控、目标和焦点。"); return; }
    dispatchPending=NO;
    if (pendingStep) {
        if (!completedSteps.count) {
            if (speechAt && actionAt>=speechAt) streamMetric("speech_to_first_action_ms",1000*(actionAt-speechAt));
            if (finalAt && actionAt>=finalAt) streamMetric("first_action_dispatch_ms",1000*(actionAt-finalAt));
            if (finalSpeechAt && actionAt>=finalSpeechAt) streamMetric("final_transcript_to_dispatch_ms",1000*(actionAt-finalSpeechAt));
        }
        [completedSteps addObject:pendingStep];
        pendingStep=nil;
    }
    timing("execution",actionAt);
    streamMetric("wait_to_inject_ms",1000*MAX(0,actionAt-proposedAt));
    streamMetric("frame_age_at_dispatch_ms",1000*MAX(0,actionAt-observationTime));
    if (airOutline.visible) {
        NSUInteger token = lookupID;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,280*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
            if (token==lookupID) { forgetTarget(); [panel place]; }
        });
    }
    [panel caption:@"正在核对画面…"];
    feedbackDeadline = uptime()+4;
    nextSample=0;
    panel.screen.frameChanged = ^{ checkFeedback(); };
    checkFeedback();
}

static void launched(void *context, bool sent) {
    NSUInteger token = (NSUInteger)context;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (token==turnID) didInput(sent);
    });
}

void air_perform(const char *step) {
    timing("request_to_action",sentAt);
    NSString *line = [NSString stringWithUTF8String:step];
    if (working && speculative && ([line isEqual:@"wait -"] || ![spoken isEqual:submitted])) {
        // Discard a late proposal. Never apply it to an edited utterance.
        waitForFinal = YES;
        if (speechFinal) observeFrame(spoken);
        else [panel caption:@"正在听…"];
        return;
    }
    NSRange split = [line rangeOfString:@" "];
    if (!working || !panel.voice.active || !sameTarget() || split.location==NSNotFound) {
        abortTurn(@"目标窗口或画面已变化，未执行。"); return;
    }
    pendingStep=line;
    proposedAt=uptime();
    NSString *action = [line substringToIndex:split.location];
    NSString *value = [line substringFromIndex:split.location+1];
    if (speculative) {
        if (![@[@"open",@"location",@"scroll"] containsObject:action]) {
            abortTurn(@"等待完整指令。"); return;
        }
        earlySent = YES;
        dispatchPending=![action isEqual:@"open"];
        timing("partial_to_dispatch",finalAt);
    }
    if (![action isEqual:@"enter"]) clearTyped();
    actionAt = uptime();
    afterStamp = mach_absolute_time();
    if ([action isEqual:@"trash"]) {
        panel.trash = currentTrashTarget();
        if (!panel.trash) { abortTurn(@"请在访达选中个人目录中一个可核对的普通文件。"); return; }
        panel.trashExpiry = uptime()+15;
        [panel caption:[NSString stringWithFormat:@"移到废纸篓？\n%@\n%@",panel.trash.url.path.stringByAbbreviatingWithTildeInPath,approvalKeys()]];
        return;
    }
    if ([action isEqual:@"open"] && value.length==1 && [@"012345678" containsString:value]) {
        air_open(value.intValue,NULL,(void *)turnID,launched); return;
    }
    if ([action isEqual:@"url"] && [value hasPrefix:@"https://"]) {
        air_open(9,value.UTF8String,(void *)turnID,launched); return;
    }
    if ([action isEqual:@"find"]) {
        invalidateTurn();
        panel.send(AbortTask,NULL);
        [panel.screen find:value];
        return;
    }
    if ([action isEqual:@"click"] && permittedTitle(value)) {
        [panel locate:value];
        return;
    }
    if ([action isEqual:@"location"] && !value.length) { air_input(6,0); return; }
    if ([action isEqual:@"enter"] && !value.length) { air_input(7,0); return; }
    if ([action isEqual:@"type"] && value.length && value.length<=512) {
        if (observedField) {
            CGRect rect = buttonFrame(buttonFields((__bridge AXUIElementRef)observedField));
            if (!CGRectIsEmpty(rect)) {
                AirMatch *mark = AirMatch.new;
                mark.rect = rect;
                lookupID++;
                pointTo(mark);
                [panel place];
            }
        }
        inputField = observedField;
        insertText = value;
        air_input(5,0); return;
    }
    if ([action isEqual:@"scroll"] && value.intValue && abs(value.intValue)<=5) {
        air_input(1,value.intValue); return;
    }
    NSDictionary *keys = @{@"tab":@48,@"page_down":@121,@"page_up":@116,@"left":@123,@"right":@124,@"up":@126,@"down":@125};
    if ([action isEqual:@"key"] && keys[value]) { air_input(2,[keys[value] intValue]); return; }
    abortTurn(@"不支持或无法核对的动作，已取消。");
}
