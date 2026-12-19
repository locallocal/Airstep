// A single native form. The selected service and all consent gates are
// re-evaluated before a credential can be read or a model can be started.
@interface AirSettings : NSObject <NSWindowDelegate,NSTextFieldDelegate,NSURLSessionTaskDelegate>
@property(strong) NSWindow *window;
@property(strong) InstrumentSurface *body;
@property(strong) NSPopUpButton *provider,*language,*trigger,*scope,*guardTime;
@property(strong) NSTextField *model,*port,*status;
@property(strong) NSSecureTextField *apiKey;
@property(strong) InstrumentKey *consent,*images,*audio,*save,*only,*listen,*detach,*probe,*theme;
@property(strong) InstrumentKey *guide,*compact,*discard,*permissions;
@property(copy) NSArray<InstrumentKey *> *tabs,*presets,*routes,*accessKeys;
@property(copy) NSArray<NSControl *> *frozen;
@property(copy) NSArray<NSString *> *ids;
@property(copy) NSString *version,*diagnosis,*pendingLanguage,*selectedService;
@property(strong) NSURLSession *session;
@property(strong) NSURLSessionDataTask *check;
@property NSInteger page;
@property BOOL pendingOnly,disconnecting,busy,unlinked;
@property NSUInteger revision;
@end
static AirSettings *preferences;

// Ordered like Profile.options in Rust. Restoring options must never start capture.
static void restoreOptions(NSArray<NSString *> *parts) {
    if (parts.count!=10 || parts[9].length!=7) return;
    NSString *flags=parts[9];
    panel.triggerMode=[flags characterAtIndex:0]-'0';
    panel.screen.appOnly=[flags characterAtIndex:1]=='0';
    panel.shortGuard=[flags characterAtIndex:2]=='1';
    panel.compact=[flags characterAtIndex:3]=='1';
    panel.guide=[flags characterAtIndex:4]=='1';
    panel.discard=[flags characterAtIndex:5]=='1';
    decisionPicturesOnly=[flags characterAtIndex:6]=='1';
    if (![panel.mode hasPrefix:@"Computer Use"] && (![parts[1] isEqual:@"local"] || parts[2].length))
        panel.remembered=[NSString stringWithFormat:@"已保存 · %@ · 等待恢复监听",parts[1]];
    [panel indicator];
}

static void moduleTitle(CGFloat x,CGFloat y,NSString *code,NSString *title) {
    labelAt(code,x,y,108,technical(11),signalRed());
    labelAt(title,x+86,y-1,250,uiFont(15),ink());
}
static void pipeWire(CGFloat x,CGFloat y,NSColor *c,BOOL active,BOOL pulse) {
    if (active) {
        lineAt(x,y,x+64,y,[c colorWithAlphaComponent:.14],5);
        if (pulse) {
            NSBezierPath *p=NSBezierPath.bezierPath;
            [p moveToPoint:NSMakePoint(x,y)];
            for (NSValue *v in @[[NSValue valueWithPoint:NSMakePoint(x+21,y)],
                [NSValue valueWithPoint:NSMakePoint(x+26,y-9)],[NSValue valueWithPoint:NSMakePoint(x+33,y+9)],
                [NSValue valueWithPoint:NSMakePoint(x+39,y-4)],[NSValue valueWithPoint:NSMakePoint(x+43,y)],
                [NSValue valueWithPoint:NSMakePoint(x+64,y)]]) [p lineToPoint:v.pointValue];
            p.lineWidth=1.5; [c setStroke]; [p stroke];
        } else {
            lineAt(x,y,x+64,y,c,1.3);
            lineAt(x+29,y-4,x+34,y,c,1.3); lineAt(x+29,y+4,x+34,y,c,1.3);
        }
    } else for (int j=0;j<8;j++) lineAt(x+j*8,y,x+j*8+4,y,edge(),1.6);
    light(x,y,3.6,active ? c : muted(),active);
    light(x+64,y,3.6,active ? c : muted(),active);
}
static void pipeNode(CGFloat x,CGFloat width,NSString *name,NSString *value,NSString *symbol,NSColor *led) {
    box(NSMakeRect(x,85,width,60),8,card(),edge());
    glyph(symbol,NSMakeRect(x+14,104,21,21),led);
    labelAt(name,x+45,94,width-50,technical(10.5),muted());
    labelAt(value,x+45,115,width-56,uiFont(13),ink());
}
static void refreshViews(NSView *view) {
    view.needsDisplay=YES;
    for (NSView *child in view.subviews) refreshViews(child);
}
@implementation AirSettings
- (NSString *)service {
    NSUInteger i=self.provider.indexOfSelectedItem;
    return i<self.ids.count?self.ids[i]:@"";
}
- (BOOL)local { return self.provider.indexOfSelectedItem==0; }
- (BOOL)mini { return [self.service hasPrefix:@"minicpm-"]; }
- (BOOL)live { return [self.service isEqual:@"realtime"] || [self.service hasSuffix:@"-live"] ||
    [self.service isEqual:@"gemini-duplex"] || [self.service isEqual:@"minicpm-video"]; }
