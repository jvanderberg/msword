/* Native image half of the Win32 clipboard compatibility layer.
 *
 * Word continues to consume and produce ordinary CF_DIB handles.  This file
 * only translates those bytes at the process boundary so the rest of the
 * editor remains unaware of NSPasteboard and AppKit image representations. */

#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct WBDIBHeader {
    uint32_t size;
    int32_t width;
    int32_t height;
    uint16_t planes;
    uint16_t bit_count;
    uint32_t compression;
    uint32_t size_image;
    int32_t x_pels_per_meter;
    int32_t y_pels_per_meter;
    uint32_t colors_used;
    uint32_t colors_important;
} WBDIBHeader;

typedef struct WBRGBQuad {
    uint8_t blue, green, red, reserved;
} WBRGBQuad;

static NSPasteboard *WBMacPasteboard(void) {
    /* A named board gives the backend self-test a real AppKit conversion path
     * without disturbing the user's general clipboard. */
    const char *test_name = getenv("WB_TEST_PASTEBOARD_NAME");
    if (test_name != NULL && test_name[0] != '\0') {
        NSString *name = [NSString stringWithUTF8String:test_name];
        if (name != nil) return [NSPasteboard pasteboardWithName:name];
    }
    return [NSPasteboard generalPasteboard];
}

static int WBCheckedImageSize(size_t width, size_t height, size_t channels,
                              size_t *result) {
    if (width == 0 || height == 0 || width > INT_MAX || height > INT_MAX ||
        width > SIZE_MAX / channels || width * channels > SIZE_MAX / height)
        return 0;
    *result = width * height * channels;
    return 1;
}

int WBMacPasteboardChangeCount(void) {
    return (int)WBMacPasteboard().changeCount;
}

