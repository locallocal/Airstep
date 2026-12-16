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
    if (++ticks > 3800 || (stage>1 && stage<6 && !working && !(stage==2 && !trials && uptime()-started<.4))) { fprintf(stderr,"failed stage %d: %s\n",stage,panel.message.stringValue.UTF8String); exit(1); }
    if (stage==20 && preferences.window.visible) {
        [preferences.provider selectItemAtIndex:2];
        [preferences select:nil];
        NSCAssert(preferences.audio.enabled, @"live audio requires separate grant");
        sampleView(preferences.window.contentView,@"realtime.png");
        [preferences.provider selectItemAtIndex:1];
        [preferences select:nil];
        NSCAssert(!preferences.audio.enabled && !preferences.audio.state,@"no Codex raw audio");
        [preferences.save performClick:nil];
        stage=21;
        return;
    }
    if (stage==21 && preferences.save.enabled) {
        NSCAssert([preferences.status.stringValue containsString:@"确认"],@"missing sharing gate");
        sampleView(preferences.window.contentView,@"codex.png");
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
        sampleView(preferences.window.contentView,@"local.png");
        [preferences.window performClose:nil];
        [test invalidate];
        puts("PASS native settings: realtime, Codex sharing gate, local save, reopen and cancel");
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
        AirPCM *converter = [[AirPCM alloc] initWithFormat:fmt];
        NSData *converted = [converter convert:pcm];
        NSCAssert(converted.length>800 && converted.length<=1024,@"24 kHz mono conversion");
        printf("PASS synthetic 48 kHz -> 24 kHz PCM16 %lu bytes\n",(unsigned long)converted.length);
        observeLevel(meter,pcm,mach_absolute_time());
        NSCAssert(panel.voice.hearing, @"signal");
        panel.companion.listening = panel.companion.hearing = YES;
        sampleView(panel.companion,@"sound.png");
        [panel stopTask:nil];
        NSCAssert(!panel.voice.hearing, @"pause");
        NSCAssert(permittedTitle(@"搜索") && !permittedTitle(@"删除") && !permittedTitle(@"提交"), @"button gate");
        for (int n=0;n<4;n++) {
            simulatedFile = fixtureFile(10);
            panel.voice.active = working = YES;
            air_perform("trash ");
            NSCAssert(panel.trash, @"must review deletion");
            sampleView(panel.message,@"confirm.png");
            [panel recognize:@"确认" stage:Final];
            NSCAssert(panel.trash && simulatedTrashCount==0, @"no voice confirmation");
            if (n==0) [panel recognize:@"停止" stage:Partial];
            if (n==1) simulatedFile = fixtureFile(11);
            if (n==2) panel.trashExpiry = 0;
            [panel approve:nil]; [panel approve:nil];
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
        if (!trials) {
            [panel recognize:@"打开浏览器" stage:Partial];
        } else {
            [panel recognize:@"打开浏览器，给我搜索太空新闻" stage:Final];
            [panel recognize:@"打开浏览器" stage:Final];
        }
        stage=2;
    } else if (stage==2 && simulatedOpenCount>trials) {
        NSCAssert(simulatedOpenCount==trials+1 && simulatedPlace==7 && !simulatedURL, @"only model browser request");
        if (!trials) {
            NSCAssert(!speechFinal && earlySent,@"must dispatch before final");
            [panel recognize:@"打开浏览器，给我搜索太空新闻" stage:Final];
            puts("PASS partial -> model -> first navigation before final -> extended final");
        }
        fixtureFrame(3);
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
        if (trials<20) { stage=1; return; }
        [test invalidate];
        puts("PASS synthetic transcript -> JPEG -> Rust -> loopback model fixture -> 4 simulated actions and 5 distinct frames -> verdict");
        [panel quit:nil];
    }
}];
