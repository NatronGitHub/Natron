/* [do not merge] diagnostic for #2985: the OpenGL renderers of this Mac, and the vendor, renderer
 * and version of a legacy and of a 3.2 core CGL context (no window, no window server needed).
 * Build: clang -o glprobe diag_2985_glprobe.c -framework OpenGL */
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl.h>
#include <stdio.h>

static void
probe(const char* what, CGLPixelFormatAttribute profile)
{
    CGLPixelFormatAttribute attrs[] = { kCGLPFAOpenGLProfile, profile, kCGLPFAAllowOfflineRenderers, (CGLPixelFormatAttribute)0 };
    CGLPixelFormatObj pf = NULL;
    GLint npix = 0;
    CGLError e = CGLChoosePixelFormat(attrs, &pf, &npix);
    if (e != kCGLNoError || !pf) {
        printf("%s: CGLChoosePixelFormat: %s\n", what, CGLErrorString(e));
        return;
    }
    CGLContextObj ctx = NULL;
    e = CGLCreateContext(pf, NULL, &ctx);
    CGLDestroyPixelFormat(pf);
    if (e != kCGLNoError || !ctx) {
        printf("%s: CGLCreateContext: %s\n", what, CGLErrorString(e));
        return;
    }
    CGLSetCurrentContext(ctx);
    printf("%s: GL_VENDOR %s; GL_RENDERER %s; GL_VERSION %s\n", what,
           (const char*)glGetString(GL_VENDOR), (const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VERSION));
    CGLSetCurrentContext(NULL);
    CGLDestroyContext(ctx);
}

int
main(void)
{
    CGLRendererInfoObj info = NULL;
    GLint n = 0;
    if (CGLQueryRendererInfo(0xffffffff, &info, &n) == kCGLNoError) {
        printf("%d renderer(s)\n", (int)n);
        for (GLint i = 0; i < n; ++i) {
            GLint id = 0, accel = 0, online = 0, vram = 0;
            CGLDescribeRenderer(info, i, kCGLRPRendererID, &id);
            CGLDescribeRenderer(info, i, kCGLRPAccelerated, &accel);
            CGLDescribeRenderer(info, i, kCGLRPOnline, &online);
            CGLDescribeRenderer(info, i, kCGLRPVideoMemoryMegabytes, &vram);
            printf("  renderer %d: id 0x%08x, accelerated %d, online %d, VRAM %d MB\n", (int)i, (unsigned)id, (int)accel, (int)online, (int)vram);
        }
        CGLDestroyRendererInfo(info);
    } else {
        printf("CGLQueryRendererInfo failed\n");
    }
    probe("legacy", kCGLOGLPVersion_Legacy);
    probe("3.2 core", kCGLOGLPVersion_3_2_Core);

    return 0;
}
