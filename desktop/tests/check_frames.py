"""From Airstep's root on macOS: python3 desktop/tests/check_frames.py
No desktop, credentials, network, or audio. All compilation is in a temporary directory.
"""
import subprocess, tempfile
from pathlib import Path

src = Path('desktop/src')
screen = (src/'screen.h').read_text()
comparison = screen[screen.index('static NSData *fingerprint('):screen.index('#import "frames.h"')]
harness = r'''
#import <AppKit/AppKit.h>
#define AIR_VIEW_TEST 1
#define AIR_STAGE(label) ((void)0)
#define IsSecureEventInputEnabled() NO
#define Media 1
static int count;
static void emit(int k, const char *msg) {
    if (strncmp(msg,"v:",2)) return;
    NSData *jpeg = [[NSData alloc] initWithBase64EncodedString:[NSString stringWithUTF8String:msg+2] options:0];
    assert(jpeg.length>2 && !memcmp(jpeg.bytes,"\xff\xd8",2));
    count++;
}
static double now = 10;
static double uptime(void) { return now; }
@interface Fixture : NSObject
@property BOOL active, busy;
@property NSUInteger generation, scene;
@property(strong) id frame;
@property(strong) NSData *last;
@property double time;
@property uint64_t newest;
@property CGDirectDisplayID display;
@property(strong) NSString *mode;
@property(strong) Fixture *screen, *voice;
@property void (*send)(int, const char *);
@end
@implementation Fixture
- (void)sample {}
- (BOOL)scopeCurrent { return YES; }
- (void)stopTask:(id)sender { abort(); }
@end
static Fixture *panel;
// COMPARATOR
#import "stream.h"
static CGRect button;
static void show(int gray) {
    CGColorSpaceRef space = CGColorSpaceCreateDeviceGray();
    CGContextRef ctx = CGBitmapContextCreate(NULL,192,108,8,192,space,(CGBitmapInfo)kCGImageAlphaNone);
    memset(CGBitmapContextGetData(ctx),gray,192*108);
    if (!CGRectIsEmpty(button)) {
        CGContextSetGrayFillColor(ctx,1,1);
        CGContextFillRect(ctx,button);
    }
    CGImageRef img = CGBitmapContextCreateImage(ctx);
    panel.screen.last = fingerprint(img);
    panel.screen.frame = CFBridgingRelease(img);
    CGContextRelease(ctx);
    CGColorSpaceRelease(space);
    panel.screen.time = now;
    panel.screen.newest++;
}
static void drain(void) {
    NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:3];
    while (encoding && limit.timeIntervalSinceNow>0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.005]];
    assert(!encoding);
}
static void tick(int gray) {
    now += .6;
    show(gray);
    videoTick();
    drain();
    printf("%d ",count);
}
int main(void) {
    @autoreleasepool {
        panel = Fixture.new;
        panel.screen = Fixture.new;
        panel.voice = Fixture.new;
        panel.screen.active = panel.voice.active = YES;
        panel.screen.display = 1;
        panel.mode = @"Realtime";
        panel.send = emit;
        show(10);
        beginMedia(NO);
        tick(10); tick(10); tick(200); tick(200); tick(10);
        endMedia();
        beginMedia(NO);
        tick(10);
        now += .6;
        show(200);
        videoTick();
        show(10); // abandon the in-flight frame before it reaches main
        drain();
        printf("%d ",count);
        tick(200); // the abandoned frame should still be eligible
        now += .6;
        show(10);
        videoTick();
        endMedia();
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.15]];
        printf("%d\n",count);
        decisionPicturesOnly=YES;
        show(10); beginMedia(NO);
        now+=.6; show(200); videoTick(); drain();
        assert(count==5);
        endMedia();
        decisionPicturesOnly=NO;
        show(10); beginMedia(NO); videoTick(); drain();
        int base=count;
        for (int i=0;i<8;i++) {
            now+=.6; show(35+i*23); videoTick(); show(44+i*23); drain();
            assert(count==base+i+1);
        }
        now+=.6; show(10); videoTick(); panel.screen.scene++; show(16); drain();
        assert(count==base+8);
        endMedia();
        for (int trial=0;trial<30;trial++) {
            button=CGRectZero;
            show(10); beginMedia(NO); videoTick(); drain();
            int before=count;
            int idle=1+arc4random_uniform(50);
            for (int t=0;t<idle;t++) {
                now+=.033; show(10); videoTick(); drain();
            }
            assert(count==before);
            button=CGRectMake(arc4random_uniform(173),arc4random_uniform(99),18,8);
            for (int t=0;t<23;t++) {
                now+=.033; show(10); videoTick(); drain();
            }
            assert(count==before+1);
            endMedia();
        }
    }
}
'''.replace('// COMPARATOR',comparison)

with tempfile.TemporaryDirectory() as d:
    tmp = Path(d)
    (tmp/'probe.m').write_text(harness)
    (tmp/'stream.h').write_bytes((src/'stream.h').read_bytes())
    def run(label):
        subprocess.run(['clang','-fobjc-arc','-framework','AppKit','-framework','CoreGraphics',
                        'probe.m','-o','probe'],cwd=d,check=True)
        counts = subprocess.check_output(['./probe'],cwd=d,text=True).strip()
        print(label, counts, flush=True)
        return counts
    expected = '1 1 2 2 3 4 4 5 5'
    assert run('current') == expected
    print('PASS decision-only, continuous animation, Space switch revocation and 30 synthetic button changes')
