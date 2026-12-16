// One-shot local OCR worker. Only accepts a bounded JPEG from stdin. No screen access.
#import <Foundation/Foundation.h>
#import <Vision/Vision.h>
#import <ImageIO/ImageIO.h>

int air_vision(void) {
    @autoreleasepool {
        NSData *jpeg = [NSFileHandle.fileHandleWithStandardInput readDataToEndOfFile];
        if (!jpeg.length || jpeg.length > 1500000) return 2;
        CGImageSourceRef source = CGImageSourceCreateWithData((__bridge CFDataRef)jpeg, NULL);
        if (!source) return 2;
        NSDictionary *meta = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, NULL));
        CFRelease(source);
        NSInteger w = [meta[(__bridge NSString *)kCGImagePropertyPixelWidth] integerValue];
        NSInteger h = [meta[(__bridge NSString *)kCGImagePropertyPixelHeight] integerValue];
        if (w < 1 || h < 1 || w > 1280 || h > 1280) return 2;
        VNRecognizeTextRequest *request = [VNRecognizeTextRequest new];
        request.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
        request.recognitionLanguages = @[@"zh-Hans", @"en-US"];
        request.usesLanguageCorrection = NO;
        VNImageRequestHandler *handler = [[VNImageRequestHandler alloc] initWithData:jpeg options:@{}];
        if (![handler performRequests:@[request] error:nil]) return 3;
        NSMutableArray *rows = [NSMutableArray array];
        for (VNRecognizedTextObservation *item in request.results) {
            VNRecognizedText *best = [item topCandidates:1].firstObject;
            if (!best.string.length || best.confidence < 0.35) continue;
            CGRect rect = item.boundingBox;
            [rows addObject:@{@"text":best.string, @"box":@[@(CGRectGetMinX(rect)),
                @(1-CGRectGetMaxY(rect)), @(rect.size.width), @(rect.size.height)]}];
            if (rows.count >= 100) break;
        }
        NSData *json = [NSJSONSerialization dataWithJSONObject:rows options:0 error:nil];
        if (!json) return 3;
        [NSFileHandle.fileHandleWithStandardOutput writeData:json];
        return 0;
    }
}
