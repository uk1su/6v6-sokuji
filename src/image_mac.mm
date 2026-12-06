#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
#include "image.hpp"
#include <stdexcept>
#include <algorithm>

namespace mk {

std::wstring wide(const std::string& s) {
    if (s.empty()) return L"";
    NSString* ns = [NSString stringWithUTF8String:s.c_str()];
    if (!ns) return L"";
    NSData* data = [ns dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
    if (!data) return L"";
    size_t count = [data length] / sizeof(wchar_t);
    return std::wstring(reinterpret_cast<const wchar_t*>([data bytes]), count);
}

static std::string to_u8(const std::wstring& w) {
    if (w.empty()) return "";
    NSString* s = [[NSString alloc] initWithBytes:w.data() length:w.size() * sizeof(wchar_t) encoding:NSUTF32LittleEndianStringEncoding];
    if (!s) return "";
    const char* utf8 = [s UTF8String];
    return utf8 ? std::string(utf8) : "";
}

Image read_image(const std::string& path_str) {
    @autoreleasepool {
        NSString* path = [NSString stringWithUTF8String:path_str.c_str()];
        NSURL* url = [NSURL fileURLWithPath:path];
        CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
        if (!source) throw std::runtime_error("Failed to open image: " + path_str);

        CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, NULL);
        CFRelease(source);
        if (!image) throw std::runtime_error("Failed to decode image: " + path_str);

        int w = (int)CGImageGetWidth(image);
        int h = (int)CGImageGetHeight(image);
        if (w <= 0 || h <= 0 || w > 16384 || h > 16384) {
            CGImageRelease(image);
            throw std::runtime_error("Invalid image dimensions");
        }

        Image result(w, h);
        CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
        CGContextRef ctx = CGBitmapContextCreate(
            result.pixels.data(),
            w,
            h,
            8,
            w * 4,
            colorSpace,
            kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst // BGRA
        );
        CGColorSpaceRelease(colorSpace);

        if (!ctx) {
            CGImageRelease(image);
            throw std::runtime_error("Failed to create bitmap context");
        }

        CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), image);
        CGContextRelease(ctx);
        CGImageRelease(image);

        return result;
    }
}

Image read_image(const std::wstring& path) {
    return read_image(to_u8(path));
}

void save_image(const Image& s, const std::string& path_str) {
    @autoreleasepool {
        NSString* path = [NSString stringWithUTF8String:path_str.c_str()];
        NSURL* url = [NSURL fileURLWithPath:path];
        CGImageDestinationRef dest = CGImageDestinationCreateWithURL((__bridge CFURLRef)url, CFSTR("public.png"), 1, NULL);
        if (!dest) throw std::runtime_error("Failed to create PNG destination: " + path_str);

        CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
        CGContextRef ctx = CGBitmapContextCreate(
            (void*)s.pixels.data(),
            s.w,
            s.h,
            8,
            s.w * 4,
            colorSpace,
            kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst // BGRA
        );
        CGColorSpaceRelease(colorSpace);
        if (!ctx) {
            CFRelease(dest);
            throw std::runtime_error("Failed to create bitmap context for save");
        }

        CGImageRef img = CGBitmapContextCreateImage(ctx);
        CGContextRelease(ctx);
        if (!img) {
            CFRelease(dest);
            throw std::runtime_error("Failed to create CGImage for save");
        }

        CGImageDestinationAddImage(dest, img, NULL);
        CGImageRelease(img);

        if (!CGImageDestinationFinalize(dest)) {
            CFRelease(dest);
            throw std::runtime_error("Failed to finalize PNG image");
        }
        CFRelease(dest);
    }
}

void save_image(const Image& s, const std::wstring& path) {
    save_image(s, to_u8(path));
}

}
