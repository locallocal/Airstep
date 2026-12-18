// Keys are write-only in this form. Sharing consent stays process-local.
@interface AirSettings : NSObject <NSWindowDelegate>
@property(strong) NSWindow *window;
@property(strong) NSPopUpButton *provider, *language;
@property(strong) NSTextField *model, *port, *detail, *status, *keyLabel, *hint, *modelLabel;
@property(strong) NSSecureTextField *apiKey;
@property(strong) NSButton *consent, *images, *audio, *save, *only;
@property(copy) NSArray<NSString *> *ids;
@property(copy) NSString *version;
@property BOOL pendingOnly;
@property(copy) NSString *pendingLanguage;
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
    NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,552,580)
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
    logo.frame = NSMakeRect(25,499,55,55);
    [body addSubview:logo];
    [self label:@"模型与语音" rect:NSMakeRect(93,526,420,27) size:20 bold:YES];
    [self label:@"设置期间暂停监听。服务与共享选择仅本次运行有效。" rect:NSMakeRect(94,500,435,22) size:13 bold:NO];
    self.ids = @[@"local",@"codex",@"realtime",@"openai",@"anthropic",@"gemini",@"qwen",@"openrouter",@"custom",
        @"gemini-live",@"gemini-duplex",@"qwen-live",@"doubao-live",@"minicpm-live",@"minicpm-video"];
    self.provider = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(142,440,383,32)];
    [self.provider addItemsWithTitles:@[@"本机视觉服务",@"Codex CLI",@"OpenAI Realtime · 实时音画",
        @"OpenAI",@"Anthropic",@"Google Gemini",@"通义千问 · 国际",@"OpenRouter",@"自定义兼容服务",
        @"Google Gemini Live · 实时音画",@"Google Gemini Live Duplex · 实时音画",
        @"千问 Qwen3.8 Omni Flash Realtime · 北京",@"豆包 Seed Realtime · 实时音画",
        @"MiniCPM-o 4.5 · 本机多模态会话",@"MiniCPM-o 4.5 · 本机视频流"]];
    self.provider.target = self;
    self.provider.action = @selector(select:);
    [body addSubview:self.provider];
    [self label:@"视觉服务" rect:NSMakeRect(30,445,110,22) size:13 bold:YES];
    self.modelLabel = [self label:@"模型名称" rect:NSMakeRect(30,402,110,22) size:13 bold:YES];
    self.model = [self field:@"模型名称" rect:NSMakeRect(145,399,257,26)];
    self.port = [self field:@"本机端口" rect:NSMakeRect(410,399,111,26)];
    [self label:@"听写语言" rect:NSMakeRect(30,358,110,22) size:13 bold:YES];
    self.language = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(142,352,383,32)];
    [self.language addItemsWithTitles:@[@"普通话 · 设备端识别",@"English (US) · On device"]];
    [body addSubview:self.language];
    self.keyLabel = [self label:@"API Key" rect:NSMakeRect(30,315,110,22) size:13 bold:YES];
    self.apiKey = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(145,311,376,28)];
    self.apiKey.bezelStyle = NSTextFieldRoundedBezel;
    self.apiKey.placeholderString = @"留空复用已存密钥，填写新值可替换";
    [self.apiKey setAccessibilityLabel:@"API Key"];
    [body addSubview:self.apiKey];
    self.hint = [self label:@"" rect:NSMakeRect(147,262,374,43) size:12 bold:NO];
    NSBox *divider = [[NSBox alloc] initWithFrame:NSMakeRect(30,253,492,1)];
    divider.boxType = NSBoxSeparator;
    [body addSubview:divider];
    [self label:@"数据共享" rect:NSMakeRect(30,213,100,23) size:14 bold:YES];
    self.detail = [self label:@"" rect:NSMakeRect(145,192,380,46) size:12 bold:NO];
    self.consent = [self check:@"允许将以“助手”或“Airstep”开头的语音转写交给所选服务" y:168];
    self.images = [self check:@"允许发送鼠标所在显示器的全屏画面，可能包含私密信息" y:138];
    self.audio = [self check:@"允许发送麦克风原声，含唤醒前最多 0.6 秒，以及变化画面" y:108];
    self.only = [self check:@"只发送决策图，关闭后台画面流以节省用量" y:78];
    self.status = [self label:@"" rect:NSMakeRect(30,9,318,46) size:12 bold:NO];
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
    NSString *provider = self.ids[i];
    NSDictionary *models = @{@"realtime":@"gpt-realtime-2.1", @"gemini-live":@"gemini-live-1",
        @"gemini-duplex":@"gemini-live-duplex-1", @"doubao-live":@"Doubao-Seed-Realtime-1.0",
        @"minicpm-live":@"MiniCPM-o 4.5", @"minicpm-video":@"MiniCPM-o 4.5", @"qwen-live":@""};
    BOOL google = [provider hasPrefix:@"gemini"], mini = [provider hasPrefix:@"minicpm-"];
    BOOL qwen = [provider isEqual:@"qwen-live"];
    BOOL local = i==0, live = models[provider]!=nil;
    self.consent.state = self.images.state = self.audio.state = NSControlStateValueOff;
    self.images.enabled = self.consent.enabled = !local;
    self.only.hidden = !live;
    self.only.state = decisionPicturesOnly;
    self.audio.hidden = !live;
    self.audio.enabled = live;
    self.apiKey.stringValue = @"";
    self.apiKey.hidden = self.keyLabel.hidden = i<2 || mini;
    self.hint.stringValue = local ? @"本机服务无需 API Key。" : i==1 ? @"使用 Codex 已有登录，无需 API Key。" :
        mini ? @"仅连接 127.0.0.1。请填写 Realtime Gateway 的端口。" :
        qwen ? @"按北京地域业务空间分别保存密钥，与通义千问国际站分开。" :
        google ? @"保存在 Mac 钥匙串中。Gemini 与 Gemini Live 共用此密钥。" :
        ((i==2 || i==3) ? @"保存在 Mac 钥匙串中。OpenAI 与 Realtime 共用此密钥。" :
          @"保存在 Mac 钥匙串中，仅供所选服务使用。");
    self.port.hidden = !local && !mini;
    self.model.frame = NSMakeRect(145,399,(local || mini) ? 257 : 376,26);
    self.port.enabled = local || mini;
    self.model.enabled = !live || qwen;
    self.modelLabel.stringValue = qwen ? @"业务空间 ID" : @"模型名称";
    self.model.stringValue = models[provider] ?: @"";
    self.port.stringValue = @"";
    self.model.placeholderString = qwen ? @"北京地域 Workspace ID，不含域名" : i==1 ? @"留空使用账户默认模型" : @"支持图片的模型名称";
    self.detail.stringValue = @[@"仅连接 127.0.0.1，发送转写和全屏画面。两项均留空可断开模型。",
        @"通过本机已登录的 Codex 发送图片和转写。使用账户额度，不发送麦克风录音。",
        @"api.openai.com · 唤醒后持续传输音画，按量计费。",
        @"api.openai.com · 使用服务商 API，可能计费",@"api.anthropic.com · 使用服务商 API，可能计费",
        @"generativelanguage.googleapis.com · 使用服务商 API，可能计费",@"dashscope-intl.aliyuncs.com · 使用服务商 API，可能计费",
        @"openrouter.ai · 使用服务商 API，可能计费",@"按 AIRSTEP_API_BASE 地址分别保存密钥。请确认该地址可信。",
        @"generativelanguage.googleapis.com · 唤醒后发送音画，可能计费。",
        @"generativelanguage.googleapis.com · 英语优先，静音也可能计费。",
        @"cn-beijing.maas.aliyuncs.com · 唤醒后发送音画，可能计费。",
        @"openspeech.bytedance.com · 唤醒后发送音画，可能计费。",
        @"按步骤发送音频和画面。请确认本机网关可信并检查其录制设置。",
        @"每步重新连接本机视频流，可能较慢。请检查网关的录制设置。"][i];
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
    NSString *form = [fields componentsJoinedByString:@"|"];
    NSString *secret = self.apiKey.stringValue;
    if ([form rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location!=NSNotFound ||
        [secret rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location!=NSNotFound) {
        self.status.stringValue = @"请移除换行或控制字符。";
        return;
    }
    self.save.enabled = NO;
    self.pendingOnly = self.only.state==NSControlStateValueOn;
    self.pendingLanguage = self.language.indexOfSelectedItem==1 ? @"en-US" : @"zh-CN";
    self.status.stringValue = @"正在检查并保存设置…";
    self.apiKey.stringValue = @"";
    panel.send(Configure,[NSString stringWithFormat:@"%@\t%@",form,secret].UTF8String);
}
- (void)windowWillClose:(NSNotification *)notification {
    self.apiKey.stringValue = @"";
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
        decisionPicturesOnly=preferences.pendingOnly;
        NSString *language = preferences.pendingLanguage;
        if (![language isEqual:panel.voice.language]) {
            panel.voice.language = language;
            [NSUserDefaults.standardUserDefaults setObject:language forKey:@"spokenLanguage"];
        }
        [preferences.window close];
        [panel caption:@"已保存 · 菜单栏 A 可恢复监听"];
    }
}
