// Opt-in AppKit integration test. Uses the actual Rust controller and Session.
// Never presses F8, confirms real input, opens a browser or requests permissions.
NSCAssert(panel.badge.visible && panel.item.button.image, @"expected icon-only startup");
// Render only the app's own views for local design checks. No desktop capture.
void (^sampleView)(NSView *, NSString *) = ^(NSView *view, NSString *name) {
    NSString *folder = NSProcessInfo.processInfo.environment[@"AIRSTEP_VIEW_CHECK"];
    if (!folder) return;
    NSBitmapImageRep *image = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:image];
    if (view == panel.message || view==preferences.window.contentView) {
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:image];
        [NSColor.textBackgroundColor setFill];
        NSRectFillUsingOperation(NSMakeRect(0,0,image.pixelsWide,image.pixelsHigh),NSCompositingOperationDestinationOver);
        [NSGraphicsContext restoreGraphicsState];
    }
    NSData *png = [image representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    [png writeToFile:[folder stringByAppendingPathComponent:name] atomically:YES];
};
__block int stage = 0, ticks = 0, trials = 0;
__block double started = 0;
[NSTimer scheduledTimerWithTimeInterval:0.005 repeats:YES block:^(NSTimer *test) {
    if (++ticks > 7500 || (stage>1 && stage<6 && !working && !(stage==2 && trials<2 && uptime()-started<.4))) { fprintf(stderr,"failed stage %d: %s\n",stage,panel.message.stringValue.UTF8String); exit(1); }
    if (stage==20 && preferences.window.visible) {
        NSCAssert(NSEqualSizes(preferences.body.bounds.size, NSMakeSize(888,666)),@"full form");
        [preferences.routes.lastObject performClick:nil];
        NSCAssert([preferences.service isEqual:@"codex"],@"external service");
        [preferences.routes.firstObject performClick:nil];
        NSCAssert(preferences.local && preferences.unlinked,@"local service");
        [preferences.provider selectItemAtIndex:2];
        [preferences select:nil];
        NSCAssert(preferences.audio.enabled && !preferences.only.hidden, @"live audio requires separate grant");
        NSCAssert([preferences.apiKey isKindOfClass:NSSecureTextField.class] &&
                  !preferences.apiKey.hidden && !preferences.apiKey.stringValue.length, @"masked entry");
        sampleView(preferences.body,@"realtime.png");
        [preferences.provider selectItemAtIndex:1];
        [preferences select:nil];
        NSCAssert(!preferences.audio.enabled && !preferences.audio.state,@"no Codex raw audio");
        [preferences.save performClick:nil];
        stage=21;
        return;
    }
    if (stage==21 && preferences.save.enabled) {
        NSCAssert([preferences.status.stringValue containsString:@"确认"],@"missing sharing gate");
        sampleView(preferences.body,@"codex.png");
        [preferences.provider selectItemAtIndex:0];
        [preferences select:nil];
        preferences.model.stringValue = @"fixture";
        preferences.port.stringValue = @"19999";
        [preferences.save performClick:nil];
        stage=22;
        return;
    }
    if (stage==22 && !preferences.window.visible) {
        NSCAssert(!panel.voice.active && [panel.mode hasPrefix:@"Computer Use"],@"must remain paused");
        panel.send(Full,NULL);
        stage=23;
        return;
    }
    if (stage==23 && preferences.window.visible) {
        NSCAssert([preferences.model.stringValue isEqual:@"fixture"] &&
            [preferences.port.stringValue isEqual:@"19999"],@"saved values");
        [preferences.window makeFirstResponder:nil];
        NSCAssert(preferences.detach.enabled && preferences.images.state && preferences.consent.state,@"local gates");
        preferences.port.stringValue=@"65536";
        [preferences.probe performClick:nil];
        NSCAssert([preferences.diagnosis containsString:@"65535"] && !preferences.check,@"invalid port");
        [preferences.presets[0] performClick:nil];
        NSCAssert(preferences.port.integerValue==11434,@"Ollama port");
        preferences.model.stringValue=@"qwen2.5-vl:7b";
        [preferences update:nil];
        sampleView(preferences.body,@"local.png");
        [preferences.theme performClick:nil];
        sampleView(preferences.body,@"ceramic.png");
        [preferences.theme performClick:nil];
        for (int i=1;i<=3;i++) {
            [preferences.tabs[i] performClick:nil];
            NSCAssert(preferences.page==i && preferences.provider.hidden,@"secondary page");
            sampleView(preferences.body,@[@"",@"safety.png",@"permissions.png",@"keys.png"][i]);
        }
        [preferences.tabs[0] performClick:nil];
        [preferences.images performClick:nil];
        NSCAssert(!preferences.images.state && !preferences.ready,@"consent lock");
        [preferences.images performClick:nil];
        NSCAssert(preferences.images.state && preferences.ready,@"full display consent");
        NSCAssert(![preferences respondsToSelector:NSSelectorFromString(@"scope")],@"no scope selector");
        NSCAssert(![panel respondsToSelector:NSSelectorFromString(@"showSpaces:")] &&
                  ![panel respondsToSelector:NSSelectorFromString(@"selectSpace:")],@"no fullscreen picker");
        puts("PASS AppKit tabs, themes, local preset and privacy switches");
        [preferences.provider selectItemAtIndex:3];
        [preferences select:nil];
        preferences.model.stringValue=@"fixture-vision";
        preferences.apiKey.stringValue=@"dummy-offline-test";
        preferences.consent.state=preferences.images.state=NSControlStateValueOn;
        [preferences.save performClick:nil];
        NSCAssert(!preferences.apiKey.stringValue.length,@"clear secure field on submit");
        stage=24;
        return;
    }
    if (stage==24 && !preferences.window.visible) {
        NSCAssert([panel.mode containsString:@"外部"],@"cloud model after simulated vault write");
        panel.send(Full,NULL);
        stage=25;
        return;
    }
    if (stage==25 && preferences.window.visible) {
        NSCAssert(!preferences.apiKey.stringValue.length && preferences.consent.state && preferences.images.state,@"restore switches without exposing key");
        preferences.consent.state=preferences.images.state=NSControlStateValueOn;
        [preferences.save performClick:nil];
        stage=26;
        return;
    }
    if (stage==26 && !preferences.window.visible) {
        puts("PASS secure AppKit field, simulated vault write, blank reuse, restored consent without key echo");
        panel.send(Full,NULL);
        stage=27;
        return;
    }
    if (stage==27 && preferences.window.visible) {
        [preferences.provider selectItemAtIndex:2];
        [preferences select:nil];
        preferences.consent.state=preferences.images.state=preferences.only.state=NSControlStateValueOn;
        [preferences.save performClick:nil];
        stage=28;
        return;
    }
    if (stage==28 && preferences.save.enabled) {
        NSCAssert([preferences.status.stringValue containsString:@"原始语音"],@"must explicitly consent to audio");
        preferences.audio.state=NSControlStateValueOn;
        [preferences.save performClick:nil];
        stage=29;
        return;
    }
    if (stage==29 && !preferences.window.visible) {
        NSCAssert(decisionPicturesOnly && [panel.mode containsString:@"Realtime"] && !panel.voice.active,
                  @"shared OpenAI vault entry and decision pictures only");
        puts("PASS Realtime shares OpenAI key in simulated vault, separate consent, optional stream disabled");
        panel.send(Full,NULL);
        stage=60;
        return;
    }
    if (stage==60 && preferences.window.visible) {
        [preferences.provider selectItemAtIndex:[preferences.ids indexOfObject:@"openai-live"]];
        [preferences select:nil];
        NSCAssert(!preferences.model.enabled && [preferences.model.stringValue isEqual:@"gpt-live-1.2"] &&
            !preferences.audio.state && !preferences.consent.state && !preferences.images.state &&
            preferences.audio.enabled && !preferences.apiKey.hidden,@"GPT-Live requires fresh consent");
        sampleView(preferences.body,@"openai-live.png");
        [preferences.consent performClick:nil];
        [preferences.images performClick:nil];
        [preferences.audio performClick:nil];
        [preferences.save performClick:nil];
        stage=61;
        return;
    }
    if (stage==61 && !preferences.window.visible) {
        NSCAssert(liveMode(panel.mode) && [panel.mode containsString:@"GPT-Live"] &&
            !panel.voice.active && !panel.screen.active && panel.external,@"GPT-Live saves paused");
        puts("PASS GPT-Live 1.2, new consent, reused simulated OpenAI key and paused capture");
        panel.send(Full,NULL);
        stage=30;
        return;
    }
    if (stage>=30 && stage<42 && stage%2==0 && preferences.window.visible) {
        NSCAssert(preferences.images.state && preferences.consent.state && preferences.audio.state &&
                  preferences.only.state && !preferences.apiKey.stringValue.length,@"live gates restored on reopen");
        NSString *provider = @[@"gemini-live",@"gemini-duplex",@"qwen-live",@"doubao-live",@"minicpm-live",@"minicpm-video"][(stage-30)/2];
        [preferences.provider selectItemAtIndex:[preferences.ids indexOfObject:provider]];
        [preferences select:nil];
        NSCAssert(preferences.trigger.indexOfSelectedItem==1 && preferences.trigger.itemArray[1].enabled,
            @"direct speech must remain selected on external providers");
        NSCAssert(preferences.audio.enabled && !preferences.audio.state && !preferences.images.state &&
                  !preferences.consent.state && !preferences.apiKey.stringValue.length,@"fresh consent");
        NSCAssert(preferences.model.enabled==[provider isEqual:@"qwen-live"],@"fixed model");
        sampleView(preferences.body,[provider stringByAppendingString:@".png"]);
        if (stage==34) preferences.model.stringValue=@"ws-offline";
        if (stage>=38) {
            NSCAssert(preferences.apiKey.hidden && preferences.port.enabled,@"local only");
            preferences.port.stringValue=@"19998";
        } else if (stage!=32) preferences.apiKey.stringValue=@"dummy-live-test";
        [preferences.consent performClick:nil];
        [preferences.images performClick:nil];
        [preferences.audio performClick:nil];
        [preferences.save performClick:nil];
        stage++;
        return;
    }
    if (stage>=31 && stage<42 && stage%2==1 && !preferences.window.visible) {
        NSCAssert(liveMode(panel.mode) && !panel.voice.active && panel.external,@"paused until listening starts");
        printf("PASS native settings, simulated key storage, no recording: %s\n",panel.mode.UTF8String);
        if (stage==31 && NSProcessInfo.processInfo.environment[@"AIRSTEP_TEST_PROFILE_DIR"]) {
            [test invalidate];
            puts("PASS saved Gemini Live for isolated relaunch");
            [panel quit:nil];
            return;
        }
        stage++;
        panel.send(Full,NULL); return;
    }
    if (stage==42 && preferences.window.visible) {
        NSCAssert(preferences.detach.enabled,@"disconnect available");
        [preferences.detach performClick:nil];
        stage=43; return;
    }
    if (stage==43 && preferences.window.visible && preferences.unlinked && !preferences.busy) {
        NSCAssert(!preferences.images.enabled && !preferences.consent.state && !preferences.images.state &&
            !preferences.detach.enabled && !panel.voice.active,@"disconnect locks capture");
        sampleView(preferences.body,@"disconnected.png");
        NSString *port=NSProcessInfo.processInfo.environment[@"AIRSTEP_TEST_PROBE_PORT"];
        if (port) {
            preferences.port.stringValue=port;
            [preferences update:nil];
            [preferences.probe performClick:nil];
            stage=44; return;
        }
        stage=45;
    }
    if (stage==44 && !preferences.check) {
        NSCAssert([preferences.model.stringValue isEqual:@"fixture-local"] &&
            [preferences.diagnosis containsString:@"视觉能力待验证"],@"loopback probe");
        puts("PASS native connection check against synthetic loopback model list");
        stage=45;
    }
    if (stage==45) {
        puts("PASS disconnect clears provider and locks gates");
        [test invalidate];
        puts("PASS native settings: realtime, Codex sharing gate, local save and reopen");
        [panel quit:nil];
        return;
    }
    if (stage==50 && preferences.window.visible) {
        NSCAssert([preferences.service isEqual:@"gemini-live"] &&
            preferences.images.state && preferences.consent.state && preferences.audio.state &&
            preferences.only.state && !preferences.apiKey.stringValue.length && !panel.voice.active &&
            !panel.screen.active && preferences.detach.enabled,@"saved Gemini Live gates and paused capture on restart");
        sampleView(preferences.body,@"restored.png");
        [preferences.detach performClick:nil];
        stage=43;
        return;
    }
    if (!stage) {
        if (!panel.idle) return;
        panel.configured = YES;
        if (NSProcessInfo.processInfo.environment[@"AIRSTEP_TEST_REOPEN"]) {
            NSCAssert(panel.remembered && !panel.voice.active && !panel.screen.active,@"manual resume required");
            panel.send(Full,NULL); stage=50; return;
        }
        NSCAssert(panel.badge.ignoresMouseEvents && panel.bubble.ignoresMouseEvents, @"click through");
        for (int x=-1280; x<0; x+=31) {
            BOOL right;
            NSRect screen = NSMakeRect(-1280,0,1280,720);
            NSPoint pt = badgePosition(screen,NSMakeRect(x,2,1,1),300,&right);
            NSCAssert(NSContainsRect(screen,NSMakeRect(pt.x,pt.y,42,42)),@"badge must stay inside display");
            NSCAssert(right ? pt.x>x : pt.x+42<x,@"pointer must remain clear");
        }
        NSRect area = NSScreen.mainScreen.visibleFrame;
        NSRect rect = NSMakeRect(NSMidX(area)-200,NSMidY(area),80,32);
        AirMatch *example = AirMatch.new;
        example.rect = CGRectMake(rect.origin.x,NSMaxY(NSScreen.screens.firstObject.frame)-NSMaxY(rect),80,32);
        pointTo(example);
        [panel place];
        NSCAssert(panel.nearTarget && NSMaxX(rect)<NSMinX(panel.badge.frame),@"target following");
        forgetTarget();
        [panel place];
        NSCAssert(!panel.nearTarget,@"return to pointer");
        puts("PASS real AppKit target tracking, simulated left display edge and pointer clearance");
        working=YES;
        handoff.kind=5;
        CGEventRef movement=CGEventCreateMouseEvent(NULL,kCGEventMouseMoved,CGPointMake(30,72),kCGMouseButtonLeft);
        NSCAssert(movement,@"synthetic pointer event");
        CGEventSetIntegerValueField(movement,kCGEventSourceUnixProcessID,0);
        observe(NULL,kCGEventMouseMoved,movement,NULL);
        [panel handlePointerOrKey:NSEventTypeMouseMoved];
        NSCAssert(displayPinned() && working && !handoff.cancelled,@"motion must not interrupt pending input");
        CGEventType ignored[]={kCGEventScrollWheel,kCGEventLeftMouseDown,kCGEventLeftMouseDragged,
            kCGEventRightMouseDown,kCGEventOtherMouseUp,kCGEventFlagsChanged,kCGEventKeyUp};
        for (NSUInteger i=0;i<sizeof ignored/sizeof ignored[0];i++) observe(NULL,ignored[i],movement,NULL);
        [panel handlePointerOrKey:NSEventTypeLeftMouseDown];
        [panel handlePointerOrKey:NSEventTypeRightMouseDragged];
        [panel handlePointerOrKey:NSEventTypeScrollWheel];
        NSCAssert(working && !handoff.cancelled,@"mouse activity and key releases never cancel");
        CGEventRef key=CGEventCreateKeyboardEvent(NULL,kVK_ANSI_L,true);
        CGEventSetIntegerValueField(key,kCGEventSourceUnixProcessID,0);
        CGEventSetIntegerValueField(key,kCGEventSourceUserData,eventStamp());
        observe(NULL,kCGEventKeyDown,key,NULL);
        NSCAssert(!handoff.cancelled,@"our own tagged keyboard event");
        CFRelease(key);
        key=CGEventCreateKeyboardEvent(NULL,kVK_ANSI_L,true);
        CGEventSetIntegerValueField(key,kCGEventSourceUnixProcessID,0);
        observe(NULL,kCGEventKeyDown,key,NULL);
        NSCAssert(handoff.cancelled && [inputFailure containsString:@"键盘输入"],@"manual keyboard interruption");
        CFRelease(key);
        CFRelease(movement);
        invalidateTurn();
        NSCAssert(!displayPinned(),@"display follows pointer again after completion");
        puts("PASS synthetic motion, click, drag, wheel, modifiers and tagged key ignored, manual key interrupts");
        performShortcut(2,YES); performShortcut(2,YES); performShortcut(2,NO);
        NSCAssert(!panel.locked, @"holding stop must not lock");
        performShortcut(2,YES); performShortcut(2,NO);
        NSCAssert(panel.locked, @"double stop locks");
        panel.send(Unlock,NULL);
        panel.voice.active = YES;
        panel.voice.request = [SFSpeechAudioBufferRecognitionRequest new];
        NSUInteger turn = panel.voice.serial;
        [panel.voice transcript:@"打开浏览器" final:NO token:turn];
        NSCAssert(!simulatedOpenCount && !working, @"no partial submission");
        [panel.voice transcript:@"停止" final:NO token:turn];
        [panel.voice transcript:@"打开浏览器" final:YES token:turn];
        NSCAssert(!working && !panel.voice.active && !simulatedOpenCount, @"stop discards late transcript");
        AirLevel *meter = [AirLevel new];
        panel.voice.level = meter;
        AVAudioFormat *fmt = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:48000 channels:1];
        AVAudioPCMBuffer *pcm = [[AVAudioPCMBuffer alloc] initWithPCMFormat:fmt frameCapacity:1024];
        pcm.frameLength = 1024;
        for (int i=0;i<1024;i++) pcm.floatChannelData[0][i]=.1f;
        AirPCM *converter = [[AirPCM alloc] initWithFormat:fmt rate:24000];
        NSData *converted = [converter convert:pcm];
        NSCAssert(converted.length>800 && converted.length<=1024,@"24 kHz mono conversion");
        printf("PASS synthetic 48 kHz -> 24 kHz PCM16 %lu bytes\n",(unsigned long)converted.length);
        converter = [[AirPCM alloc] initWithFormat:fmt rate:16000];
        converted = [converter convert:pcm];
        NSCAssert(converted.length>500 && converted.length<=684,@"16 kHz mono conversion");
        puts("PASS synthetic 48 kHz -> 16 kHz PCM16");
        observeLevel(meter,pcm,mach_absolute_time());
        NSCAssert(panel.voice.hearing, @"signal");
        NSCAssert(endpointDelay(-1)==.42 && endpointDelay(.8)==.42 &&
                  endpointDelay(0)==.42 && endpointDelay(.30)==.20 &&
                  fabs(endpointDelay(.12)-.30)<.001,@"quiet time and transcript timers overlap");
        puts("PASS silence overlap, minimum transcript wait and missing meter fallback");
        NSCAssert(remainingEndpointDelay(.01,1.50)==0 &&
                  remainingEndpointDelay(.01,.10)>.39 &&
                  remainingEndpointDelay(.43,.10)==0,@"bounded noisy endpoint");
        AirVoice *noisy=[AirVoice new];
        noisy.active=YES;
        noisy.request=[SFSpeechAudioBufferRecognitionRequest new];
        noisy.level=meter;
        __block int finals=0;
        noisy.update=^(NSString *text,AirStage s){ (void)text; if (s==Final) finals++; };
        [noisy transcript:@"打开" final:NO token:noisy.serial];
        noisy.lastRevisionAt=uptime()-2;
        [noisy transcript:@"打开浏览器" final:NO token:noisy.serial];
        NSCAssert(uptime()-noisy.lastRevisionAt<.2,@"a correction restarts the timer");
        noisy.lastRevisionAt=uptime()-2;
        noisy.singleShot=YES;
        [noisy endIfQuiet];
        NSCAssert(noisy.request,@"push to talk waits for release");
        noisy.singleShot=NO;
        observeLevel(meter,pcm,mach_absolute_time());
        [noisy endIfQuiet];
        NSCAssert(!noisy.request && !finals && noisy.deadline,@"finish noisy audio without faking a final");
        [noisy stop];
        puts("PASS continuous sound, stable short transcript, correction and manual release");
        BOOL originalTheme=ceramic;
        for (int theme=0;theme<2;theme++) {
            ceramic=theme==1;
            for (int i=0;i<4;i++) {
                panel.companion.listening=i!=0;
                panel.companion.waiting=i==3;
                panel.companion.hearing=i==2;
                panel.companion.beat=i==2?.8:0;
                panel.companion.needsDisplay=YES;
                [panel.companion displayIfNeeded];
                sampleView(panel.companion,[NSString stringWithFormat:@"cursor-%d-%d.png",theme,i]);
            }
        }
        ceramic=originalTheme;
        panel.companion.waiting=NO;
        panel.companion.listening = panel.companion.hearing = YES;
        sampleView(panel.companion,@"sound.png");
        NSString *mode=panel.mode;
        panel.mode=@"Computer Use";
        panel.heard=@"打开浏览器，搜索太空新闻";
        refreshBar(YES);
        for (int i=0;i<48;i++) {
            atomic_store(&meter->strength,(unsigned)(fabs(sin(i*.28)*cos(i*.16))*100));
            tickInstruments();
        }
        sampleView(panel.bar.contentView,@"airbar.png");
        panel.voice.active=YES;
        panel.mode=@"Computer Use · Gemini Live · 外部";
        panel.external=YES;
        panel.handled=NO;
        [panel.screen missingAccess];
        [panel recognize:@"打开浏览器" stage:Final];
        NSCAssert(panel.screen.needsPermission && !panel.screen.frame && !working &&
            !streaming && [panel.message.stringValue containsString:@"屏幕与系统音频录制"],
            @"no screen must block even an authenticated Live model");
        refreshBar(YES);
        sampleView(panel.bar.contentView,@"no-screen.png");
        [panel.screen stop];
        NSCAssert(!panel.screen.needsPermission && !panel.screen.problem,@"stop cancels recheck");
        panel.mode=mode;
        panel.external=[mode containsString:@"外部"] || [mode containsString:@"本机网关"];
        puts("PASS missing capture grant blocks Live media and actions, stop cancels recovery");
        NSCAssert(panel.bar.visible && !panel.bar.ignoresMouseEvents,@"Airbar keys");
        [(NSButton *)panel.bar.contentView.subviews.firstObject performClick:nil];
        NSCAssert(!panel.bar.visible,@"Airbar stop");
        panel.mode=mode;
        working=panel.voice.active=panel.guide=YES;
        air_perform("open 7");
        NSCAssert(!working && !simulatedOpenCount,@"guide cannot open");
        air_input(1,1);
        NSCAssert(!handoff.kind,@"guide cannot arm input");
        panel.guide=NO;
        puts("PASS synthetic meter, Airbar stop and guide-only dispatch");
        NSCAssert(!panel.voice.hearing, @"pause");
        NSCAssert(permittedTitle(@"搜索") && !permittedTitle(@"删除") && !permittedTitle(@"提交"), @"button gate");
        NSMutableArray *fields=[@[@"win",@"AXTextField",@YES,NSNull.null,NSNull.null,@"Address bar",@""] mutableCopy];
        NSCAssert(locationField(fields,@"win") && !locationField(fields,@"other"),@"location window");
        fields[3]=@"AXSecureTextField";
        NSCAssert(!locationField(fields,@"win"),@"reject password field");
        fields[3]=NSNull.null;
        fields[5]=NSNull.null;
        NSCAssert(!locationField(fields,@"win") && !locationField(nil,@"win"),@"no known address label");
        fields[1]=@"AXComboBox";
        [fields addObject:@"Search or enter URL"];
        NSCAssert(locationField(fields,@"win") && browserContainer(@"AXGroup") &&
            !browserContainer(@"AXWebArea") && !browserContainer(@"AXSheet"),@"native omnibox only");
        AirEdit *caret=AirEdit.new,*unknown=AirEdit.new;
        caret.window=unknown.window=@"window"; caret.field=unknown.field=@"field";
        caret.before=unknown.before=@"existing"; caret.selection=NSMakeRange(2,0);
        unknown.selection=NSMakeRange(NSNotFound,0);
        NSCAssert(!editMatches(caret,unknown),@"ordinary text selection remains bound");
        caret.address=unknown.address=YES;
        NSCAssert(editMatches(caret,unknown),@"address replacement is independent of selected range");
        unknown.before=@"changed";
        NSCAssert(!editMatches(caret,unknown),@"changed content stays protected");
        for (NSNumber *code in @[@(kVK_ANSI_L),@(kVK_ANSI_A),@(kVK_ANSI_V)]) {
            CGEventRef down=CGEventCreateKeyboardEvent(NULL,code.intValue,true);
            CGEventRef up=CGEventCreateKeyboardEvent(NULL,code.intValue,false);
            shortcutFlags(down,up,kCGEventFlagMaskCommand);
            NSCAssert(CGEventGetFlags(down)==kCGEventFlagMaskCommand && CGEventGetFlags(up)==0,@"release shortcut modifiers");
            CFRelease(down); CFRelease(up);
        }
        puts("PASS native address recognition, optional address selection and protected web content");
        working=panel.voice.active=YES;
        simulatedFile=fixtureFile(10);
        air_perform("trash ");
        [(NSButton *)panel.guard.contentView.subviews.firstObject performClick:nil];
        NSCAssert(!working && !panel.trash && !simulatedTrashCount && !panel.guard.visible,@"cancel review");
        for (int n=0;n<4;n++) {
            simulatedFile = fixtureFile(10);
            panel.voice.active = working = YES;
            panel.shortGuard=n==1;
            air_perform("trash ");
            NSCAssert(panel.trash, @"must review deletion");
            NSCAssert(panel.guard.visible && !panel.guard.ignoresMouseEvents,@"Step Guard");
            if (n==1) sampleView(panel.guard.contentView,@"confirm.png");
            [panel recognize:@"确认" stage:Final];
            NSCAssert(panel.trash && simulatedTrashCount==0, @"no voice confirmation");
            if (n==0) [panel recognize:@"停止" stage:Partial];
            if (n==1) simulatedFile = fixtureFile(11);
            if (n==2) panel.trashExpiry = 0;
            if (panel.trash) [(NSButton *)panel.guard.contentView.subviews.lastObject performClick:nil];
            [panel approve:nil];
            NSCAssert(!panel.guard.visible,@"guard closes");
            NSCAssert(!panel.trash && simulatedTrashCount==(n==3), @"delete gate failed");
        }
        puts("PASS simulated audio, stop, lock, late transcript, trash review, expiry, changed file, single use");
        working = speculative = panel.voice.active = YES;
        submitted = @"助手打开浏览器";
        spoken = @"助手打开文件夹";
        air_perform("open 7");
        NSCAssert(!simulatedOpenCount && waitForFinal,@"stale partial dispatched");
        invalidateTurn();
        working = earlySent = speculative = YES;
        panel.handled = NO;
        submitted = @"助手打开浏览器";
        [panel recognize:@"助手打开文件夹" stage:Final];
        NSCAssert(!working && !simulatedOpenCount,@"revised goal replayed an action");
        NSMutableData *base=[NSMutableData dataWithLength:192*108];
        NSMutableData *motion=[base mutableCopy];
        memset(motion.mutableBytes,50,10);
        NSCAssert(different(base,motion) && !patchChanged(base,motion,CGRectMake(30,10,30,20)),@"background animation");
        NSCAssert(patchChanged(base,motion,CGRectMake(0,0,15,3)),@"local change");
        fixtureFrame(1);
        working=YES;
        baseline=panel.screen.last;
        turnDisplay=panel.screen.display;
        actionAt=uptime();
        afterStamp=panel.screen.newest;
        feedbackDeadline=actionAt+4;
        panel.screen.frameChanged=^{ checkFeedback(); };
        panel.screen.last=motion;
        checkFeedback();
        NSCAssert(!candidate,@"pre-input frame must not enter verification");
        fixtureFrame(3);
        NSCAssert(candidate && settleAt>uptime(),@"new frame must wait for stability");
        fixtureFrame(1);
        NSCAssert(!candidate,@"reverted frame cannot verify");
        fixtureFrame(9);
        NSCAssert(candidate,@"subsequent change must be observed");
        double readyAt=settleAt;
        fixtureFrame(5);
        fixtureFrame(7);
        NSCAssert(candidate && settleAt==readyAt && [candidate isEqual:panel.screen.last],
            @"continuous animation must replace the frame without resetting the deadline");
        invalidateTurn();
        NSCAssert(!panel.screen.frameChanged && !candidate && !feedbackWake,@"cancel invalidates timer and callback");
        puts("PASS frame-driven feedback rejects stale frames, reverts and cancellation");
        puts("PASS stale partial rejected and correction after early dispatch stops the task");
        fixtureFrame(1);
        panel.voice.active=working=speechFinal=panel.discard=YES;
        panel.handled=NO;
        turnDisplay=panel.screen.display;
        panel.triggerMode=0;
        [panel recognize:@"未唤醒的语音" stage:Final];
        NSCAssert(!followup,@"ignore ambient speech");
        panel.external=YES;
        panel.triggerMode=1;
        [panel recognize:@"搜索太空新闻" stage:Final];
        NSCAssert(followup.length,@"explicit follow-up");
        air_render("Computer Use · 外部","模型判断 · 测试完成",true,false);
        checkFollowup();
        NSCAssert(waitingForFrame && !working && !panel.screen.frame,@"no stale follow-up");
        fixtureFrame(3);
        checkFollowup();
        NSCAssert(working && !waitingForFrame && [spoken isEqual:@"搜索太空新闻"],@"wait for new frame");
        invalidateTurn();
        panel.handled=NO;
        [panel.screen sceneChanged];
        [panel recognize:@"在框中输入测试" stage:Final];
        NSCAssert(waitingForFrame && !working,@"speech during Space transition");
        [panel.screen sceneChanged];
        fixtureFrame(5);
        checkFollowup();
        NSCAssert(!waitingForFrame && !working,@"do not retarget queued speech to another Space");
        panel.handled=NO;
        [panel.screen sceneChanged];
        [panel recognize:@"在框中输入海洋" stage:Final];
        fixtureFrame(7);
        checkFollowup();
        NSCAssert(working && !waitingForFrame && [spoken isEqual:@"在框中输入海洋"],@"use new Space directly");
        invalidateTurn();
        puts("PASS fullscreen picker absent, fresh frame after Space transition and cancellation on second switch");
        followup=@"助手，测试";
        waitingForFrame=YES;
        invalidateTurn();
        NSCAssert(!waitingForFrame && !followup,@"stop invalidates queued speech");
        panel.mode=@"Computer Use · GPT-Live 1.2";
        panel.handled=NO;
        fixtureFrame(8);
        [panel recognize:@"搜索太空新闻" stage:Final];
        NSCAssert(!working && !streaming && [panel.liveError containsString:@"原声"],@"no audio for queued transcript");
        panel.liveError=nil;
        puts("PASS GPT-Live avoids a billed session for a queued transcript without voice");
        panel.mode=mode;
        panel.external=[mode containsString:@"外部"] || [mode containsString:@"本机网关"];
        puts("PASS direct external follow-up, optional wake mode, fresh frame and cancellation");
        panel.voice.active = YES;
        if (![panel.mode hasPrefix:@"Computer Use"]) {
            for (NSString *text in @[@"打开浏览器",@"打开下载目录",@"向下滚动",@"输入你好",@"删除文件"]) {
                panel.handled = NO;
                [panel recognize:text stage:Final];
                NSCAssert([panel.message.stringValue containsString:@"视觉模型"] && !working, @"no fallback");
            }
            NSCAssert(!simulatedOpenCount && !simulatedDirect, @"no action without model");
            puts("PASS missing vision model blocks all actions");
            if (![NSProcessInfo.processInfo.arguments containsObject:@"--drive"]) {
                [panel pause];
                panel.send(Full,NULL);
                stage=20;
                return;
            }
            [test invalidate]; [panel quit:nil]; return;
        }
        stage=1;
    }
    if (stage>=2 && stage<=5 && working) {
        [panel handlePointerOrKey:NSEventTypeMouseMoved];
        [panel handlePointerOrKey:NSEventTypeLeftMouseDown];
        [panel handlePointerOrKey:NSEventTypeLeftMouseDragged];
        [panel handlePointerOrKey:NSEventTypeScrollWheel];
        NSCAssert(working,@"pointer activity during the multistep task");
    }
    if (stage==1) {
        fixtureFrame(1);
        panel.handled = NO;
        started = uptime();
        panel.voice.speechStart=started;
        if (!trials) {
            [panel recognize:@"打开浏览器" stage:Partial];
        } else if (trials==1) {
            [panel recognize:@"打开下载目录" stage:Partial];
        } else {
            [panel recognize:@"打开浏览器，给我搜索太空新闻" stage:Final];
            [panel recognize:@"打开浏览器" stage:Final];
            // A new background frame arrives while the launch proposal is
            // pending. The launch destination has no screen coordinates.
            if (trials==3) fixtureFrame(9);
        }
        stage=2;
    } else if (stage==2 && trials==1 && speculative && !speechFinal && sentAt && uptime()-sentAt>.045) {
        [panel recognize:@"打开浏览器，给我搜索太空新闻" stage:Final];
        puts("PASS final revision submitted without waiting for old response");
    } else if (stage==2 && simulatedOpenCount>trials && completedSteps.count) {
        NSCAssert(simulatedOpenCount==trials+1 && simulatedPlace==7 && !simulatedURL, @"only model browser request");
        if (trials==3) {
            NSCAssert(!sceneRefreshes,@"background change must not invalidate an app launch");
            puts("PASS simulated background change during model-selected launch");
        }
        if (!trials) {
            NSCAssert(!speechFinal && earlySent,@"must dispatch before final");
            [panel recognize:@"打开浏览器，给我搜索太空新闻" stage:Final];
            puts("PASS partial -> model -> first navigation before final -> extended final");
        }
        if (trials==2) {
            [panel handlePointerOrKey:NSEventTypeKeyDown];
            NSCAssert(heldGoal && !working,@"takeover must stop");
            fixtureFrame(3);
            [panel continueTask:nil];
            NSCAssert(working && !heldGoal,@"explicit resume with new frame");
            puts("PASS takeover, fresh frame and explicit resume");
        } else fixtureFrame(3);
        stage=3;
    } else if (stage>=3 && stage<=5 && simulatedDirect==trials*3+stage-2) {
        int expected[] = {6,5,7};
        NSCAssert(simulatedKind==expected[stage-3], @"wrong driver primitive");
        if (stage==4) NSCAssert([simulatedText isEqual:@"太空新闻"],@"literal user text");
        fixtureFrame(5+2*(stage-3));
        stage++;
    } else if (stage==6 && panel.idle) {
        NSCAssert([panel.response containsString:@"模型判断"],@"missing visual verification %@",panel.response);
        printf("fixture trial=%d to_dispatch=%.2f to_verdict=%.2f ms\n",++trials,
            1000*(firstActionAt-started),1000*(uptime()-started));
        if (trials<30) { stage=1; return; }
        puts("PASS synthetic transcript -> JPEG -> Rust -> loopback model fixture -> 4 simulated actions and 5 distinct frames -> verdict");
        stage=7;
    } else if (stage==7) {
        fixtureFrame(1);
        panel.handled=NO;
        [panel recognize:@"在文本框输入海洋 42" stage:Final];
        stage=8;
    } else if (stage==8 && sentAt && !sceneRefreshes && panel.screen.newest==observedStamp) {
        fixtureFrame(9); // Form moved while the first focus proposal was in flight.
    } else if (stage==8 && simulatedDirect==trials*3+1) {
        fprintf(stderr,"fixture re-observations=%lu, driver=%d, completed=%lu\n",sceneRefreshes,simulatedKind,completedSteps.count);
        NSCAssert(sceneRefreshes==1 && simulatedKind==8 && [completedSteps.lastObject isEqual:@"focus 500,477"],
                  @"only the refreshed focus proposal may execute");
        inputVerified=YES; // Simulate an OS receipt and a new frame with identical pixels.
        fixtureFrame(9);
        stage=9;
    } else if (stage==9 && simulatedDirect==trials*3+2) {
        NSCAssert(simulatedKind==5 && [simulatedText isEqual:@"海洋 42"],@"expected literal input");
        inputVerified=YES;
        fixtureFrame(2);
        stage=10;
    } else if (stage==10 && panel.idle) {
        NSCAssert([panel.response containsString:@"模型判断"],@"missing input verification");
        puts("PASS simulated stale focus discarded, new streamed frame, identical JPEG with receipt, literal text, fresh verdict");
        NSCAssert(appMatch(@"Orion Browser",@"orion browser")==2 &&
            appMatch(@"Orion Browser",@"Browser")==1 && !appMatch(@"Orion Browser",@"Brow"),@"running app lookup");
        stage=11;
    } else if (stage==11) {
        fixtureFrame(1);
        panel.handled=NO;
        [panel recognize:@"查看 Orion 和 Atlas 两个全屏应用" stage:Final];
        stage=12;
    } else if (stage==12 && completedSteps.count==1) {
        NSCAssert([completedSteps.lastObject isEqual:@"switch Orion"],@"switch first");
        [panel.screen sceneChanged];
        fixtureFrame(5);
        stage=13;
    } else if (stage==13 && completedSteps.count==2) {
        NSCAssert([completedSteps.lastObject isEqual:@"switch Atlas"],@"switch second");
        [panel.screen sceneChanged];
        fixtureFrame(9);
        stage=14;
    } else if (stage==14 && panel.idle) {
        NSCAssert([panel.response containsString:@"模型判断"],@"missing verification across Spaces");
        [test invalidate];
        puts("PASS simulated two fullscreen apps, separate frames and model verification");
        [panel quit:nil];
    }
}];
