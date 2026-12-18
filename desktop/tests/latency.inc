// Uniform synthetic frames keep real desktop content outside the test transport.
static void fixtureFrame(int shade) {
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef context = CGBitmapContextCreate(NULL,1280,720,8,0,cs,kCGImageAlphaNoneSkipLast);
    CGColorSpaceRelease(cs);
    CGContextSetRGBFillColor(context,shade/10.,.4,.6,1);
    CGContextFillRect(context,CGRectMake(0,0,1280,720));
    id snapshot = CFBridgingRelease(CGBitmapContextCreateImage(context));
    CGContextRelease(context);
    panel.screen.active = YES;
    panel.screen.frame = snapshot;
    panel.screen.last = fingerprint((__bridge CGImageRef)snapshot);
    panel.screen.newest = mach_absolute_time();
    panel.screen.time = uptime();
    if (panel.screen.frameChanged) panel.screen.frameChanged();
}
static AirTrash *fixtureFile(ino_t inode) {
    AirTrash *file = AirTrash.new;
    file.inode = inode;
    file.url = [NSURL fileURLWithPath:[NSHomeDirectory() stringByAppendingPathComponent:@"Documents/样本.txt"]];
    file.window = @"Finder test";
    return file;
}