unsigned char *WBMacPasteboardCopyDIB(size_t *size_out) {
    @autoreleasepool {
        NSPasteboard *pasteboard = WBMacPasteboard();
        NSImage *image = [[NSImage alloc] initWithPasteboard:pasteboard];
        CGImageRef cg_image;
        size_t width, height, rgba_size, stride, dib_size;
        unsigned char *rgba = NULL, *dib = NULL;
        CGContextRef context = NULL;
        CGColorSpaceRef color_space = NULL;
        WBDIBHeader *header;
        size_t x, y;

        if (size_out != NULL) *size_out = 0;
        if (image == nil) return NULL;
        cg_image = [image CGImageForProposedRect:NULL context:nil hints:nil];
        if (cg_image == NULL) return NULL;
        width = CGImageGetWidth(cg_image);
        height = CGImageGetHeight(cg_image);
        if (!WBCheckedImageSize(width, height, 4, &rgba_size)) return NULL;
        /* DIB scan lines are DWORD aligned. */
        if (width > (SIZE_MAX - 3) / 3) return NULL;
        stride = (width * 3 + 3) & ~(size_t)3;
        if (height > (SIZE_MAX - sizeof(WBDIBHeader)) / stride) return NULL;
        dib_size = sizeof(WBDIBHeader) + stride * height;

        rgba = calloc(1, rgba_size);
        dib = calloc(1, dib_size);
        if (rgba == NULL || dib == NULL) goto fail;
        color_space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        if (color_space == NULL) goto fail;
        context = CGBitmapContextCreate(
            rgba, width, height, 8, width * 4, color_space,
            kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
        CGColorSpaceRelease(color_space);
        color_space = NULL;
        if (context == NULL) goto fail;
        /* CGContext coordinates are bottom-up; this transform yields an RGBA
         * buffer whose first row is the visual top of the source image. */
        CGContextTranslateCTM(context, 0, (CGFloat)height);
        CGContextScaleCTM(context, 1, -1);
        CGContextDrawImage(context, CGRectMake(0, 0, width, height), cg_image);

        header = (WBDIBHeader *)dib;
        header->size = (uint32_t)sizeof(*header);
        header->width = (int32_t)width;
        header->height = (int32_t)height; /* positive: bottom-up DIB */
        header->planes = 1;
        header->bit_count = 24;
        header->compression = 0; /* BI_RGB */
        header->size_image = (uint32_t)(stride * height);
        header->x_pels_per_meter = header->y_pels_per_meter = 3780; /* 96 dpi */
        for (y = 0; y < height; ++y) {
            const unsigned char *source = rgba + y * width * 4;
            unsigned char *target = dib + sizeof(*header) +
                                    (height - 1 - y) * stride;
            for (x = 0; x < width; ++x) {
                unsigned alpha = source[x * 4 + 3];
                /* CF_DIB has no alpha. Composite transparent pixels on white,
                 * matching AppKit/Word's document-paper presentation. Quartz
                 * supplied premultiplied channels, so only the white term is
                 * multiplied here. */
                unsigned white = 255 - alpha;
                unsigned red = source[x * 4] + white;
                unsigned green = source[x * 4 + 1] + white;
                unsigned blue = source[x * 4 + 2] + white;
                target[x * 3 + 2] = (unsigned char)(red > 255 ? 255 : red);
                target[x * 3 + 1] = (unsigned char)(green > 255 ? 255 : green);
                target[x * 3] = (unsigned char)(blue > 255 ? 255 : blue);
            }
        }
        CGContextRelease(context);
        free(rgba);
        if (size_out != NULL) *size_out = dib_size;
        return dib;

    fail:
        if (color_space != NULL) CGColorSpaceRelease(color_space);
        if (context != NULL) CGContextRelease(context);
        free(rgba);
        free(dib);
        return NULL;
    }
}

int WBMacPasteboardWriteDIB(const void *bytes, size_t size) {
    @autoreleasepool {
        const WBDIBHeader *header = (const WBDIBHeader *)bytes;
        const unsigned char *base = (const unsigned char *)bytes;
        const WBRGBQuad *palette = NULL;
        size_t width, height, stride, palette_count = 0, pixel_offset;
        int top_down = 0, bpp;
        NSBitmapImageRep *rep;
        unsigned char *target;
        size_t x, y;

        if (bytes == NULL || size < sizeof(*header) ||
            header->size < sizeof(*header) || header->size > size ||
            header->width <= 0 || header->height == 0 ||
            header->height == INT32_MIN || header->planes != 1 ||
            header->compression != 0)
            return 0;
        width = (size_t)header->width;
        if (header->height < 0) {
            top_down = 1;
            height = (size_t)-header->height;
        } else {
            height = (size_t)header->height;
        }
        bpp = header->bit_count;
        if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32)
            return 0;
        if (width > (SIZE_MAX - 31) / (size_t)bpp) return 0;
        stride = ((width * (size_t)bpp + 31) / 32) * 4;
        if (bpp <= 8) {
            palette_count = header->colors_used != 0
                                ? header->colors_used : (size_t)1 << bpp;
            if (palette_count > (SIZE_MAX - header->size) / sizeof(WBRGBQuad))
                return 0;
            palette = (const WBRGBQuad *)(base + header->size);
        }
        pixel_offset = header->size + palette_count * sizeof(WBRGBQuad);
        if (pixel_offset > size || height > (size - pixel_offset) / stride)
            return 0;

        rep = [[NSBitmapImageRep alloc]
            initWithBitmapDataPlanes:NULL pixelsWide:(NSInteger)width
            pixelsHigh:(NSInteger)height bitsPerSample:8 samplesPerPixel:4
            hasAlpha:YES isPlanar:NO colorSpaceName:NSCalibratedRGBColorSpace
            bytesPerRow:(NSInteger)(width * 4) bitsPerPixel:32];
        if (rep == nil) return 0;
        target = rep.bitmapData;
        for (y = 0; y < height; ++y) {
            size_t source_y = top_down ? y : height - 1 - y;
            const unsigned char *source = base + pixel_offset + source_y * stride;
            for (x = 0; x < width; ++x) {
                unsigned char red = 0, green = 0, blue = 0;
                size_t index = 0;
                if (bpp == 1) index = (source[x >> 3] >> (7 - (x & 7))) & 1;
                else if (bpp == 4)
                    index = (x & 1) ? source[x >> 1] & 15 : source[x >> 1] >> 4;
                else if (bpp == 8) index = source[x];
                else if (bpp == 24) {
                    blue = source[x * 3]; green = source[x * 3 + 1];
                    red = source[x * 3 + 2];
                } else {
                    blue = source[x * 4]; green = source[x * 4 + 1];
                    red = source[x * 4 + 2];
                }
                if (bpp <= 8 && index < palette_count) {
                    blue = palette[index].blue; green = palette[index].green;
                    red = palette[index].red;
                }
                target[(y * width + x) * 4] = red;
                target[(y * width + x) * 4 + 1] = green;
                target[(y * width + x) * 4 + 2] = blue;
                target[(y * width + x) * 4 + 3] = 255;
            }
        }
        NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG
                                         properties:@{}];
        NSData *tiff = rep.TIFFRepresentation;
        if (png == nil || tiff == nil) return 0;
        NSPasteboard *pasteboard = WBMacPasteboard();
        NSPasteboardItem *item = [[NSPasteboardItem alloc] init];
        [item setData:png forType:NSPasteboardTypePNG];
        [item setData:tiff forType:NSPasteboardTypeTIFF];
        [pasteboard clearContents];
        return [pasteboard writeObjects:@[item]] ? 1 : 0;
    }
}

void WBMacPasteboardClear(void) {
    [WBMacPasteboard() clearContents];
}