- (BOOL)ready {
    return !self.unlinked && self.images.state && self.consent.state && (!self.live || self.audio.state);
}
- (void)paintPipe {
    BOOL local=self.local || self.mini;
    BOOL granted=self.ready;
    NSColor *c=local ? lime() : amber();
    NSString *brain=self.model.stringValue;
    if (!brain.length || [self.service isEqual:@"qwen-live"]) brain=self.provider.titleOfSelectedItem;
    NSString *gate=self.unlinked ? @"已切断 · 闸门锁定" : !granted ? @"等待授权" :
        self.scope.indexOfSelectedItem==0 ? @"仅聚焦应用" : @"显示器全屏";
    metal(NSMakeRect(20,68,848,94),12);
    screw(31,79); screw(857,79); screw(31,151); screw(857,151);
    pipeNode(42,159,@"01 / INPUT",self.language.indexOfSelectedItem ? @"English (US)" : @"普通话 · 本机",@"mic.fill",cyanInk());
    pipeNode(265,217,@"02 / VISION MODEL",self.unlinked?@"未配置模型":brain,@"cpu",self.unlinked?muted():c);
    pipeNode(546,177,@"03 / PRIVACY",gate,granted?@"lock.open":@"lock.fill",granted?c:muted());
    pipeWire(201,115,c,!self.unlinked && self.consent.state,YES);
    pipeWire(482,115,c,granted,NO);
}
- (void)paintModels {
    BOOL local=self.local,mini=self.mini,live=self.live,cli=[self.service isEqual:@"codex"];
    metal(NSMakeRect(20,176,484,252),12);
    metal(NSMakeRect(518,176,350,252),12);
    moduleTitle(40,192,@"MODULE A",@"视觉模型");
    moduleTitle(538,192,@"MODULE B",@"语音与触发");
    BOOL loop=local || mini;
    NSColor *route=loop ? lime() : amber();
    light(396,202,3,route,YES);
    labelAt(loop ? @"LOCAL" : @"EXTERNAL",407,192,86,technical(11),route);
    labelAt(@"模型服务",40,233,84,uiFont(12),muted());
    labelAt([self.service isEqual:@"qwen-live"]?@"业务空间 ID":@"模型名称",40,278,90,uiFont(12),muted());
    box(NSMakeRect(133,270,351,36),7,well(),edge());
    if (loop) {
        labelAt(@"本机端口",40,323,90,uiFont(12),muted());
        box(NSMakeRect(133,315,mini?351:212,36),7,well(),edge());
        labelAt(@"127.0.0.1 :",144,323,105,technical(12),muted());
        if (local) {
            labelAt(self.diagnosis ?: @"选择预设填入端口，检测仅访问本机模型列表。",40,398,448,[NSFont systemFontOfSize:12],muted());
        } else {
            labelAt(@"只连接本机 Realtime Gateway，无需 API Key。",40,361,448,uiFont(12),lime());
            labelAt([self.service hasSuffix:@"video"]?@"每步重连视频流，请检查网关录制设置。":@"按步骤发送原声和画面，请检查网关录制设置。",40,389,448,[NSFont systemFontOfSize:12],muted());
        }
    } else if (cli) {
        glyph(@"terminal",NSMakeRect(41,326,20,20),amber());
        labelAt(@"复用本机 Codex 登录，无需填写 API Key",72,326,406,uiFont(13),ink());
        labelAt(@"提交转写和截图，可能消耗账户额度。麦克风原声保留在本机。",40,367,450,[NSFont systemFontOfSize:12],muted());
    } else {
        labelAt(@"API Key",40,323,90,technical(13),muted());
        box(NSMakeRect(133,315,351,36),7,well(),edge());
        NSString *detail = @[@"",@"",@"api.openai.com",@"api.openai.com",@"api.anthropic.com",
            @"generativelanguage.googleapis.com",@"dashscope-intl.aliyuncs.com",@"openrouter.ai",
            @"AIRSTEP_API_BASE · 请核实自定义地址",@"generativelanguage.googleapis.com",
            @"generativelanguage.googleapis.com",@"cn-beijing.maas.aliyuncs.com",@"openspeech.bytedance.com"][self.provider.indexOfSelectedItem];
        labelAt(detail,40,359,450,technical(12),amber());
        NSString *hint=[self.service hasPrefix:@"gemini"] ? @"Gemini 系列共用钥匙串密钥。静音期间也可能计费。" :
            [self.service isEqual:@"qwen-live"] ? @"按北京业务空间保存密钥。仅填写 ID，不含域名。" :
            [@[@"openai",@"realtime"] containsObject:self.service] ? @"OpenAI 与 Realtime 共用钥匙串密钥，调用可能计费。" :
            @"密钥保存在 Mac 钥匙串中，调用可能计费。";
        labelAt(hint,40,389,449,[NSFont systemFontOfSize:12],muted());
    }
    labelAt(@"听写语言",538,233,82,uiFont(12),muted());
    labelAt(@"触发方式",538,278,82,uiFont(12),muted());
    box(NSMakeRect(538,318,310,48),7,well(),edge());
    labelAt(@"MIC",551,332,32,technical(11),muted());
    for (int i=0;i<33;i++) box(NSMakeRect(586+i*6,349-(i/3),4,5+(i/3)),1,edge(),nil);
    labelAt(@"暂停",799,332,42,uiFont(11),muted());
    NSString *note=self.trigger.indexOfSelectedItem==0 ? @"以“助手”或“Airstep”开头说出指令。" :
        self.trigger.indexOfSelectedItem==1 ? @"直接说指令，旁人说话也可能外发或触发操作。" : @"按住 ⌃⌥ 空格说话，松开发出指令。";
    labelAt(note,538,372,314,[NSFont systemFontOfSize:12],muted());
    labelAt(live?@"原声含识别前最多 0.6 秒的音频。":@"设备端识别 · 不发送麦克风原声",538,396,316,[NSFont systemFontOfSize:12],live?amber():muted());
    metal(NSMakeRect(20,442,848,149),12);
    moduleTitle(40,457,@"MODULE C",@"数据流向与安全闸门");
    NSString *status=self.unlinked ? @"请先选择模型服务" : self.ready ? (loop ? @"本机回环" : @"已允许外发 · 可能计费") : @"请确认共享范围";
    legend(status,NSMakeRect(540,457,306,20),uiFont(12),self.ready&&loop?lime():amber(),NSTextAlignmentRight);
    for (int i=0;i<3;i++) {
        CGFloat x=38+i*275;
        box(NSMakeRect(x,488,262,88),8,well(),edge());
        glyph(@[@"text.bubble",@"rectangle.on.rectangle",@"shield.lefthalf.filled"][i],NSMakeRect(x+14,503,17,17),muted());
        labelAt(@[@"语音转写",@"视觉画面",live ? @"麦克风原声":@"任务后清屏"][i],x+40,501,154,uiFont(14),ink());
    }
    labelAt(self.trigger.indexOfSelectedItem==0?@"仅发送唤醒后的指令":self.trigger.indexOfSelectedItem==2?@"按住期间识别语音":@"监听中可直接发送语音转写",52,538,234,[NSFont systemFontOfSize:12],muted());
    if (!live) labelAt(@"完成后清除本机画面缓存",602,538,228,[NSFont systemFontOfSize:12],muted());
}
- (void)paintPage {
    metal(NSMakeRect(20,176,848,415),12);
    NSArray *titles=@[@"",@"执行与护栏",@"系统权限",@"快捷键"];
    moduleTitle(44,200,@"SYSTEM",titles[self.page]);
    NSArray *names,*details,*values=nil;
    if (self.page==1) {
        names=@[@"引导模式",@"精简悬浮标识",@"删除确认时限",@"本机清屏"];
        details=@[@"仅给出下一步提示或标记可见按钮，不执行模型动作。",@"隐藏顶部 Airbar，保留跟随鼠标的小表情。",@"只有选中的访达文件可移到废纸篓，倒计时结束自动取消。",@"任务结束时清除当前截图，不影响模型服务自己的数据政策。"];
    } else if (self.page==2) {
        names=@[@"麦克风",@"语音识别",@"屏幕录制",@"辅助功能",@"输入监控"];
        details=@[@"接收语音指令。设置期间暂停监听。",@"在本机将语音转换为文字。",@"缺少画面时只会转写，不会发送命令或操作桌面。",@"定位按钮、检查焦点并执行受限输入。",@"检测键鼠接管与紧急停止。执行键鼠操作前必须可用。"];
        values=@[@([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio]==AVAuthorizationStatusAuthorized),
                 @(SFSpeechRecognizer.authorizationStatus==SFSpeechRecognizerAuthorizationStatusAuthorized),
                 @(CGPreflightScreenCaptureAccess()),@(AXIsProcessTrusted()),@(CGPreflightListenEventAccess())];
    } else {
        names=@[@"监听切换",@"停止任务",@"紧急锁定",@"确认移到废纸篓"];
        details=@[@"按住模式下，松开后结束本次听写。",@"立即取消任务并暂停监听。",@"一秒内连按两次。全局 Esc 需要系统允许监听键盘事件。",@"仅在倒计时内有效，需再次核对同一文件。"];
    }
    for (NSUInteger i=0;i<names.count;i++) {
        CGFloat y=240+(self.page==2?66:78)*i;
        lineAt(44,y,844,y,edge(),1);
        labelAt(names[i],46,y+13,310,uiFont(15),ink());
        labelAt(details[i],46,y+39,580,[NSFont systemFontOfSize:13],muted());
        if (self.page==2) {
            BOOL ok=[values[i] boolValue];
            light(750,y+37,4,ok?lime():amber(),YES);
            labelAt(ok?@"已允许":@"未检测到授权",752+10,y+27,88,uiFont(13),ok?lime():amber());
        } else if (self.page==3) {
            NSString *key=@[pushKey?@"⌃⌥ SPACE":@"菜单栏",stopKey?@"⌃⌥ .":@"右键菜单栏",
                CGPreflightListenEventAccess()?@"ESC × 2":@"ESC × 2 待授权",approveKey?@"⌃⌥ ↵":@"菜单栏"][i];
            box(NSMakeRect(708,y+20,134,34),6,well(),edge());
            legend(key,NSMakeRect(708,y+20,134,34),technical(14),ink(),NSTextAlignmentCenter);
        }
    }
}
- (void)paint:(NSRect)r {
    paintGrid(r);
    [card() setFill]; NSRectFill(NSMakeRect(0,0,888,54));
    lineAt(0,53.5,888,53.5,edge(),1);
    steps(NSMakeRect(22,10,32,32),ink(),signalRed());
    labelAt(@"AIRSTEP",64,16,118,uiFont(18),ink());
    box(NSMakeRect(706,12,94,30),7,well(),edge());
    light(721,27,3.4,amber(),YES);
    labelAt(@"PAUSED",734,17,66,technical(12),amber());
    if (!self.service.length) return;
    [self paintPipe];
    if (self.page) [self paintPage]; else [self paintModels];
    [card() setFill]; NSRectFill(NSMakeRect(0,605,888,61));
    lineAt(0,605,888,605,edge(),1);
}
- (InstrumentMenu *)menu:(NSArray *)items at:(NSRect)r name:(NSString *)label {
    InstrumentMenu *menu=[[InstrumentMenu alloc] initWithFrame:r pullsDown:NO];
    menu.bordered=NO;
    [menu addItemsWithTitles:items];
    [menu setAccessibilityLabel:label];
    menu.target=self; menu.action=@selector(update:);
    [self.body addSubview:menu];
    return menu;
}
- (NSTextField *)field:(NSString *)label rect:(NSRect)r secret:(BOOL)secret {
    NSTextField *f=secret?[[NSSecureTextField alloc] initWithFrame:r]:[[NSTextField alloc] initWithFrame:r];
    f.bordered=NO; f.bezeled=NO; f.drawsBackground=NO;
    f.font=technical(13); f.delegate=self;
    [f setAccessibilityLabel:label];
    [self.body addSubview:f];
    return f;
}
- (InstrumentKey *)toggle:(NSString *)label x:(CGFloat)x y:(CGFloat)y {
    InstrumentKey *b=instrument(self.body,NSMakeRect(x,y,42,26),label,SwitchFace,self,@selector(update:));
    return b;
}
- (void)build {
    NSWindow *w=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,888,666)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
    self.window=w;
    w.title=@"Airstep   /   控制舱"; w.releasedWhenClosed=NO; w.delegate=self;
    w.titlebarSeparatorStyle=NSTitlebarSeparatorStyleNone;
    w.titlebarAppearsTransparent=YES;
    self.body=[[InstrumentSurface alloc] initWithFrame:NSMakeRect(0,0,888,666)];
    __weak AirSettings *owner=self;
    self.body.paint=^(NSRect bounds){ [owner paint:bounds]; };
    NSRect visible=NSScreen.mainScreen.visibleFrame;
    CGFloat width=MIN(888,visible.size.width-12),height=MIN(666,visible.size.height-50);
    if (width<888 || height<666) {
        NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(0,0,width,height)];
        scroll.hasVerticalScroller=height<666; scroll.hasHorizontalScroller=width<888;
        scroll.scrollerStyle=NSScrollerStyleOverlay; scroll.documentView=self.body;
        w.contentView=scroll; [w setContentSize:scroll.frame.size];
    } else w.contentView=self.body;
    [w center];
    NSMutableArray *tabs=NSMutableArray.array;
    for (int i=0;i<4;i++) {
        InstrumentKey *k=instrument(self.body,NSMakeRect(201+i*116,0,112,54),
            @[@"模型与语音",@"执行与护栏",@"系统权限",@"快捷键"][i],TabFace,self,@selector(pageChanged:));
        k.tag=i; [tabs addObject:k];
    }
    self.tabs=tabs;
    self.theme=instrument(self.body,NSMakeRect(819,11,36,32),@"",KeyFace,self,@selector(themeChanged:));
    self.detach=instrument(self.body,NSMakeRect(737,99,107,32),@"切断连接",KeyFace,self,@selector(disconnect:));
    self.detach.symbol=@"bolt.slash";
    self.routes=@[instrument(self.body,NSMakeRect(259,188,56,28),@"本机",ChipFace,self,@selector(route:)),
                  instrument(self.body,NSMakeRect(319,188,56,28),@"外部",ChipFace,self,@selector(route:))];
    self.routes.firstObject.tag=0;
    self.routes.lastObject.tag=1;
    self.ids=@[@"local",@"codex",@"realtime",@"openai",@"anthropic",@"gemini",@"qwen",@"openrouter",@"custom",
        @"gemini-live",@"gemini-duplex",@"qwen-live",@"doubao-live",@"minicpm-live",@"minicpm-video"];
    self.provider=[self menu:@[@"本机视觉服务",@"Codex CLI",@"OpenAI Realtime · 实时音画",
        @"OpenAI",@"Anthropic",@"Google Gemini",@"通义千问 · 国际",@"OpenRouter",@"自定义兼容服务",
        @"Google Gemini Live · 实时音画",@"Google Gemini Live Duplex · 实时音画",
        @"千问 Qwen3.8 Omni Flash Realtime · 北京",@"豆包 Seed Realtime · 实时音画",
        @"MiniCPM-o 4.5 · 本机多模态会话",@"MiniCPM-o 4.5 · 本机视频流"] at:NSMakeRect(133,225,351,36) name:@"模型服务"];
    self.provider.action=@selector(select:);
    self.model=[self field:@"模型名称" rect:NSMakeRect(143,279,331,21) secret:NO];
    self.port=[self field:@"本机端口" rect:NSMakeRect(246,324,90,21) secret:NO];
    self.apiKey=(NSSecureTextField *)[self field:@"API Key" rect:NSMakeRect(143,324,328,21) secret:YES];
    self.probe=instrument(self.body,NSMakeRect(355,315,129,36),@"检测连接",KeyFace,self,@selector(probeLocal:));
    self.probe.symbol=@"waveform.path.ecg";
    NSMutableArray *presets=NSMutableArray.array;
    for (int i=0;i<3;i++) {
        InstrumentKey *k=instrument(self.body,NSMakeRect(40+150*i,362,143,29),
            @[@"Ollama  11434",@"LM Studio  1234",@"MLX  8080"][i],ChipFace,self,@selector(preset:));
        k.tag=(NSInteger[]){11434,1234,8080}[i]; [presets addObject:k];
    }
    self.presets=presets;
    self.language=[self menu:@[@"普通话 · 设备端识别",@"English (US) · On device"] at:NSMakeRect(620,225,228,36) name:@"听写语言"];
    self.trigger=[self menu:@[@"唤醒词",@"直接说话 · 无需唤醒",@"按住说话"] at:NSMakeRect(620,270,228,36) name:@"触发方式"];
    self.scope=[self menu:@[@"仅聚焦应用",@"鼠标所在显示器全屏"] at:NSMakeRect(324,533,240,32) name:@"画面共享范围"];
    self.consent=[self toggle:@"允许传输语音转写" x:245 y:498];
    self.images=[self toggle:@"允许传输视觉画面" x:520 y:498];
    self.audio=[self toggle:@"允许传输麦克风原声" x:795 y:498];
    self.discard=[self toggle:@"任务结束后清除本机截图" x:795 y:498];
    self.only=instrument(self.body,NSMakeRect(602,534,228,30),@"只发送决策图",SwitchFace,self,@selector(update:));
    self.guide=[self toggle:@"仅引导，不执行" x:797 y:264];
    self.compact=[self toggle:@"精简悬浮标识" x:797 y:342];
    self.guardTime=[self menu:@[@"15 秒",@"3 秒"] at:NSMakeRect(708,417,134,34) name:@"删除确认时限"];
    self.permissions=instrument(self.body,NSMakeRect(641,192,202,35),@"打开系统隐私设置",KeyFace,self,@selector(openPrivacy:));
    self.permissions.symbol=@"arrow.up.right.square";
    NSMutableArray *accessKeys=NSMutableArray.array;
    for (NSInteger i=2;i<=4;i++) {
        InstrumentKey *b=instrument(self.body,NSMakeRect(604,255+i*66,122,34),
            @"前往授权",KeyFace,self,@selector(requestAccess:));
        b.tag=i;
        [b setAccessibilityLabel:@[@"允许屏幕录制",@"允许辅助功能",@"允许输入监控"][i-2]];
        [accessKeys addObject:b];
    }
    self.accessKeys=accessKeys;
    self.listen=instrument(self.body,NSMakeRect(24,619,219,32),@"应用后恢复监听",SwitchFace,self,@selector(update:));
    self.status=[NSTextField wrappingLabelWithString:@""];
    self.status.frame=NSMakeRect(237,625,331,36);
    self.status.font=[NSFont systemFontOfSize:12]; self.status.maximumNumberOfLines=2;
    [self.body addSubview:self.status];
    InstrumentKey *cancel=instrument(self.body,NSMakeRect(584,617,87,37),@"取消",KeyFace,w,@selector(performClose:));
    cancel.keyEquivalent=@"\e";
    self.save=instrument(self.body,NSMakeRect(683,617,183,37),@"应用配置",PrimaryFace,self,@selector(apply:));
    self.save.keyEquivalent=@"\r";
    self.save.symbol=@"arrow.turn.down.left";
    if (!NSApp.mainMenu) {
        NSMenu *bar = [NSMenu new];
        NSMenuItem *edit = [bar addItemWithTitle:@"编辑" action:NULL keyEquivalent:@""];
        NSMenu *menu = [[NSMenu alloc] initWithTitle:@"编辑"];
        [menu addItemWithTitle:@"剪切" action:@selector(cut:) keyEquivalent:@"x"];
        [menu addItemWithTitle:@"复制" action:@selector(copy:) keyEquivalent:@"c"];
        [menu addItemWithTitle:@"粘贴" action:@selector(paste:) keyEquivalent:@"v"];
        [menu addItemWithTitle:@"全选" action:@selector(selectAll:) keyEquivalent:@"a"];
        edit.submenu = menu;
        NSApp.mainMenu = bar;
    }
}
- (void)requestAccess:(InstrumentKey *)sender {
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
    if (self.page!=2 || self.busy || !self.window.visible) return;
    NSString *pane;
    switch (sender.tag) {
        case 2:
            pane=@"ScreenCapture";
            if (!CGPreflightScreenCaptureAccess()) CGRequestScreenCaptureAccess();
            break;
        case 3:
            pane=@"Accessibility";
            if (!AXIsProcessTrusted())
                AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)@{(__bridge id)kAXTrustedCheckOptionPrompt:@YES});
            break;
        case 4:
            pane=@"ListenEvent";
            if (!CGPreflightListenEventAccess()) CGRequestListenEventAccess();
            break;
        default: return;
    }
    NSString *url=[@"x-apple.systempreferences:com.apple.preference.security?Privacy_" stringByAppendingString:pane];
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:url]];
    self.status.stringValue=@"请选择 /Applications/Airstep.app，按系统提示重启。";
    self.body.needsDisplay=YES;
