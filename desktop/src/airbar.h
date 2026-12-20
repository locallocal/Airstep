// Non-activating instruments. A click on a key must leave the target app in front.
@interface AirStrip : InstrumentSurface
@end
@implementation AirStrip
- (BOOL)mouseDownCanMoveWindow { return YES; }
@end

static unsigned char waveform[48];
static void drawBar(NSRect r) {
    metal(r,13);
    box(NSInsetRect(r,4,4),10,nil,[shell() colorWithAlphaComponent:.45]);
    for (int x=12;x<=624;x+=612) { screw(x,12); screw(x,64); }
    for (NSNumber *n in @[@177,@427,@558]) {
        CGFloat x=n.doubleValue;
        lineAt(x,5,x,71,well(),1.4); lineAt(x+1,5,x+1,71,edge(),.7);
    }
    steps(NSMakeRect(22,19,38,38),ink(),signalRed());
    labelAt(@"AIRSTEP",69,17,106,[NSFont systemFontOfSize:21 weight:NSFontWeightBold],ink());
    labelAt(panel.guide?@"AIRBAR / GUIDE":@"AIRBAR / 01",70,40,104,technical(10),muted());
    for (int i=0;i<3;i++) box(NSMakeRect(189,27+i*9,12,5),2,well(),edge());
    for (int i=0;i<48;i++) {
        CGFloat h=4+waveform[i]*.28;
        NSColor *c=[cyanInk() blendedColorWithFraction:MAX(0,MIN(1,(i-20)/9.)) ofColor:signalRed()];
        box(NSMakeRect(213+i*4.1,29-h/2,3.4,h),1.2,waveform[i]?c:edge(),nil);
    }
    NSString *text=panel.trash?@"等待确认":panel.heard.length?panel.heard:working?@"正在执行":
        panel.voice.engine.isRunning?@"正在聆听":@"正在识别";
    NSString *problem=panel.screen.problem ?: panel.liveError;
    labelAt(problem ?: text,212,44,205,uiFont(12),problem?amber():ink());
    BOOL configured=[panel.mode hasPrefix:@"Computer Use"];
    BOOL gateway=[panel.mode containsString:@"本机网关"];
    NSColor *lamp= !configured ? muted() : panel.external ? amber():lime();
    box(NSMakeRect(438,14,110,48),7,well(),[lamp colorWithAlphaComponent:.46]);
    light(452,29,3.7,lamp,configured);
    labelAt(!configured?@"OFFLINE":gateway?@"GATEWAY":panel.external?@"EXTERNAL":@"LOCAL",
            463,19,82,technical(12),ink());
    NSString *status=panel.trash?@"REVIEW":working ? [NSString stringWithFormat:@"STEP %02lu",completedSteps.count+1]:
        streaming?@"STREAMING":!panel.voice.engine.isRunning && panel.voice.task?@"PROCESSING":@"LISTENING";
    if (problem) status=panel.screen.problem?@"NO SCREEN":
        ([problem hasPrefix:@"Gemini Live"] || [problem hasPrefix:@"GPT-Live"])?@"LIVE ERROR":@"NO INPUT";
    labelAt(status,449,37,95,technical(11),panel.trash || problem?amber():lamp);
    legend(@"ESC×2",NSMakeRect(562,5,61,19),technical(10),signalRed(),NSTextAlignmentCenter);
}
static void drawGuard(NSRect r) {
    metal(r,14);
    glyph(@"exclamationmark.triangle",NSMakeRect(19,15,21,21),amber());
    labelAt(@"STEP GUARD",49,16,160,technical(15),ink());
    labelAt(@"需要手动确认",255,16,90,uiFont(12),muted());
    lineAt(1,48,351,48,edge(),1);
    double left=MAX(0,panel.trashExpiry-uptime());
    for (int i=0;i<60;i++) {
        double a=M_PI*i/30-M_PI_2;
        CGFloat inside=i%5 ? 39 : 35;
        lineAt(65+inside*cos(a),103+inside*sin(a),65+44*cos(a),103+44*sin(a),
            i<left*60/(panel.shortGuard?3:15)?amber():edge(),1.6);
    }
    box(NSMakeRect(33,71,64,64),32,well(),[amber() colorWithAlphaComponent:.4]);
    legend([NSString stringWithFormat:@"%02ds",(int)ceil(left)],NSMakeRect(32,71,66,64),
           technical(21),amber(),NSTextAlignmentCenter);
    labelAt(@"移到废纸篓",126,63,210,uiFont(16),ink());
    // Keep the full relative path visible even with wide CJK filenames.
    NSString *path=panel.trash.url.path.stringByAbbreviatingWithTildeInPath;
    NSMutableParagraphStyle *wrap=NSMutableParagraphStyle.new;
    wrap.lineBreakMode=NSLineBreakByCharWrapping;
    [path drawInRect:NSMakeRect(126,86,209,44) withAttributes:@{
        NSFontAttributeName:technical(12),NSForegroundColorAttributeName:ink(),NSParagraphStyleAttributeName:wrap}];
    labelAt(@"超时自动取消",126,129,207,uiFont(11),amber());
    lineAt(1,156,351,156,edge(),1);
}
static void buildInstruments(void) {
    panel.bar=floating(NSMakeSize(636,76));
    panel.guard=floating(NSMakeSize(352,212));
    for (NSPanel *p in @[panel.bar,panel.guard]) {
        p.ignoresMouseEvents=NO;
        p.becomesKeyOnlyIfNeeded=YES;
        p.hasShadow=YES;
        p.contentView=[[AirStrip alloc] initWithFrame:p.contentView.bounds];
    }
    panel.bar.movableByWindowBackground=YES;
    NSRect area=NSScreen.mainScreen.visibleFrame;
    [panel.bar setFrameOrigin:NSMakePoint(round(NSMidX(area)-318),NSMaxY(area)-90)];
    ((AirStrip *)panel.bar.contentView).paint=^(NSRect r){drawBar(r);};
    InstrumentKey *stop=instrument(panel.bar.contentView,NSMakeRect(573,24,39,39),@"停止并暂停监听",KillFace,panel,@selector(stopTask:));
    stop.toolTip=@"停止并暂停监听 · 1 秒内连按两次 Esc 锁定";
    ((AirStrip *)panel.guard.contentView).paint=^(NSRect r){drawGuard(r);};
    instrument(panel.guard.contentView,NSMakeRect(15,166,144,34),@"取消   Esc",KeyFace,panel,@selector(cancelGuard:));
    instrument(panel.guard.contentView,NSMakeRect(169,166,168,34),@"确认移到废纸篓",PrimaryFace,panel,@selector(approve:));
}
static void showGuard(void) {
    NSPoint pt=NSEvent.mouseLocation;
    NSRect a=NSScreen.mainScreen.visibleFrame;
    for (NSScreen *screen in NSScreen.screens)
        if (NSPointInRect(pt,screen.frame)) a=screen.visibleFrame;
    CGFloat x=pt.x+380<NSMaxX(a)?pt.x+20:pt.x-372;
    CGFloat y=MAX(NSMinY(a)+8,MIN(NSMaxY(a)-220,pt.y-106));
    [panel.guard setFrameOrigin:NSMakePoint(MAX(NSMinX(a)+8,x),y)];
    panel.guard.contentView.toolTip=panel.trash.url.path;
    [panel.guard.contentView setAccessibilityLabel:panel.message.stringValue];
    panel.guard.contentView.needsDisplay=YES;
    [panel.guard orderFrontRegardless];
}
static void refreshBar(BOOL listening) {
    if (!listening || panel.compact) {
        if (panel.bar.visible) [panel.bar orderOut:nil];
        memset(waveform,0,sizeof waveform);
        return;
    }
    if (!panel.bar.visible) {
        if (!panel.bar.screen) {
            NSRect a=NSScreen.mainScreen.visibleFrame;
            [panel.bar setFrameOrigin:NSMakePoint(round(NSMidX(a)-318),NSMaxY(a)-90)];
        }
        [panel.bar orderFrontRegardless];
    }
    panel.bar.contentView.needsDisplay=YES;
}
static void tickInstruments(void) {
    if (panel.guard.visible) panel.guard.contentView.needsDisplay=YES;
    if (panel.voice.active && !panel.compact) {
        BOOL visible=panel.voice.engine.isRunning || working || streaming || panel.voice.task!=nil;
        if (visible!=panel.bar.visible) refreshBar(visible);
    }
    if (!panel.bar.visible) return;
    if (IsSecureEventInputEnabled()) panel.heard=nil;
    memmove(waveform,waveform+1,sizeof waveform-1);
    AirLevel *level=panel.voice.level;
    waveform[47]=level?atomic_load_explicit(&level->strength,memory_order_relaxed):0;
    panel.bar.contentView.needsDisplay=YES;
}
