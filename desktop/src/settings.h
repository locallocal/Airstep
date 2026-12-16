// A transient, native preferences window. No credentials or grants on disk.
@interface AirSettings : NSObject <NSWindowDelegate>
@property(strong) NSWindow *window;
@property(strong) NSPopUpButton *provider, *language;
@property(strong) NSTextField *model, *port, *detail, *status;
@property(strong) NSButton *consent, *images, *audio, *save;
@property(copy) NSArray<NSString *> *ids;
@property(copy) NSString *version;
@end
static AirSettings *preferences;

@implementation AirSettings
- (NSTextField *)label:(NSString *)text rect:(NSRect)frame size:(CGFloat)size bold:(BOOL)bold {
    NSTextField *label = [NSTextField wrappingLabelWithString:text];
    label.frame = frame;
    label.font = [NSFont systemFontOfSize:size weight:bold ? NSFontWeightSemibold : NSFontWeightRegular];
    label.textColor = bold ? NSColor.labelColor : NSColor.secondaryLabelColor;
    [self.window.contentView addSubview:label];
    return label;
}
- (NSTextField *)field:(NSString *)placeholder rect:(NSRect)rect {
    NSTextField *field = [[NSTextField alloc] initWithFrame:rect];
    field.placeholderString = placeholder;
    field.bezelStyle = NSTextFieldRoundedBezel;
    [self.window.contentView addSubview:field];
    return field;
}
- (NSButton *)check:(NSString *)title y:(NSInteger)y {
    NSButton *check = [NSButton checkboxWithTitle:title target:nil action:NULL];
    check.frame = NSMakeRect(29,y,494,22);
    [self.window.contentView addSubview:check];
    return check;
}
- (void)build {
    NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,552,502)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
    self.window = w;
    w.title = @"Airstep 设置";
    w.releasedWhenClosed = NO;
    w.delegate = self;
    [w center];
    NSView *body = w.contentView;
    NSString *path = [NSBundle.mainBundle pathForResource:@"Airstep" ofType:@"png"];
    NSImage *icon = [[NSImage alloc] initWithContentsOfFile:path ?: @"assets/Airstep.png"];
    NSImageView *logo = [NSImageView imageViewWithImage:icon ?: mark()];
    logo.frame = NSMakeRect(25,421,55,55);
    [body addSubview:logo];
    [self label:@"模型与语音" rect:NSMakeRect(93,448,420,27) size:20 bold:YES];
    [self label:@"设置期间暂停监听。服务与共享选择仅本次运行有效。" rect:NSMakeRect(94,422,435,22) size:13 bold:NO];
    self.ids = @[@"local",@"codex",@"realtime",@"openai",@"anthropic",@"gemini",@"qwen",@"openrouter",@"custom"];
    self.provider = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(142,362,383,32)];
    [self.provider addItemsWithTitles:@[@"本机视觉服务",@"Codex CLI",@"OpenAI Realtime · 实时音画",
        @"OpenAI",@"Anthropic",@"Google Gemini",@"通义千问 · 国际",@"OpenRouter",@"自定义兼容服务"]];
    self.provider.target = self;
    self.provider.action = @selector(select:);
    [body addSubview:self.provider];
    [self label:@"视觉服务" rect:NSMakeRect(30,367,110,22) size:13 bold:YES];
    [self label:@"模型名称" rect:NSMakeRect(30,324,110,22) size:13 bold:YES];
    self.model = [self field:@"模型名称" rect:NSMakeRect(145,321,257,26)];
    self.port = [self field:@"本机端口" rect:NSMakeRect(410,321,111,26)];
    [self label:@"听写语言" rect:NSMakeRect(30,280,110,22) size:13 bold:YES];
    self.language = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(142,274,383,32)];
    [self.language addItemsWithTitles:@[@"普通话 · 设备端识别",@"English (US) · On device"]];
    [body addSubview:self.language];
    NSBox *divider = [[NSBox alloc] initWithFrame:NSMakeRect(30,253,492,1)];
    divider.boxType = NSBoxSeparator;
    [body addSubview:divider];
    [self label:@"数据共享" rect:NSMakeRect(30,213,100,23) size:14 bold:YES];
    self.detail = [self label:@"" rect:NSMakeRect(145,192,380,46) size:12 bold:NO];
    self.consent = [self check:@"允许将以“助手”或“Airstep”开头的语音转写交给所选服务" y:162];
    self.images = [self check:@"允许发送鼠标所在显示器的全屏画面，可能包含私密信息" y:131];
    self.audio = [self check:@"允许发送麦克风原声，含唤醒前最多 0.6 秒，以及变化画面" y:100];
    self.status = [self label:@"" rect:NSMakeRect(30,14,318,65) size:12 bold:NO];
    NSButton *cancel = [NSButton buttonWithTitle:@"取消" target:w action:@selector(performClose:)];
    cancel.frame = NSMakeRect(354,27,80,33);
    cancel.keyEquivalent = @"\e";
    [body addSubview:cancel];
    self.save = [NSButton buttonWithTitle:@"保存" target:self action:@selector(apply:)];
    self.save.frame = NSMakeRect(437,27,88,33);
    self.save.keyEquivalent = @"\r";
    [body addSubview:self.save];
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
- (void)select:(id)sender {
    NSInteger i = self.provider.indexOfSelectedItem;
    if (i<0) return;
    BOOL local = i==0, live = i==2;
    self.consent.state = self.images.state = self.audio.state = NSControlStateValueOff;
    self.images.enabled = self.consent.enabled = !local;
    self.audio.hidden = !live;
    self.audio.enabled = live;
    self.port.hidden = !local;
    self.model.frame = NSMakeRect(145,321,local ? 257 : 376,26);
    self.port.enabled = local;
    self.model.enabled = !live;
    self.model.stringValue = live ? @"gpt-realtime-2.1" : @"";
    self.port.stringValue = @"";
    self.model.placeholderString = i==1 ? @"留空使用账户默认模型" : @"支持图片的模型名称";
    self.detail.stringValue = @[@"仅连接 127.0.0.1，发送转写和全屏画面。两项均留空可断开模型。",
        @"通过本机已登录的 Codex 发送图片和转写。使用账户额度，不发送麦克风录音。",
        @"api.openai.com · 使用已有 OPENAI_API_KEY。唤醒后持续传输，按量计费。",
        @"api.openai.com · OPENAI_API_KEY",@"api.anthropic.com · ANTHROPIC_API_KEY",
        @"generativelanguage.googleapis.com · GEMINI_API_KEY",@"dashscope-intl.aliyuncs.com · DASHSCOPE_API_KEY",
        @"openrouter.ai · OPENROUTER_API_KEY",@"使用启动环境中指定的 AIRSTEP_API_BASE 和 AIRSTEP_API_KEY。"][i];
    self.status.stringValue = @"保存后请从菜单栏恢复监听。";
    self.status.textColor = NSColor.secondaryLabelColor;
}
- (void)present:(NSArray *)parts {
    if (parts.count!=6) return;
    if (!self.window) [self build];
    self.version = parts[0];
    NSUInteger i = [self.ids indexOfObject:parts[1]];
    [self.provider selectItemAtIndex:i==NSNotFound ? 0 : i];
    [self select:nil];
    if (i!=NSNotFound) self.model.stringValue = parts[2];
    self.port.stringValue = parts[3];
    [self.language selectItemAtIndex:[panel.voice.language isEqual:@"en-US"] ? 1 : 0];
    self.save.enabled = YES;
    [self.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}
- (void)apply:(id)sender {
    NSInteger i = self.provider.indexOfSelectedItem;
    NSArray *fields = @[self.version,self.ids[i],self.model.stringValue,self.port.stringValue,@"",@"",
        self.images.state ? @"1":@"0",self.consent.state ? @"1":@"0",self.audio.state ? @"1":@"0"];
    self.save.enabled = NO;
    panel.send(Configure, [fields componentsJoinedByString:@"|"].UTF8String);
}
- (void)windowWillClose:(NSNotification *)notification {
    [panel caption:@"已暂停 · 菜单栏 A 可恢复监听"];
}
@end

void air_settings(const char *type, const char *value) {
    NSString *kind = [NSString stringWithUTF8String:type];
    NSString *data = [NSString stringWithUTF8String:value];
    if ([kind isEqual:@"settings"]) {
        if (!preferences) preferences = [AirSettings new];
        [preferences present:[data componentsSeparatedByString:@"|"]];
    } else if ([kind isEqual:@"invalid"]) {
        preferences.status.textColor = NSColor.systemRedColor;
        preferences.status.stringValue = data;
        preferences.save.enabled = YES;
    } else if ([kind isEqual:@"saved"]) {
        NSString *language = preferences.language.indexOfSelectedItem==1 ? @"en-US" : @"zh-CN";
        if (![language isEqual:panel.voice.language]) {
            panel.voice.language = language;
            [NSUserDefaults.standardUserDefaults setObject:language forKey:@"spokenLanguage"];
        }
        [preferences.window close];
        [panel caption:@"已保存 · 菜单栏 A 可恢复监听"];
    }
}