#endif
}
- (void)openPrivacy:(id)sender {
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy"]];
}
- (void)windowDidBecomeKey:(NSNotification *)note { self.body.needsDisplay=YES; }
- (void)pageChanged:(InstrumentKey *)sender { if (!self.busy) { self.page=sender.tag; [self update:nil]; } }
- (void)themeChanged:(id)sender {
    if (sender) {
        ceramic=!ceramic;
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
        [NSUserDefaults.standardUserDefaults setBool:ceramic forKey:@"ceramicConsole"];
#endif
    }
    self.window.appearance=[NSAppearance appearanceNamed:ceramic?NSAppearanceNameAqua:NSAppearanceNameDarkAqua];
    self.window.backgroundColor=card();
    self.theme.symbol=ceramic?@"moon.stars":@"sun.max";
    self.theme.toolTip=ceramic?@"切换到深空碳黑":@"切换到暖陶纸白";
    [self.theme setAccessibilityLabel:self.theme.toolTip];
    for (NSTextField *f in @[self.model,self.port,self.apiKey]) f.textColor=ink();
    self.status.textColor=muted();
    refreshViews(self.body);
    panel.message.textColor=ink();
    panel.bubble.contentView.needsDisplay=YES;
    panel.companion.needsDisplay=YES;
    refreshViews(panel.guard.contentView);
    refreshViews(panel.bar.contentView);
}
- (void)update:(id)sender {
    BOOL main=self.page==0,local=self.local,mini=self.mini,live=self.live;
    for (InstrumentKey *k in self.tabs) k.selected=k.tag==self.page;
    for (InstrumentKey *k in self.routes) {
        k.hidden=!main;
        k.selected=k.tag==!(local || mini);
    }
    for (InstrumentKey *k in self.presets) {
        k.hidden=!main || !local; k.selected=self.port.integerValue==k.tag;
    }
    for (NSView *v in @[self.provider,self.model,self.language,self.trigger,self.consent,self.images,self.scope])
        v.hidden=!main;
    self.port.hidden=!main || !(local || mini);
    self.probe.hidden=!main || !local;
    self.apiKey.hidden=!main || mini || self.provider.indexOfSelectedItem<2;
    self.audio.hidden=self.only.hidden=!main || !live;
    self.guide.hidden=self.compact.hidden=self.guardTime.hidden=self.page!=1;
    self.discard.hidden=self.page!=1 && (!main || live);
    self.discard.frame=NSMakeRect(self.page==1 ? 797:795,498,42,26);
    self.permissions.hidden=self.page!=2;
    for (InstrumentKey *b in self.accessKeys) b.hidden=self.page!=2;
    BOOL wasUnlinked=self.unlinked;
    self.unlinked=local && !self.model.stringValue.length && !self.port.stringValue.length;
    if (self.unlinked || (local && wasUnlinked))
        self.images.state=self.consent.state=self.unlinked?NSControlStateValueOff:NSControlStateValueOn;
    self.images.enabled=self.consent.enabled=!self.unlinked;
    self.audio.enabled=live;
    self.scope.enabled=!self.unlinked && self.images.state;
    self.only.enabled=self.audio.state;
    self.detach.enabled=!self.busy && !self.disconnecting && (panel.remembered.length || [panel.mode hasPrefix:@"Computer Use"]);
    self.detach.title=self.detach.enabled?@"切断连接":@"未连接";
    self.detach.accessibilityLabel=self.detach.title;
    self.save.enabled=!self.busy && self.service.length;
    self.listen.enabled=!panel.noMic && !self.unlinked && !panel.locked;

    self.trigger.itemArray[1].enabled=YES;
    self.trigger.itemArray[2].enabled=pushKey!=NULL;
    BOOL ptt=self.trigger.indexOfSelectedItem==2;
    self.listen.hidden=ptt;
    self.save.title=ptt?@"应用按住说话":self.listen.state && self.listen.enabled ? @"应用并启动监听" : @"应用配置";
    self.save.accessibilityLabel=self.save.title;
    if (sender) {
        self.status.stringValue=self.unlinked?@"填入本机端口与模型，或选择外部服务。":
            self.ready?@"应用后记住共享选择，重启时暂停监听。":@"共享开关需单独允许，应用时生效。";
        self.status.textColor=muted();
    }
    refreshViews(self.body);
}
- (void)resetProbe {
    self.revision++;
    [self.check cancel]; self.check=nil;
    self.probe.enabled=YES; self.diagnosis=nil; self.probe.toolTip=nil;
}
- (void)controlTextDidChange:(NSNotification *)note {
    if (note.object==self.model && [self.service isEqual:@"qwen-live"]) {
        self.consent.state=self.images.state=self.audio.state=NSControlStateValueOff;
        self.apiKey.stringValue=@"";
    }
    [self resetProbe]; [self update:note.object];
}
- (void)preset:(InstrumentKey *)key {
    self.port.stringValue=@(key.tag).stringValue;
    [self resetProbe]; [self update:key];
}
- (void)route:(InstrumentKey *)key {
    if (key.selected || self.busy) return;
    [self.provider selectItemAtIndex:key.tag];
    [self select:key];
}
- (void)select:(id)sender {
    if (sender==self.provider && [self.selectedService isEqual:self.service]) return;
    self.selectedService=self.service;
    [self resetProbe];
    self.consent.state=self.images.state=self.local?NSControlStateValueOn:NSControlStateValueOff;
    self.audio.state=NSControlStateValueOff;
    self.only.state=decisionPicturesOnly;
    self.apiKey.stringValue=@"";
    self.apiKey.placeholderString=@"留空复用钥匙串密钥，填写新值替换";
    self.port.stringValue=@""; self.port.placeholderString=@"端口";
    NSDictionary *names=@{@"realtime":@"gpt-realtime-2.1",@"gemini-live":@"gemini-live-1",
        @"gemini-duplex":@"gemini-live-duplex-1",@"doubao-live":@"Doubao-Seed-Realtime-1.0",
        @"minicpm-live":@"MiniCPM-o 4.5",@"minicpm-video":@"MiniCPM-o 4.5"};
    self.model.enabled=!names[self.service];
    self.model.stringValue=names[self.service] ?: @"";
    BOOL qwen=[self.service isEqual:@"qwen-live"];
    [self.model setAccessibilityLabel:qwen?@"业务空间 ID":@"模型名称"];
    self.model.placeholderString=qwen?@"北京地域 Workspace ID，不含域名":
        [self.service isEqual:@"codex"]?@"留空使用账户默认模型":self.local?@"输入本机视觉模型名称":@"支持图像的模型名称";
    [self.trigger.menu setAutoenablesItems:NO];
    [self update:sender];
}
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task willPerformHTTPRedirection:(NSHTTPURLResponse *)res
    newRequest:(NSURLRequest *)request completionHandler:(void (^)(NSURLRequest *))completion { completion(nil); }
