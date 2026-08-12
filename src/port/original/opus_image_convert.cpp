/* macOS host-image bridge for formats the original Word importer cannot read.
   Conversion ends at a plain 24-bpp BMP so document storage and rendering
   continue through Word's authentic DIB path. */

#ifdef OPUS_MACOS

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace {

bool write_all(HANDLE file, const void* data, size_t size) {
    const auto* cursor = static_cast<const unsigned char*>(data);
    while (size != 0) {
        const DWORD chunk = static_cast<DWORD>((std::min)(
            size, size_t(std::numeric_limits<DWORD>::max())));
        DWORD written = 0;
        if (!WriteFile(file, cursor, chunk, &written, nullptr) ||
            written != chunk) return false;
        cursor += chunk;
        size -= chunk;
    }
    return true;
}

bool put_u16(HANDLE file, std::uint16_t value) {
    const unsigned char bytes[] = {
        static_cast<unsigned char>(value),
        static_cast<unsigned char>(value >> 8)};
    return write_all(file, bytes, sizeof(bytes));
}

bool put_u32(HANDLE file, std::uint32_t value) {
    const unsigned char bytes[] = {
        static_cast<unsigned char>(value),
        static_cast<unsigned char>(value >> 8),
        static_cast<unsigned char>(value >> 16),
        static_cast<unsigned char>(value >> 24)};
    return write_all(file, bytes, sizeof(bytes));
}

bool image_dimension(CFDictionaryRef properties, CFStringRef key,
                     size_t& value) {
    const auto number = static_cast<CFNumberRef>(
        CFDictionaryGetValue(properties, key));
    std::int64_t parsed = 0;
    if (number == nullptr || CFGetTypeID(number) != CFNumberGetTypeID() ||
        !CFNumberGetValue(number, kCFNumberSInt64Type, &parsed) ||
        parsed <= 0) return false;
    value = static_cast<size_t>(parsed);
    return true;
}

}  // namespace

extern "C" int OpusConvertHostImageToBmp(const char* source_path,
                                           const char* destination_path) {
  try {
    if (source_path == nullptr || destination_path == nullptr) return 0;
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(
        kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(source_path),
        std::char_traits<char>::length(source_path), false);
    if (url == nullptr) return 0;
    CGImageSourceRef source = CGImageSourceCreateWithURL(url, nullptr);
    CFRelease(url);
    if (source == nullptr) return 0;

    /* Inspect dimensions without decoding pixels.  This rejects image bombs
       before ImageIO or our own buffers commit the claimed decoded size. */
    CFDictionaryRef properties =
        CGImageSourceCopyPropertiesAtIndex(source, 0, nullptr);
    size_t width = 0, height = 0;
    const size_t max_dimension = 16384;
    const size_t max_pixels = 64 * 1024 * 1024;
    const bool dimensions_ok = properties != nullptr &&
        image_dimension(properties, kCGImagePropertyPixelWidth, width) &&
        image_dimension(properties, kCGImagePropertyPixelHeight, height) &&
        width <= max_dimension && height <= max_dimension &&
        width <= max_pixels / height;
    if (properties != nullptr) CFRelease(properties);
    if (!dimensions_ok || width > SIZE_MAX / 4 ||
        height > SIZE_MAX / (width * 4)) {
        CFRelease(source);
        return 0;
    }
    const size_t rgba_stride = width * 4;
    const size_t bmp_stride = (width * 3 + 3) & ~size_t(3);
    if (height > (std::numeric_limits<std::uint32_t>::max() - 54) /
                     bmp_stride) {
        CFRelease(source);
        return 0;
    }
    CFRelease(source);
    std::vector<unsigned char> rgba(rgba_stride * height);
    std::vector<unsigned char> row(bmp_stride, 0);
    url = CFURLCreateFromFileSystemRepresentation(
        kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(source_path),
        std::char_traits<char>::length(source_path), false);
    if (url == nullptr) return 0;
    source = CGImageSourceCreateWithURL(url, nullptr);
    CFRelease(url);
    if (source == nullptr) return 0;
    CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, nullptr);
    CFRelease(source);
    if (image == nullptr || CGImageGetWidth(image) != width ||
        CGImageGetHeight(image) != height) {
        if (image != nullptr) CGImageRelease(image);
        return 0;
    }
    CGColorSpaceRef color_space = CGColorSpaceCreateDeviceRGB();
    CGContextRef context = color_space == nullptr ? nullptr :
        CGBitmapContextCreate(rgba.data(), width, height, 8, rgba_stride,
                              color_space,
                              kCGImageAlphaPremultipliedLast |
                                  kCGBitmapByteOrder32Big);
    if (color_space != nullptr) CGColorSpaceRelease(color_space);
    if (context == nullptr) {
        CGImageRelease(image);
        return 0;
    }
    CGContextDrawImage(context, CGRectMake(0, 0, width, height), image);
    CGContextRelease(context);
    CGImageRelease(image);

    HANDLE file = CreateFileA(destination_path, GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return 0;
    const std::uint32_t pixel_bytes =
        static_cast<std::uint32_t>(bmp_stride * height);
    const bool header_ok = put_u16(file, 0x4d42) &&
        put_u32(file, 54 + pixel_bytes) && put_u16(file, 0) &&
        put_u16(file, 0) && put_u32(file, 54) && put_u32(file, 40) &&
        put_u32(file, static_cast<std::uint32_t>(width)) &&
        put_u32(file, static_cast<std::uint32_t>(height)) &&
        put_u16(file, 1) && put_u16(file, 24) && put_u32(file, 0) &&
        put_u32(file, pixel_bytes) && put_u32(file, 0) && put_u32(file, 0) &&
        put_u32(file, 0) && put_u32(file, 0);
    if (!header_ok) {
        CloseHandle(file);
        DeleteFileA(destination_path);
        return 0;
    }
    for (size_t y = 0; y < height; ++y) {
        const unsigned char* input = rgba.data() +
            (height - 1 - y) * rgba_stride;
        for (size_t x = 0; x < width; ++x) {
            row[x * 3] = input[x * 4 + 2];
            row[x * 3 + 1] = input[x * 4 + 1];
            row[x * 3 + 2] = input[x * 4];
        }
        if (!write_all(file, row.data(), row.size())) {
            CloseHandle(file);
            DeleteFileA(destination_path);
            return 0;
        }
    }
    if (!CloseHandle(file)) {
        DeleteFileA(destination_path);
        return 0;
    }
    return 1;
  } catch (...) {
    /* Never allow bad_alloc or another C++ exception to cross the C ABI into
       the Win16 engine.  No output file is opened until allocations finish. */
    return 0;
  }
}

#endif  // OPUS_MACOS
