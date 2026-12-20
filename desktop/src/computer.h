// All task decisions come from the visual model. The client owns permission,
// observation freshness, interruption, target identity and the delete gate.
static NSUInteger turnID, sceneRefreshes, observedScene;
static BOOL working, speculative, speechFinal, earlySent, waitForFinal, feedbackReady;
static NSString *spoken, *submitted;
static NSUInteger revision, decisionSerial;
static uint64_t observedStamp, heldStamp;
static BOOL revising, resumeRequest, dispatchPending;
static double speechAt, proposedAt, observationTime, finalSpeechAt, followupUntil, resumeUntil;
static NSString *followup, *heldGoal, *pendingStep;
static BOOL waitingForFrame;
static uint64_t followupStamp;
static pid_t followupPID;
static NSUInteger followupScene;
static NSArray *heldActions;
static NSMutableArray *completedSteps;
static CGDirectDisplayID heldDisplay;
static void forgetResume(void) { heldActions=nil; heldGoal=nil; resumeUntil=0; }
static NSData *baseline, *candidate;
static CGDirectDisplayID turnDisplay;
static pid_t observedPID;
static id observedWindow, observedField;
static double feedbackDeadline, settleAt, feedbackWake, nextSample;
static double feedbackGrace;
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
    waitingForFrame=NO;
    completedSteps=nil;
    ++decisionSerial;
    ++turnID;
    revision++;
    spoken = submitted = nil;
    speculative = speechFinal = earlySent = waitForFinal = feedbackReady = NO;
    working = NO;
    sceneRefreshes=0;
    switching=nil;
    scrollAnchorValid=NO;
    panel.trash = nil;
    if (panel.guard.visible) panel.message.stringValue=@"";
    [panel.guard orderOut:nil];
    panel.guard.contentView.toolTip=nil;
    [panel.guard.contentView setAccessibilityLabel:nil];
    panel.heard=nil;
    if (panel.discard) {
        panel.screen.frame=panel.screen.last=panel.screen.before=nil;
        panel.screen.newest=mach_absolute_time();
    }
    baseline = candidate = nil;
    observedWindow = observedField = observedEdit = nil;
    clearTyped();
    clearReceipt(); inputFailure=nil;
    forgetTarget();
    disarm();
}

// A new Space and a completed turn both discard the previous frame.
// Never replay speech if the foreground app, Space or display changes again.
static void waitForFreshFrame(NSString *goal,double deadline) {
    followup=goal;
    waitingForFrame=YES;
    followupStamp=mach_absolute_time();
    followupPID=NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
    followupScene=panel.screen.scene;
    followupUntil=deadline;
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
    [panel.screen sample];
#endif
}
static void checkFollowup(void) {
    if (!waitingForFrame) return;
    AirScreen *s=panel.screen;
    if (!panel.idle || panel.locked || !panel.voice.active || !s.active ||
        uptime()>=followupUntil || working || IsSecureEventInputEnabled() ||
        followupPID!=NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier ||
        s.display!=turnDisplay || s.scene!=followupScene) {
        followup=nil;
        waitingForFrame=NO;
        AIR_STAGE("followup-expired");
        [panel caption:@"未获得同一目标的新画面，已取消。"];
        return;
    }
    if (!s.frame || !s.last || s.newest<=followupStamp || ![s scopeCurrent]) return;
    NSString *goal=followup;
    followup=nil;
    waitingForFrame=NO;
    lead=nil;
    panel.handled=NO;
    AIR_STAGE("followup-ready");
    [panel recognize:goal stage:Final];
}

static void abortTurn(NSString *reason) {
    AIR_STAGE("turn-cancelled");
    panel.handled = YES;
    invalidateTurn();
    panel.send(AbortTask,NULL);
    [panel caption:reason];
}

static BOOL sameContext(void) {
#ifdef AIR_E2E_TEST
    return working;
#else
    AirScreen *s = panel.screen;
    if (![s scopeCurrent] || !working || !s.active || !s.frame || !s.last || !baseline || s.display!=turnDisplay ||
        IsSecureEventInputEnabled() ||
        uptime()-s.time>1.5 ||
        NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier!=observedPID) return NO;
    if (s.scene!=observedScene || s.newest<observedStamp || uptime()-capturedAt>25) return NO;
    if (observedWindow && ![observedWindow isEqual:CFBridgingRelease(focusedWindow(observedPID))]) return NO;
    if (observedField && ![observedField isEqual:focusedField(observedPID)]) return NO;
    return YES;
#endif
}

