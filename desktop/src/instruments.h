// AppKit controls keep their native actions, keyboard navigation and accessibility.
static BOOL ceramic;
static NSColor *tint(unsigned rgb) {
    return [NSColor colorWithSRGBRed:(rgb>>16)/255. green:((rgb>>8)&255)/255. blue:(rgb&255)/255. alpha:1];
}
static NSColor *shell(void) { return tint(ceramic?0xEAE6DE:0x0E1014); }
static NSColor *well(void) { return tint(ceramic?0xDFDAD0:0x12151B); }
static NSColor *card(void) { return tint(ceramic?0xF7F5F0:0x1B1F28); }
static NSColor *ink(void) { return tint(ceramic?0x16181D:0xF2F4F8); }
static NSColor *muted(void) { return tint(ceramic?0x5C616E:0x9CA6B9); }
static NSColor *edge(void) { return tint(ceramic?0xC9C5BD:0x353B46); }
static NSColor *signalRed(void) { return tint(ceramic?0xE54520:0xFF542E); }
static NSColor *lime(void) { return tint(ceramic?0x138444:0x4ADE80); }
static NSColor *cyanInk(void) { return tint(ceramic?0x027FAD:0x38BDF8); }
static NSColor *amber(void) { return tint(ceramic?0xAE5C04:0xF9B339); }
static NSFont *technical(CGFloat size) {
    return [NSFont monospacedSystemFontOfSize:size weight:NSFontWeightMedium];
}
static NSFont *uiFont(CGFloat size) { return [NSFont systemFontOfSize:size weight:NSFontWeightSemibold]; }
static NSBezierPath *plate(NSRect r,CGFloat radius) {
    return [NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius];
}
static void lineAt(CGFloat x,CGFloat y,CGFloat x1,CGFloat y1,NSColor *c,CGFloat width) {
    NSBezierPath *path=NSBezierPath.bezierPath;
    [path moveToPoint:NSMakePoint(x,y)];
    [path lineToPoint:NSMakePoint(x1,y1)];
    path.lineWidth=width;
    [c setStroke]; [path stroke];
}
static void box(NSRect r,CGFloat radius,NSColor *bg,NSColor *border) {
    NSBezierPath *p=plate(NSInsetRect(r,.5,.5),radius);
    if (bg) { [bg setFill]; [p fill]; }
    if (border) { [border setStroke]; [p stroke]; }
}
static void metal(NSRect r,CGFloat radius) {
    NSColor *top=tint(ceramic?0xFFFEF9:0x222731);
    NSBezierPath *p=plate(NSInsetRect(r,.5,.5),radius);
    [[[NSGradient alloc] initWithStartingColor:top endingColor:card()] drawInBezierPath:p angle:90];
    [edge() setStroke]; [p stroke];
    lineAt(r.origin.x+radius,r.origin.y+1,r.origin.x+r.size.width-radius,r.origin.y+1,
           [NSColor.whiteColor colorWithAlphaComponent:ceramic?.8:.09],.6);
}
static void light(CGFloat x,CGFloat y,CGFloat radius,NSColor *color,BOOL on) {
    [NSGraphicsContext saveGraphicsState];
    if (on) {
        NSShadow *glow=NSShadow.new;
        glow.shadowColor=[color colorWithAlphaComponent:.8];
        glow.shadowBlurRadius=radius*2.4;
        glow.shadowOffset=NSZeroSize;
        [glow set];
    }
    [color setFill];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x-radius,y-radius,radius*2,radius*2)] fill];
    [NSGraphicsContext restoreGraphicsState];
}
static void legend(NSString *s, NSRect r, NSFont *font, NSColor *color,NSTextAlignment align) {
    if (!s.length) return;
    NSMutableParagraphStyle *style=NSMutableParagraphStyle.new;
    style.alignment=align; style.lineBreakMode=NSLineBreakByTruncatingTail;
    NSDictionary *attrs=@{NSFontAttributeName:font,NSForegroundColorAttributeName:color,NSParagraphStyleAttributeName:style};
    CGFloat h=ceil([s sizeWithAttributes:attrs].height);
    [s drawInRect:NSMakeRect(r.origin.x,round(NSMidY(r)-h/2),r.size.width,h+1) withAttributes:attrs];
}
static void labelAt(NSString *text,CGFloat x,CGFloat y,CGFloat w,NSFont *font,NSColor *c) {
    legend(text,NSMakeRect(x,y,w,20),font,c,NSTextAlignmentLeft);
}
static void glyph(NSString *name,NSRect rect,NSColor *color) {
    NSImage *img=[NSImage imageWithSystemSymbolName:name accessibilityDescription:nil];
    if (!img) return;
    img=[img imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPaletteColors:@[color]]];
    CGFloat scale=MIN(rect.size.width/img.size.width,rect.size.height/img.size.height);
    NSSize size=NSMakeSize(img.size.width*scale,img.size.height*scale);
    [img drawInRect:NSMakeRect(NSMidX(rect)-size.width/2,NSMidY(rect)-size.height/2,size.width,size.height)
           fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
}
static void steps(NSRect r,NSColor *c,NSColor *beacon) {
    // In flipped views the top step points towards the beacon.
    CGFloat u=r.size.width/32;
    NSBezierPath *p=NSBezierPath.bezierPath;
    for (int i=0;i<3;i++) {
        CGFloat x=r.origin.x+(2+7*i)*u, y=r.origin.y+(22-7*i)*u;
        [p appendBezierPath:plate(NSMakeRect(x,y,8*u,8*u),1.5*u)];
        if (i<2) [p appendBezierPath:plate(NSMakeRect(x+5*u,y-2*u,5*u,5*u),u)];
    }
    [c setFill]; [p fill];
    light(r.origin.x+27*u,r.origin.y+5*u,3.6*u,beacon,YES);
}
static void screw(CGFloat x,CGFloat y) {
    light(x,y,3.2,[ink() colorWithAlphaComponent:.14],NO);
    light(x,y-.45,2.7,well(),NO);
    lineAt(x-1.1,y+.8,x+1.1,y-1.5,edge(),.9);
}
static void paintGrid(NSRect r) {
    [shell() setFill]; NSRectFill(r);
    [[muted() colorWithAlphaComponent:.19] setFill];
    for (CGFloat y=8;y<NSMaxY(r);y+=16)
        for (CGFloat x=8;x<NSMaxX(r);x+=16) NSRectFillUsingOperation(NSMakeRect(x,y,1.1,1.1),NSCompositingOperationSourceOver);
}
typedef NS_ENUM(NSInteger, ButtonFace) { KeyFace,PrimaryFace,TabFace,SwitchFace,LinkFace,KillFace,ChipFace };
@interface InstrumentKey : NSButton
@property ButtonFace face;
@property(copy) NSString *symbol;
@property BOOL selected;
@end
@implementation InstrumentKey
- (BOOL)isFlipped {return YES;}
- (BOOL)acceptsFirstMouse:(NSEvent *)event {return YES;}
- (void)drawRect:(NSRect)dirty {
    NSRect r=self.bounds;
    CGFloat w=r.size.width,h=r.size.height;
    BOOL down=self.highlighted;
    NSColor *c=self.enabled ? ink() : muted();
    if (self.face==SwitchFace) {
        BOOL on=self.state==NSControlStateValueOn;
        NSRect track=NSMakeRect(0,round(h/2)-11,42,22);
        box(track,6,well(),edge());
        NSRect knob=NSInsetRect(track,3,3);
        knob.size.width=18;
        if (on) knob.origin.x+=18;
        NSColor *body=on ? signalRed() : tint(ceramic?0xB5B1A9:0x495060);
        box(knob,4,self.enabled?body:edge(),[NSColor.whiteColor colorWithAlphaComponent:.18]);
        light(NSMidX(knob),NSMidY(knob),2,on?NSColor.whiteColor:well(),on);
        if (w>50) labelAt(self.title,51,h/2-10,w-51,[NSFont systemFontOfSize:13],c);
        return;
    }
    if (self.face==KillFace) {
        box(r,8,tint(0x431D1D),tint(0xF05B4A));
        NSRect key=NSInsetRect(r,5,5);
        box(key,4,tint(down?0x941919:0xDC2626),tint(0xFF6253));
        [NSGraphicsContext saveGraphicsState]; [plate(key,4) addClip];
        for (int i=-h;i<w;i+=6) lineAt(i,h,i+h,0,[NSColor.blackColor colorWithAlphaComponent:.2],2);
        [NSGraphicsContext restoreGraphicsState];
        return;
    }
    if (self.face==TabFace) {
        if (self.selected) lineAt(6,h-1,w-6,h-1,signalRed(),2.2);
        else c=muted();
    } else if (self.face==PrimaryFace) {
        box(r,8,self.enabled ? (down?tint(0xDB431F):signalRed()) : edge(),[ink() colorWithAlphaComponent:.18]);
        c=NSColor.whiteColor;
    } else if (self.face==LinkFace) {
        c=down ? signalRed() : muted();
    } else if (self.face==ChipFace) {
        box(r,6,self.selected?[signalRed() colorWithAlphaComponent:.13]:well(),self.selected ? signalRed() : edge());
        c=self.selected?signalRed():muted();
    } else if (down) box(r,8,well(),signalRed());
    else metal(r,8);
    if (self.symbol) {
        glyph(self.symbol,NSMakeRect(11,(h-15)/2,15,15),c);
        if (!self.title.length) return;
        r.origin.x+=23; r.size.width-=23;
    }
    legend(self.title,r,uiFont(self.face==ChipFace?12:13),c,NSTextAlignmentCenter);
}
@end
static InstrumentKey *instrument(NSView *v,NSRect r,NSString *title,ButtonFace face,id target,SEL action) {
    InstrumentKey *button=[[InstrumentKey alloc] initWithFrame:r];
    button.bordered=NO; button.title=title; button.face=face;
    button.target=target; button.action=action; button.focusRingType=NSFocusRingTypeExterior;
    if (face==SwitchFace) [button setButtonType:NSButtonTypeSwitch];
    [button setAccessibilityLabel:title];
    [v addSubview:button];
    return button;
}
@interface InstrumentMenu : NSPopUpButton
@end
@implementation InstrumentMenu
- (BOOL)isFlipped {return YES;}
- (void)drawRect:(NSRect)dirty {
    box(self.bounds,7,well(),self.highlighted ? signalRed() : edge());
    labelAt(self.titleOfSelectedItem,11,NSMidY(self.bounds)-10,self.bounds.size.width-36,uiFont(13),ink());
    glyph(@"chevron.up.chevron.down",NSMakeRect(self.bounds.size.width-24,NSMidY(self.bounds)-7,13,14),muted());
}
@end
@interface InstrumentSurface : NSView
@property(copy) void (^paint)(NSRect bounds);
@end
@implementation InstrumentSurface
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)dirty { if(self.paint) self.paint(self.bounds); }
@end
