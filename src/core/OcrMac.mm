#import <Foundation/Foundation.h>
#import <Vision/Vision.h>
#import <CoreGraphics/CoreGraphics.h>

#include "core/OcrEngine.hpp"
#include <algorithm>
#include <cmath>

namespace openamk::detail {

OcrResult recognizeImageMac(const QImage& image, const QString& language) {
    OcrResult res;
    @autoreleasepool {
        QImage rgba = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
        if (rgba.isNull()) {
            res.error = QStringLiteral("Invalid image for macOS Vision OCR");
            return res;
        }
        const int w = rgba.width();
        const int h = rgba.height();
        NSData* data = [NSData dataWithBytes:rgba.constBits() length:static_cast<NSUInteger>(rgba.sizeInBytes())];
        CGDataProviderRef provider = CGDataProviderCreateWithCFData((__bridge CFDataRef)data);
        CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
        const CGBitmapInfo bitmapInfo = static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) |
                                        static_cast<CGBitmapInfo>(kCGBitmapByteOrderDefault);
        CGImageRef cgImg = CGImageCreate(
            static_cast<size_t>(w), static_cast<size_t>(h), 8, 32,
            static_cast<size_t>(rgba.bytesPerLine()), cs,
            bitmapInfo,
            provider, nullptr, false, kCGRenderingIntentDefault);
        CGColorSpaceRelease(cs);
        CGDataProviderRelease(provider);
        if (!cgImg) {
            res.error = QStringLiteral("Failed to create CGImage for OCR");
            return res;
        }

        VNRecognizeTextRequest* request = [[VNRecognizeTextRequest alloc] init];
        request.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
        request.usesLanguageCorrection = YES;
        const QString langTrimmed = language.trimmed();
        if (!langTrimmed.isEmpty()) {
            NSString* nsLang = [NSString stringWithUTF8String:langTrimmed.toUtf8().constData()];
            request.recognitionLanguages = @[nsLang];
        }

        VNImageRequestHandler* handler = [[VNImageRequestHandler alloc] initWithCGImage:cgImg options:@{}];
        NSError* nsErr = nil;
        const BOOL performed = [handler performRequests:@[request] error:&nsErr];
        CGImageRelease(cgImg);

        if (!performed) {
            res.error = nsErr ? QString::fromUtf8([[nsErr localizedDescription] UTF8String])
                              : QStringLiteral("Vision OCR request failed");
            return res;
        }

        QStringList lines;
        for (VNRecognizedTextObservation* obs in request.results) {
            NSArray<VNRecognizedText*>* candidates = [obs topCandidates:1];
            if (candidates.count == 0) continue;
            VNRecognizedText* best = candidates[0];
            NSString* text = best.string;
            if (!text || text.length == 0) continue;
            lines.append(QString::fromUtf8([text UTF8String]));

            NSUInteger pos = 0;
            const NSUInteger len = text.length;
            NSCharacterSet* ws = [NSCharacterSet whitespaceAndNewlineCharacterSet];
            while (pos < len) {
                while (pos < len && [ws characterIsMember:[text characterAtIndex:pos]]) ++pos;
                if (pos >= len) break;
                NSUInteger start = pos;
                while (pos < len && ![ws characterIsMember:[text characterAtIndex:pos]]) ++pos;
                NSRange wordRange = NSMakeRange(start, pos - start);
                NSString* wordStr = [text substringWithRange:wordRange];
                NSError* boxErr = nil;
                VNRectangleObservation* boxObs = [best boundingBoxForRange:wordRange error:&boxErr];
                CGRect box = boxObs ? boxObs.boundingBox : obs.boundingBox;
                OcrWord ow;
                ow.text = QString::fromUtf8([wordStr UTF8String]);
                ow.bounds = QRect(
                    int(std::lround(box.origin.x * w)),
                    int(std::lround((1.0 - box.origin.y - box.size.height) * h)),
                    std::max(1, int(std::lround(box.size.width * w))),
                    std::max(1, int(std::lround(box.size.height * h))));
                res.words.append(std::move(ow));
            }
        }
        res.fullText = lines.join(QLatin1Char('\n'));
        res.ok = true;
    }
    return res;
}

QStringList availableOcrLanguagesMac() {
    QStringList out;
    @autoreleasepool {
        VNRecognizeTextRequest* req = [[VNRecognizeTextRequest alloc] init];
        NSError* err = nil;
        NSArray<NSString*>* langs = [req supportedRecognitionLanguagesAndReturnError:&err];
        for (NSString* l in langs) {
            out.append(QString::fromUtf8([l UTF8String]));
        }
    }
    return out;
}

} // namespace openamk::detail
