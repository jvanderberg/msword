/* AppKit printing for Word's software-rendered printer pages. */
#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>

@interface WBPrintView : NSView
@property(nonatomic, copy) NSArray<NSImage *> *pages;
@property(nonatomic) NSSize paperSize;
@end

@implementation WBPrintView
- (BOOL)isFlipped { return YES; }
- (BOOL)knowsPageRange:(NSRangePointer)range {
    range->location = 1;
    range->length = self.pages.count;
    return YES;
}
- (NSRect)rectForPage:(NSInteger)page {
    (void)page;
    return NSMakeRect(0, 0, self.paperSize.width, self.paperSize.height);
}
- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    NSInteger page = [NSPrintOperation currentOperation].currentPage;
    if (page < 1 || page > (NSInteger)self.pages.count) return;
    [[NSColor whiteColor] setFill];
    NSRectFill(self.bounds);
    [self.pages[(NSUInteger)(page - 1)]
        drawInRect:self.bounds fromRect:NSZeroRect
        operation:NSCompositingOperationCopy fraction:1.0
        respectFlipped:YES
        hints:@{NSImageHintInterpolation : @(NSImageInterpolationHigh)}];
}
@end

static NSMutableArray<NSImage *> *g_print_pages;
static NSString *g_print_title;
void WBMacPrintAbort(void);

void WBMacPrintPaperPixels(int *width, int *height) {
    NSSize paper = [NSPrintInfo sharedPrintInfo].paperSize;
    int w = (int)(paper.width * 96.0 / 72.0 + 0.5);
    int h = (int)(paper.height * 96.0 / 72.0 + 0.5);
    if (w < 96 || h < 96) { w = 816; h = 1056; }
    if (width != NULL) *width = w;
    if (height != NULL) *height = h;
}

void WBMacPrintBegin(const char *title) {
    g_print_pages = [NSMutableArray array];
    g_print_title = title != NULL ? [NSString stringWithUTF8String:title] : nil;
    if (g_print_title == nil) g_print_title = @"Microsoft Word document";
}

void WBMacPrintAddPage(const void *rgba, int width, int height, int pitch) {
    if (rgba == NULL || width <= 0 || height <= 0 || pitch < width * 4) return;
    if (g_print_pages == nil) WBMacPrintBegin(NULL);
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:NULL pixelsWide:width pixelsHigh:height
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
        colorSpaceName:NSCalibratedRGBColorSpace bytesPerRow:width * 4
        bitsPerPixel:32];
    if (rep == nil) return;
    unsigned char *dst = rep.bitmapData;
    const unsigned char *src = rgba;
    for (int y = 0; y < height; ++y)
        memcpy(dst + (size_t)y * width * 4, src + (size_t)y * pitch,
               (size_t)width * 4);
    NSImage *image = [[NSImage alloc] initWithSize:NSMakeSize(width, height)];
    [image addRepresentation:rep];
    [g_print_pages addObject:image];
}

int WBMacPrintEnd(void) {
    if (g_print_pages.count == 0) { WBMacPrintAbort(); return 0; }
    NSPrintInfo *info = [[NSPrintInfo sharedPrintInfo] copy];
    NSSize paper = info.paperSize;
    const char *pdfPath = getenv("WB_PRINT_PDF_PATH");
    if (pdfPath != NULL && pdfPath[0] != '\0') {
        NSString *path = [NSString stringWithUTF8String:pdfPath];
        NSURL *url = path != nil ? [NSURL fileURLWithPath:path] : nil;
        CGRect media = CGRectMake(0, 0, paper.width, paper.height);
        CGContextRef pdf = url != nil
            ? CGPDFContextCreateWithURL((__bridge CFURLRef)url, &media, NULL)
            : NULL;
        if (pdf != NULL) {
            for (NSImage *image in g_print_pages) {
                CGImageRef cg = [image CGImageForProposedRect:NULL
                                                      context:nil hints:nil];
                CGPDFContextBeginPage(pdf, NULL);
                if (cg != NULL) {
                    CGContextDrawImage(pdf, media, cg);
                }
                CGPDFContextEndPage(pdf);
            }
            CGPDFContextClose(pdf);
            CGContextRelease(pdf);
            WBMacPrintAbort();
            return 1;
        }
        WBMacPrintAbort();
        return 0;
    }
    WBPrintView *view = [[WBPrintView alloc]
        initWithFrame:NSMakeRect(0, 0, paper.width, paper.height)];
    view.pages = g_print_pages;
    view.paperSize = paper;
    NSPrintOperation *operation = [NSPrintOperation
        printOperationWithView:view printInfo:info];
    operation.jobTitle = g_print_title;
    BOOL ok = [operation runOperation];
    WBMacPrintAbort();
    return ok ? 1 : 0;
}

void WBMacPrintAbort(void) {
    g_print_pages = nil;
    g_print_title = nil;
}

int WBMacRunPageLayout(void) {
    return [[NSPageLayout pageLayout]
        runModalWithPrintInfo:[NSPrintInfo sharedPrintInfo]] == NSModalResponseOK;
}