// A hover highlight or a background animation does not redirect an
// existing field. The driver still compares field, selection and value
// immediately before writing, and rechecks the exact query before Return.
static BOOL stillBound(NSString *step) {
    // Launch Services resolves the validated destination without using any
    // pixels. Keep sameContext(), but don't replan these steps on animation.
    if ([step hasPrefix:@"switch "] || [step hasPrefix:@"open "] || [step hasPrefix:@"url "]) return YES;
    if (!observedWindow) return NO;
    if ([step hasPrefix:@"focus "]) {
        NSArray<NSString *> *xy=[[step substringFromIndex:6] componentsSeparatedByString:@","];
        if (xy.count!=2) return NO;
        CGRect field=CGRectMake((xy[0].doubleValue+.5)*192/1000.-8,(xy[1].doubleValue+.5)*108/1000.-4,16,8);
        return !patchChanged(baseline,panel.screen.last,field);
    }
    if ([step hasPrefix:@"type "]) return observedEdit!=nil;
    if ([step isEqual:@"enter "]) return typedQuery.length && [typedField isEqual:observedField] &&
        [typedWindow isEqual:observedWindow];
    return [step isEqual:@"location "] && frontBrowser();
}
static BOOL sameTarget(void) {
    return sameContext() && (!different(baseline,panel.screen.last) || stillBound(pendingStep));
}

