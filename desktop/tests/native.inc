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
        NSCAssert(!preferences.images.state && !preferences.scope.enabled,@"scope lock");
        [preferences.images performClick:nil];
        NSCAssert(preferences.scope.enabled,@"scope unlock");
        NSCAssert(panel.screen.appOnly && preferences.scope.indexOfSelectedItem==0,@"default private scope");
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
        NSCAssert(!preferences.apiKey.stringValue.length && !preferences.consent.state,@"never restore key or consent into UI");
        preferences.consent.state=preferences.images.state=NSControlStateValueOn;
        [preferences.save performClick:nil];
        stage=26;
        return;
    }
    if (stage==26 && !preferences.window.visible) {
        puts("PASS secure AppKit field, simulated vault write, blank reuse, no key or consent echo");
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
        stage=30;
        return;
    }
    if (stage>=30 && stage<42 && stage%2==0 && preferences.window.visible) {
        NSString *provider = @[@"gemini-live",@"gemini-duplex",@"qwen-live",@"doubao-live",@"minicpm-live",@"minicpm-video"][(stage-30)/2];
        [preferences.provider selectItemAtIndex:[preferences.ids indexOfObject:provider]];
        [preferences select:nil];
        NSCAssert(preferences.audio.enabled && !preferences.audio.state && !preferences.images.state &&
                  !preferences.consent.state && !preferences.apiKey.stringValue.length,@"fresh consent");
        NSCAssert(preferences.model.enabled==[provider isEqual:@"qwen-live"],@"fixed model");
        sampleView(preferences.body,[provider stringByAppendingString:@".png"]);
        if (stage==34) preferences.model.stringValue=@"ws-offline";
        if (stage>=38) {
            NSCAssert(preferences.apiKey.hidden && preferences.port.enabled,@"local only");
            preferences.port.stringValue=@"19998";
        } else if (stage!=32) preferences.apiKey.stringValue=@"dummy-live-test";
        preferences.consent.state=preferences.images.state=preferences.audio.state=NSControlStateValueOn;
        [preferences.save performClick:nil];
        stage++;
        return;
    }
    if (stage>=31 && stage<42 && stage%2==1 && !preferences.window.visible) {
        NSCAssert(liveMode(panel.mode) && !panel.voice.active && panel.external,@"paused and wake gated");
        printf("PASS native settings, simulated key storage, no recording: %s\n",panel.mode.UTF8String);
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
            !preferences.scope.enabled && !preferences.detach.enabled && !panel.voice.active,@"disconnect locks capture");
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
    if (!stage) {
        if (!panel.idle) return;
        panel.configured = YES;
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
        invalidateTurn();
        NSCAssert(!panel.screen.frameChanged && !candidate && !feedbackWake,@"cancel invalidates timer and callback");
        puts("PASS frame-driven feedback rejects stale frames, reverts and cancellation");
        puts("PASS stale partial rejected and correction after early dispatch stops the task");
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
        }
        stage=2;
    } else if (stage==2 && trials==1 && speculative && !speechFinal && sentAt && uptime()-sentAt>.045) {
        [panel recognize:@"打开浏览器，给我搜索太空新闻" stage:Final];
        puts("PASS final revision submitted without waiting for old response");
    } else if (stage==2 && simulatedOpenCount>trials && completedSteps.count) {
        NSCAssert(simulatedOpenCount==trials+1 && simulatedPlace==7 && !simulatedURL, @"only model browser request");
        if (!trials) {
            NSCAssert(!speechFinal && earlySent,@"must dispatch before final");
            [panel recognize:@"打开浏览器，给我搜索太空新闻" stage:Final];
            puts("PASS partial -> model -> first navigation before final -> extended final");
        }
        if (trials==2) {
            [panel takeOver];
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
        [test invalidate];
        puts("PASS synthetic transcript -> JPEG -> Rust -> loopback model fixture -> 4 simulated actions and 5 distinct frames -> verdict");
        [panel quit:nil];
    }
}];
