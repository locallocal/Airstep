// Local diagnostics only. A changed patch or focus never grants an action.
static CGRect observedPatch;
static BOOL patchChanged(NSData *before,NSData *after,CGRect area) {
    if (before.length!=192*108 || after.length!=before.length || CGRectIsEmpty(area)) return NO;
    CGRect clipped=CGRectIntersection(CGRectMake(0,0,192,108),area);
    if (CGRectIsEmpty(clipped)) return NO;
    const uint8_t *a=before.bytes,*b=after.bytes;
    int count=0;
    for (int y=floor(CGRectGetMinY(clipped));y<ceil(CGRectGetMaxY(clipped));y++)
        for (int x=floor(CGRectGetMinX(clipped));x<ceil(CGRectGetMaxX(clipped));x++)
            if (abs(a[y*192+x]-b[y*192+x])>10 && ++count>=2) return YES;
    return NO;
}
static CGRect patchForField(id field,CGDirectDisplayID display) {
    if (!field) return CGRectZero;
    CGRect area=buttonFrame(buttonFields((__bridge AXUIElementRef)field));
    CGRect bounds=CGDisplayBounds(display);
    if (CGRectIsEmpty(area) || CGRectIsEmpty(bounds)) return CGRectZero;
    return CGRectMake((area.origin.x-bounds.origin.x)*192/bounds.size.width,
                      (area.origin.y-bounds.origin.y)*108/bounds.size.height,
                      area.size.width*192/bounds.size.width,area.size.height*108/bounds.size.height);
}
static void shadowFeedback(NSData *image) {
    if (![NSProcessInfo.processInfo.environment[@"AIRSTEP_TIMINGS"] isEqual:@"1"]) return;
    int focus=-1;
#if !defined(AIR_E2E_TEST) && !defined(AIR_VIEW_TEST)
    if (observedField && AXIsProcessTrusted())
        focus=![observedField isEqual:focusedField(observedPID)];
#endif
    fprintf(stderr,"feedback full=%d patch=%d focus=%d\n",different(baseline,image),
        CGRectIsEmpty(observedPatch) ? -1 : (int)patchChanged(baseline,image,observedPatch),focus);
}