static void observeFrame(NSString *goal) {
    if (!working) return;
    AirScreen *screen = panel.screen;
    if (![screen scopeCurrent] || !screen.frame || !screen.last || screen.display!=turnDisplay || uptime()-screen.time>1.5 ||
        IsSecureEventInputEnabled()) { abortTurn(@"未获取到新画面，已取消。"); return; }
    capturedAt = uptime();
    observedStamp = screen.newest;
    observedScene = screen.scene;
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
    observedWindow = observedField = observedEdit = nil;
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
    if (!goal.length && [completedSteps.firstObject hasPrefix:@"focus "]) focus=@"text";
    else if (!goal.length && (simulatedKind==6 || simulatedKind==5)) focus = @"address";
    else if ((!goal.length || resumeSteps.count) && simulatedOpenCount && simulatedPlace==7) focus=@"browser";
#else
    observedEdit=inspectEdit(observedField,observedWindow);
    if (inputVerified && (![receiptWindow isEqual:observedWindow] ||
        ![receiptField isEqual:observedEdit.field] ||
        (receiptValue && ![receiptValue isEqual:observedEdit.before]))) {
        abortTurn(@"核对画面前输入目标或内容已变化，已停止。"); return;
    }
    if (observedEdit) focus=observedEdit.address ? @"address" : @"text";
    else if (frontBrowser()) focus=@"browser";
#endif
    if ([focus isEqual:@"address"]) { AIR_STAGE("focus-address"); }
    else if ([focus isEqual:@"browser"]) { AIR_STAGE("focus-browser"); }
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
    BOOL verifiedInput=inputVerified; clearReceipt();
    BOOL smallJPEG = [panel.mode containsString:@"Qwen Realtime"];
    id snapshot = screen.frame;
    NSUInteger scope=screen.generation, scene=screen.scene;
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
                if (verifiedInput) data[@"inputVerified"]=@YES;
                if (resumeSteps) data[@"resumeSteps"]=resumeSteps;
                if (extension) data[@"finalGoal"] = extension;
                NSData *json = [NSJSONSerialization dataWithJSONObject:data options:NSJSONWritingWithoutEscapingSlashes error:nil];
                packet = [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                if (token!=turnID || serial!=decisionSerial || !working) return;
                if (!packet || scope!=panel.screen.generation || scene!=panel.screen.scene || !sameContext()) { abortTurn(@"窗口、焦点已变或画面不可用，请重试。"); return; }
                timing("observation_to_request",capturedAt);
                if (streaming) lastVideo=baseline;
                sentAt = uptime();
                if (goal.length) { AIR_STAGE("decision-request"); }
                else { AIR_STAGE("verification-request"); }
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
        AIR_STAGE("feedback-timeout");
        abortTurn(switching ? @"应用未切换到当前显示器，已停止。" : @"未收到可用于核对的新画面。");
        return;
    }
    // A stream can change on every frame. Start one short observation
    // window and keep its latest frame, never postpone for every animation.
    double wake = feedbackDeadline;
    if (screen.newest>afterStamp && screen.frame && screen.last && (inputVerified || switching || ![screen.last isEqual:baseline])) {
        BOOL subtle = !different(baseline,screen.last);
        if (!candidate) {
            timing("dispatch_to_first_change",actionAt);
            settleAt = inputVerified ? now : MAX(now+.040,actionAt+feedbackGrace);
        }
        candidate = screen.last;
        double ready = subtle && !inputVerified ? MAX(settleAt,actionAt+.120) : settleAt;
        if (now>=ready && switching && !switchVisible(switching,turnDisplay)) {
            ready=now+.060;
        }
        if (now>=ready) {
            switching=nil;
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
    // A static screen may not deliver a stream update after a focus change.
    if ((!screen.stream || inputVerified) && !screen.busy && now>=nextSample) {
        nextSample=now+(screen.stream ? .100 : .032);
        [screen sampleAfterInput:inputVerified];
    }
    // Retain a watchdog for idle streams, capture errors and display changes.
    wake = MIN(wake,now+(screen.stream && !inputVerified ? .100 : .032));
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
    if (!sent) {
        AIR_STAGE("dispatch-failed");
        if (!AXIsProcessTrusted()) {
            AIR_STAGE("accessibility-required");
            panel.liveError=@"输入暂停 · 请允许辅助功能";
        } else if (!CGPreflightListenEventAccess()) {
            AIR_STAGE("listen-required");
            panel.liveError=@"输入暂停 · 请允许输入监控";
        } else if (!CGPreflightPostEventAccess()) {
            AIR_STAGE("post-required");
            panel.liveError=@"输入暂停 · 请核对事件发送权限";
        }
        if (!panel.liveError && inputFailure.length) panel.liveError=inputFailure;
        abortTurn(panel.liveError ?: @"未执行 · 无法核对窗口、焦点或输入内容。");
        return;
    }
    AIR_STAGE("dispatch-accepted");
    dispatchPending=NO;
    feedbackGrace=0;
    if (liveMode(panel.mode))
        feedbackGrace = [pendingStep isEqual:@"enter "] ? .65 :
            [pendingStep isEqual:@"open 7"] ? .25 : [pendingStep hasPrefix:@"type "] ? .25 : 0;
    if (switching) feedbackGrace=.45;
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
    nextSample=inputVerified && panel.screen.stream ? uptime()+.025 : 0;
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
    AIR_STAGE("proposal");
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
    if (!working || !panel.voice.active || !sameContext() || split.location==NSNotFound) {
        AIR_STAGE("target-changed");
        abortTurn(@"目标窗口、焦点已改变或画面过期，未执行。"); return;
    }
    if (different(baseline,panel.screen.last) && !stillBound(line)) {
        // Discard the unsent proposal. Re-evaluate the new image in the
        // same window with only the steps that actually completed.
        if (!speechFinal || !spoken.length || sceneRefreshes>=2 || completedSteps.count>=6 ||
            [line isEqual:@"trash "]) {
            abortTurn(@"目标画面持续变化，未执行。"); return;
        }
        sceneRefreshes++;
        AIR_STAGE("refresh-unsent");
        panel.send(Revise,NULL);
        pendingStep=nil;
        resumeRequest=completedSteps.count>0;
        [panel caption:@"画面已更新，正在重新定位…"];
        observeFrame(spoken);
        return;
    }
    pendingStep=line;
    proposedAt=uptime();
    NSString *action = [line substringToIndex:split.location];
    NSString *value = [line substringFromIndex:split.location+1];
    if ([action isEqual:@"open"]) { AIR_STAGE("proposed-open"); }
    else if ([action isEqual:@"location"]) { AIR_STAGE("proposed-location"); }
    else if ([action isEqual:@"type"]) { AIR_STAGE("proposed-type"); }
    else if ([action isEqual:@"enter"]) { AIR_STAGE("proposed-enter"); }
    if (speculative) {
        if (![@[@"open",@"location",@"scroll"] containsObject:action]) {
            abortTurn(@"等待完整指令。"); return;
        }
        earlySent = YES;
        dispatchPending=![action isEqual:@"open"];
        timing("partial_to_dispatch",finalAt);
    }
    if (panel.guide && ![action isEqual:@"click"] && ![action isEqual:@"find"]) {
        NSArray *places=@[@"个人目录",@"桌面",@"文稿",@"下载",@"图片",@"音乐",@"影片",@"默认浏览器",@"应用程序"];
        NSString *hint=@{@"open":@"打开目标位置",@"url":@"打开所说的网址",@"location":@"聚焦浏览器地址栏",
            @"switch":@"切换到指定应用",@"focus":@"聚焦目标输入框",@"type":@"在当前输入框键入指定内容",@"enter":@"核对地址栏后按回车",@"trash":@"核对访达中的选中文件",
            @"scroll":value.intValue<0?@"向下滚动":@"向上滚动",@"key":[@"按键 " stringByAppendingString:value]}[action];
        if ([action isEqual:@"open"] && value.integerValue>=0 && value.integerValue<(NSInteger)places.count)
            hint=[@"打开" stringByAppendingString:places[value.integerValue]];
        abortTurn([@"引导 · " stringByAppendingString:hint ?: @"请核对下一步"]);
        return;
    }
    if (![action isEqual:@"enter"]) clearTyped();
    actionAt = uptime();
    afterStamp = mach_absolute_time();
    if ([action isEqual:@"trash"]) {
        panel.trash = currentTrashTarget();
        if (!panel.trash) { abortTurn(@"请在访达选中个人目录中一个可核对的普通文件。"); return; }
        panel.trashExpiry = uptime()+(panel.shortGuard?3:15);
        [panel caption:[NSString stringWithFormat:@"移到废纸篓？\n%@\n%@",panel.trash.url.path.stringByAbbreviatingWithTildeInPath,approvalKeys()]];
        return;
    }
    if ([action isEqual:@"switch"]) {
#if defined(AIR_E2E_TEST) || defined(AIR_VIEW_TEST)
        didInput(YES);
#else
        if (!value.length || [spoken rangeOfString:value options:NSCaseInsensitiveSearch].location==NSNotFound) {
            abortTurn(@"请明确说出要切换到的应用名称。"); return;
        }
        switching=runningTarget(value);
        if (!switching || !sameContext() || !activateTarget(switching)) {
            abortTurn(@"未找到唯一可切换的运行中应用。"); return;
        }
        [panel.screen sceneChanged];
        didInput(YES);
#endif
        return;
    }
    if ([action isEqual:@"open"] && value.length==1 && [@"012345678" containsString:value]) {
        air_open(value.intValue,NULL,(void *)turnID,launched); return;
    }
    if ([action isEqual:@"url"] && [value hasPrefix:@"https://"]) {
        air_open(9,value.UTF8String,(void *)turnID,launched); return;
    }
    if ([action isEqual:@"find"]) {
        BOOL discard=panel.discard;
        panel.discard=NO;
        invalidateTurn();
        panel.discard=discard;
        panel.send(AbortTask,NULL);
        [panel.screen find:value];
        if (discard) panel.screen.frame=nil;
        return;
    }
    if ([action isEqual:@"click"] && permittedTitle(value)) {
        [panel locate:value];
        return;
    }
    if ([action isEqual:@"focus"]) {
        NSArray<NSString *> *xy=[value componentsSeparatedByString:@","];
        if (xy.count!=2 || [value rangeOfString:@"^[0-9]{1,3},[0-9]{1,3}$"
            options:NSRegularExpressionSearch].location==NSNotFound) {
            abortTurn(@"输入目标坐标无效。"); return;
        }
#ifndef AIR_E2E_TEST
        if (!observedWindow || !AXIsProcessTrusted()) {
            abortTurn(@"无法定位文本框，请核对辅助功能和窗口。"); return;
        }
        CGRect bounds=CGDisplayBounds(turnDisplay);
        CGPoint point=inputPoint(bounds,xy[0].integerValue,xy[1].integerValue);
        wantedField=CGRectContainsPoint(bounds,point) ? fieldAtPoint(point,observedWindow) : nil;
        if (!wantedField) { abortTurn(@"目标不是可用的文本框，未点击。"); return; }
#endif
        air_input(8,0); return;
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
