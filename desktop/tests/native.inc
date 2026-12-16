// Opt-in AppKit integration test. Uses the actual Rust controller and Session.
// Never presses F8, confirms real input, opens a browser or requests permissions.
NSCAssert(!panel.window.visible && panel.item.button.image, @"expected icon-only startup");
__block int stage = 0;
__block int ticks = 0;
[NSTimer scheduledTimerWithTimeInterval:0.15 repeats:YES block:^(NSTimer *test) {
    NSCAssert(++ticks < 70, @"timeout at stage %d", stage);
    switch (stage) {
        case 0:
            if (!panel.input.enabled) return;
            [panel.item.button performClick:nil];
            NSCAssert(panel.window.visible, @"panel not visible");
            panel.input.stringValue = @"向下滚动；press tab";
            [panel.submit performClick:nil];
            break;
        case 1:
            if (!panel.input.enabled) return;
            NSCAssert([panel.response.string containsString:@"scroll -3"] &&
                      [panel.response.string containsString:@"press tab"], @"two-step preview");
            NSCAssert(panel.confirm.hidden, @"unexpected confirm");
            panel.input.stringValue = @"删除测试文件";
            [panel.submit performClick:nil];
            break;
        case 2:
            if (!panel.input.enabled) return;
            NSCAssert([panel.response.string containsString:@"已拦截"], @"risk gate");
            panel.input.stringValue = @"向下滚动";
            [panel.submit performClick:nil];
            break;
        case 3:
            if (!panel.input.enabled && panel.confirm.hidden) return;
            NSCAssert(panel.confirm.hidden == [panel.mode.stringValue isEqualToString:@"仅预演"],
                      @"unexpected approval state");
            [panel stopTask:nil];
            break;
        case 4:
            NSCAssert(panel.confirm.hidden && panel.input.enabled, @"failed to stop");
            panel.send(Escape, NULL);
            panel.send(Escape, NULL);
            NSCAssert(!panel.unlock.hidden && !panel.input.enabled, @"failed to lock");
            [panel.unlock performClick:nil];
            NSCAssert(panel.input.enabled, @"failed to unlock");
            [panel.item.button performClick:nil];
            NSCAssert(!panel.window.visible, @"failed to collapse");
            [test invalidate];
            puts("PASS native macOS: icon, expand, UTF-8 preview, risk, stop, lock, unlock, collapse");
            [panel quit:nil];
            break;
    }
    ++stage;
}];
