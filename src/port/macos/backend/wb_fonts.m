/* Native macOS font discovery for the Win32 compatibility layer. */

#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>

#include <string.h>

static NSArray<NSString *> *WBFontFamilies(void) {
    static NSArray<NSString *> *families;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSArray<NSString *> *available =
            [[NSFontManager sharedFontManager] availableFontFamilies];
        families = [available sortedArrayUsingSelector:
                                  @selector(localizedCaseInsensitiveCompare:)];
    });
    return families;
}

static int WBCopyUTF8(NSString *value, char *out, size_t out_size) {
    const char *utf8;
    if (value == nil || out == NULL || out_size == 0) return 0;
    utf8 = value.UTF8String;
    if (utf8 == NULL || strlen(utf8) >= out_size) return 0;
    memcpy(out, utf8, strlen(utf8) + 1);
    return 1;
}

static int WBCopyWindows1252(NSString *value, char *out, size_t out_size) {
    NSData *encoded;
    if (value == nil || out == NULL || out_size == 0) return 0;
    encoded = [value dataUsingEncoding:NSWindowsCP1252StringEncoding
                  allowLossyConversion:NO];
    if (encoded == nil || encoded.length >= out_size) return 0;
    memcpy(out, encoded.bytes, encoded.length);
    out[encoded.length] = '\0';
    return 1;
}

int WBMacFontFamilyCount(void) {
    return (int)WBFontFamilies().count;
}

int WBMacFontFamilyAt(int index, char *name, size_t name_size,
                      unsigned char *pitch_and_family) {
    NSArray<NSString *> *families = WBFontFamilies();
    NSString *family;
    NSFont *font;
    BOOL fixed;
    if (index < 0 || (NSUInteger)index >= families.count) return 0;
    family = families[(NSUInteger)index];
    /* LOGFONT cannot represent names longer than LF_FACESIZE.  Skip instead
     * of publishing a truncated name that could never resolve again. */
    if (!WBCopyWindows1252(family, name, name_size)) {
        return 0;
    }
    font = [[NSFontManager sharedFontManager] fontWithFamily:family
                                                      traits:0
                                                      weight:5
                                                        size:12.0];
    fixed = font != nil && font.fixedPitch;
    if (pitch_and_family != NULL) {
        *pitch_and_family = fixed ? (unsigned char)(0x30 | 0x01)
                                  : (unsigned char)(0x00 | 0x02);
    }
    return 1;
}

int WBMacResolveFont(const char *family_utf8, int bold, int italic,
                     char *path, size_t path_size,
                     int *native_bold, int *native_italic) {
    NSString *family;
    NSFontTraitMask traits = 0;
    NSFont *font;
    NSURL *url;
    if (family_utf8 == NULL || family_utf8[0] == '\0') return 0;
    family = [[NSString alloc] initWithBytes:family_utf8
                                      length:strlen(family_utf8)
                                    encoding:NSWindowsCP1252StringEncoding];
    if (family == nil) return 0;
    if (bold) traits |= NSBoldFontMask;
    if (italic) traits |= NSItalicFontMask;
    font = [[NSFontManager sharedFontManager] fontWithFamily:family
                                                      traits:traits
                                                      weight:bold ? 9 : 5
                                                        size:12.0];
    if (font == nil && traits != 0) {
        /* Match Windows' font mapper: use the family's regular member and
         * let SDL_ttf synthesize a missing bold/italic variant. */
        font = [[NSFontManager sharedFontManager] fontWithFamily:family
                                                          traits:0
                                                          weight:5
                                                            size:12.0];
    }
    if (font == nil || [font.familyName caseInsensitiveCompare:family] !=
                           NSOrderedSame) {
        return 0;
    }
    url = CFBridgingRelease(CTFontCopyAttribute((__bridge CTFontRef)font,
                                                kCTFontURLAttribute));
    if (url == nil || !url.isFileURL ||
        !WBCopyUTF8(url.path, path, path_size)) {
        return 0;
    }
    traits = [[NSFontManager sharedFontManager] traitsOfFont:font];
    if (native_bold != NULL) *native_bold = (traits & NSBoldFontMask) != 0;
    if (native_italic != NULL)
        *native_italic = (traits & NSItalicFontMask) != 0;
    return 1;
}
