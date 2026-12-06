#import <Vision/Vision.h>
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#include "image.hpp"
#include <string>

namespace mk {

std::string perform_mac_ocr(const Image& title_area) {
    if (title_area.w <= 0 || title_area.h <= 0 || title_area.pixels.empty()) return "";
    @autoreleasepool {
        CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
        // BGRA 32bpp in CoreGraphics is LittleEndian + PremultipliedFirst
        CGContextRef ctx = CGBitmapContextCreate(
            (void*)title_area.pixels.data(),
            title_area.w,
            title_area.h,
            8,
            title_area.w * 4,
            colorSpace,
            kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst
        );
        CGColorSpaceRelease(colorSpace);
        if (!ctx) return "";

        CGImageRef cgImage = CGBitmapContextCreateImage(ctx);
        CGContextRelease(ctx);
        if (!cgImage) return "";

        __block std::string detected_text = "";
        VNRecognizeTextRequest* request = [[VNRecognizeTextRequest alloc] initWithCompletionHandler:^(VNRequest* req, NSError* err) {
            if (err) return;
            for (VNRecognizedTextObservation* obs in req.results) {
                VNRecognizedText* top = [[obs topCandidates:1] firstObject];
                if (top) {
                    detected_text += [top.string UTF8String];
                }
            }
        }];
        request.recognitionLanguages = @[@"ja-JP", @"en-US"];
        request.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
        request.usesLanguageCorrection = YES;

        VNImageRequestHandler* handler = [[VNImageRequestHandler alloc] initWithCGImage:cgImage options:@{}];
        [handler performRequests:@[request] error:nil];
        CGImageRelease(cgImage);

        return detected_text;
    }
}

}
