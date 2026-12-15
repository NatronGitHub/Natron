// [do not merge] diagnostic for #2985: do system icons come back from IconServices? Prints the time
// taken by NSWorkspace iconForFile:@"/" and by drawing it and NSImageNameCaution into a bitmap.
#import <AppKit/AppKit.h>
#include <time.h>
static double t0;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void start(const char *what) { printf("%s ...\n", what); fflush(stdout); t0 = now(); }
static void done(const char *what) { printf("%s: %.3f s\n", what, now() - t0); fflush(stdout); }
int main(void) {
    @autoreleasepool {
        start("iconForFile:/"); NSImage *icon = [[NSWorkspace sharedWorkspace] iconForFile:@"/"]; done(icon ? "iconForFile:/" : "iconForFile:/ (nil)");
        NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:64 pixelsHigh:64 bitsPerSample:8 samplesPerPixel:4
                                 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        [NSGraphicsContext setCurrentContext:[NSGraphicsContext graphicsContextWithBitmapImageRep:rep]];
        start("draw iconForFile:/"); [icon drawInRect:NSMakeRect(0, 0, 64, 64)]; done("draw iconForFile:/");
        start("draw NSImageNameCaution"); NSImage *caution = [NSImage imageNamed:NSImageNameCaution];
        [caution drawInRect:NSMakeRect(0, 0, 64, 64)]; done(caution ? "draw NSImageNameCaution" : "draw NSImageNameCaution (nil)");
    }
    return 0;
}