- (void)probeLocal:(id)sender {
    [self resetProbe];
    NSInteger port=self.port.integerValue;
    if (port<1 || port>65535 || ![self.port.stringValue isEqual:@(port).stringValue]) {
        self.diagnosis=@"请先填写 1 至 65535 之间的本机端口。"; self.body.needsDisplay=YES; return;
    }
    if (!self.session) {
        NSURLSessionConfiguration *c=NSURLSessionConfiguration.ephemeralSessionConfiguration;
        c.timeoutIntervalForRequest=3; c.timeoutIntervalForResource=4;
        c.HTTPShouldSetCookies=NO; c.connectionProxyDictionary=@{};
        c.URLCredentialStorage=nil; c.URLCache=nil;
        self.session=[NSURLSession sessionWithConfiguration:c delegate:self delegateQueue:NSOperationQueue.mainQueue];
    }
    self.probe.enabled=NO;
    self.diagnosis=@"正在读取本机模型列表…"; self.body.needsDisplay=YES;
    NSUInteger token=self.revision;
    double start=uptime();
    NSURL *url=[NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%ld/v1/models",(long)port]];
    self.check=[self.session dataTaskWithURL:url completionHandler:^(NSData *data,NSURLResponse *response,NSError *error) {
        if (token!=self.revision) return;
        self.probe.enabled=YES; self.check=nil;
        id result=(!error && [(NSHTTPURLResponse *)response statusCode]==200 && data.length && data.length<=1048576)
            ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
        id rows=[result isKindOfClass:NSDictionary.class]?result[@"data"]:nil;
        NSMutableArray *names=NSMutableArray.array;
        if ([rows isKindOfClass:NSArray.class]) for (id row in rows) {
            id name=[row isKindOfClass:NSDictionary.class]?row[@"id"]:nil;
            if ([name isKindOfClass:NSString.class] && [name length] && [name length]<=128 &&
                [name rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location==NSNotFound &&
                ![name containsString:@"|"]) [names addObject:name];
        }
        if (names.count==1 && !self.model.stringValue.length) self.model.stringValue=names[0];
        NSString *state=!names.count ? @"未找到可用模型列表" : !self.model.stringValue.length ?
            [NSString stringWithFormat:@"可选 %@",names.firstObject] :
            [names containsObject:self.model.stringValue]?@"已找到模型，视觉能力待验证":@"列表中没有此模型";
        self.diagnosis=error?@"连接失败，请检查端口和本机服务。":
            [NSString stringWithFormat:@"%.0f ms  ·  %@",(uptime()-start)*1000,state];
        self.probe.toolTip=[names componentsJoinedByString:@"\n"];
        [self update:nil];
    }];
    [self.check resume];
}
- (void)present:(NSArray *)parts {
    if (parts.count!=6 && parts.count!=10) return;
    if (!self.window) [self build];
    restoreOptions(parts);
    [self thaw];
    self.version=parts[0]; self.busy=self.disconnecting=NO;
    self.page=0;
    NSUInteger i=[self.ids indexOfObject:parts[1]];
    [self.provider selectItemAtIndex:i==NSNotFound ? 0:i];
    [self select:nil];
    if (i!=NSNotFound) self.model.stringValue=parts[2];
    self.port.stringValue=parts[3];
    if (parts.count==10 && i!=NSNotFound) {
        self.images.state=[parts[6] integerValue];
        self.consent.state=[parts[7] integerValue];
        self.audio.state=[parts[8] integerValue];
    }
    [self.language selectItemAtIndex:[panel.voice.language isEqual:@"en-US"]?1:0];
    [self.trigger selectItemAtIndex:panel.triggerMode];
    [self.scope selectItemAtIndex:panel.screen.appOnly?0:1];
    [self.guardTime selectItemAtIndex:panel.shortGuard?1:0];
    self.guide.state=panel.guide;
    self.compact.state=panel.compact;
    self.discard.state=panel.discard;
    self.listen.state=panel.noMic ? NSControlStateValueOff : NSControlStateValueOn;
    self.status.stringValue=parts.count==10 ? @"已恢复配置和共享选择。密钥留空复用，重启后手动监听。" :
        @"设置期间暂停监听。应用后记住共享选择。";
    [self themeChanged:nil];
    [self update:nil];
    [self.window makeKeyAndOrderFront:nil];
    [self.window makeFirstResponder:nil];
    [NSApp activateIgnoringOtherApps:YES];
}
- (void)disconnect:(id)sender {
    if (self.busy) return;
    [self resetProbe];
    self.disconnecting=YES;
    self.apiKey.stringValue=@"";
    [self apply:sender];
}
- (void)thaw {
    for (NSControl *control in self.frozen) control.enabled=YES;
    self.frozen=nil;
}
- (void)fail:(NSString *)reason {
    [self thaw];
    if ([reason hasPrefix:@"服务地址或工作空间已变化"]) {
        self.consent.state=self.images.state=self.audio.state=NSControlStateValueOff;
    }
    self.busy=self.disconnecting=NO;
    self.status.textColor=signalRed(); self.status.stringValue=reason;
    [self update:nil];
}
- (void)apply:(id)sender {
    if (self.busy) return;
    [self.window makeFirstResponder:nil];
    [self resetProbe];
    [self update:nil];
    BOOL cut=self.disconnecting;
    if (!cut && !self.service.length) { [self fail:@"请选择模型服务。"]; return; }
    if (!cut && !self.unlinked && (!self.images.state || !self.consent.state)) {
        [self fail:@"请确认允许传输语音转写和视觉画面。"]; return;
    }
    if (!cut && self.live && !self.audio.state) {
        [self fail:@"实时服务需要另行允许原始语音和画面。"]; return;
    }
    NSArray *fields=cut ? @[self.version,@"local",@"",@"",@"",@"",@"0",@"0",@"0"] :
        @[self.version,self.service,self.model.stringValue,self.port.stringValue,@"",@"",
          self.images.state?@"1":@"0",self.consent.state?@"1":@"0",self.audio.state?@"1":@"0"];
    NSString *form=[fields componentsJoinedByString:@"|"];
    NSString *secret=self.apiKey.stringValue;
    if ([form rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location!=NSNotFound ||
        [secret rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location!=NSNotFound ||
        [form componentsSeparatedByString:@"|"].count!=9) {
        [self fail:@"请移除换行、竖线或控制字符。"]; return;
    }
    self.pendingOnly=self.only.state==NSControlStateValueOn;
    form=[form stringByAppendingFormat:@"|%ld%ld%ld%d%d%d%d",
        (long)self.trigger.indexOfSelectedItem,(long)self.scope.indexOfSelectedItem,
        (long)self.guardTime.indexOfSelectedItem,(int)self.compact.state,(int)self.guide.state,
        (int)self.discard.state,(int)self.pendingOnly];
    self.pendingLanguage=self.language.indexOfSelectedItem==1?@"en-US":@"zh-CN";
    self.busy=YES;
    self.status.stringValue=cut?@"正在切断连接…":@"正在检查并应用设置…";
    self.status.textColor=muted(); self.apiKey.stringValue=@"";
    [self update:nil];
    NSMutableArray *active=NSMutableArray.array;
    for (NSControl *control in self.body.subviews) {
        if ([control isKindOfClass:NSControl.class] && control.enabled) {
            control.enabled=NO;
            [active addObject:control];
        }
    }
    self.frozen=active;
    panel.send(Configure,[NSString stringWithFormat:@"%@\t%@",form,secret].UTF8String);
}
- (BOOL)windowShouldClose:(NSWindow *)sender { return !self.busy; }
- (void)windowWillClose:(NSNotification *)notification {
    [self resetProbe];
    self.apiKey.stringValue=@"";
    [panel caption:@"已暂停 · 菜单栏可恢复监听"];
}
- (void)saved {
    if (!self.busy) return;
    [self thaw];
    self.busy=NO;
    if (self.disconnecting) {
        self.disconnecting=NO;
        panel.send(Full,NULL);
        return;
    }
    decisionPicturesOnly=self.pendingOnly;
    if (![self.pendingLanguage isEqual:panel.voice.language]) {
        panel.voice.language=self.pendingLanguage;
#if !defined(AIR_VIEW_TEST) && !defined(AIR_E2E_TEST)
        [NSUserDefaults.standardUserDefaults setObject:panel.voice.language forKey:@"spokenLanguage"];
#endif
    }
    panel.screen.appOnly=self.scope.indexOfSelectedItem==0;
    panel.triggerMode=self.trigger.indexOfSelectedItem;
    panel.shortGuard=self.guardTime.indexOfSelectedItem==1;
    panel.compact=self.compact.state; panel.guide=self.guide.state;
    panel.discard=self.discard.state;
    BOOL start=self.listen.enabled && self.listen.state && !panel.locked;
    [self.window close];
    if (start && panel.triggerMode!=2) [panel resume];
    [panel caption:panel.triggerMode==2?@"按住 ⌃⌥ 空格说话":start?@"已应用配置":@"已应用 · 已暂停监听"];
}
@end

void air_settings(const char *type, const char *value) {
    NSString *kind=[NSString stringWithUTF8String:type];
    NSString *data=[NSString stringWithUTF8String:value];
    if ([kind isEqual:@"available"]) {
        restoreOptions([data componentsSeparatedByString:@"|"]);
    } else if ([kind isEqual:@"resumed"] || [kind isEqual:@"listen"]) {
        panel.remembered=nil;
        [panel startListening];
    } else if ([kind isEqual:@"settings"]) {
        if (!preferences) preferences=AirSettings.new;
        [preferences present:[data componentsSeparatedByString:@"|"]];
    } else if ([kind isEqual:@"invalid"]) {
        if ([data hasPrefix:@"服务地址或工作空间已变化"]) panel.remembered=nil;
        [preferences fail:data];
    }
    else if ([kind isEqual:@"saved"]) { panel.remembered=nil; [preferences saved]; }
}
