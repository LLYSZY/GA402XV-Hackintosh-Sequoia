#include <CoreFoundation/CoreFoundation.h>
#include <CoreVideo/CoreVideo.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <stdbool.h>
#include <stddef.h>

typedef CVReturn (*CVPixelBufferPoolCreate_fn)(
    CFAllocatorRef allocator,
    CFDictionaryRef poolAttributes,
    CFDictionaryRef pixelBufferAttributes,
    CVPixelBufferPoolRef *poolOut);

typedef CVReturn (*CVPixelBufferCreate_fn)(
    CFAllocatorRef allocator,
    size_t width,
    size_t height,
    OSType pixelFormatType,
    CFDictionaryRef pixelBufferAttributes,
    CVPixelBufferRef *pixelBufferOut);

static CVPixelBufferPoolCreate_fn g_real_pool_create = NULL;
static CVPixelBufferCreate_fn g_real_pb_create = NULL;

static void resolve_real_corevideo(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        const char *cv_path =
            "/System/Library/Frameworks/CoreVideo.framework/Versions/A/CoreVideo";
        void *h = dlopen(cv_path, RTLD_LAZY | RTLD_NOLOAD);
        if (!h) {
            h = dlopen(cv_path, RTLD_LAZY);
        }
        if (h) {
            g_real_pool_create =
                (CVPixelBufferPoolCreate_fn)dlsym(h, "CVPixelBufferPoolCreate");
            g_real_pb_create =
                (CVPixelBufferCreate_fn)dlsym(h, "CVPixelBufferCreate");
        }
        if (!g_real_pool_create) {
            g_real_pool_create =
                (CVPixelBufferPoolCreate_fn)dlsym(RTLD_NEXT, "CVPixelBufferPoolCreate");
        }
        if (!g_real_pb_create) {
            g_real_pb_create =
                (CVPixelBufferCreate_fn)dlsym(RTLD_NEXT, "CVPixelBufferCreate");
        }
    });
}

static CFDictionaryRef ensure_iosurface_attrs(CFDictionaryRef attrs, bool *needsRelease) {
    if (attrs != NULL &&
        CFDictionaryContainsKey(attrs, kCVPixelBufferIOSurfacePropertiesKey)) {
        *needsRelease = false;
        return attrs;
    }

    CFMutableDictionaryRef patched = NULL;
    if (attrs != NULL) {
        patched = CFDictionaryCreateMutableCopy(kCFAllocatorDefault, 0, attrs);
    } else {
        patched = CFDictionaryCreateMutable(
            kCFAllocatorDefault,
            2,
            &kCFTypeDictionaryKeyCallBacks,
            &kCFTypeDictionaryValueCallBacks);
    }
    if (!patched) {
        *needsRelease = false;
        return attrs;
    }

    CFDictionaryRef empty = CFDictionaryCreate(
        kCFAllocatorDefault,
        NULL,
        NULL,
        0,
        &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks);
    if (empty) {
        CFDictionarySetValue(patched, kCVPixelBufferIOSurfacePropertiesKey, empty);
        CFRelease(empty);
    }

    if (!CFDictionaryContainsKey(patched, kCVPixelBufferMetalCompatibilityKey)) {
        CFDictionarySetValue(
            patched, kCVPixelBufferMetalCompatibilityKey, kCFBooleanTrue);
    }

    *needsRelease = true;
    return patched;
}

__attribute__((visibility("default")))
CVReturn CVPixelBufferPoolCreate(
    CFAllocatorRef allocator,
    CFDictionaryRef poolAttributes,
    CFDictionaryRef pixelBufferAttributes,
    CVPixelBufferPoolRef *poolOut) {
    resolve_real_corevideo();
    if (!g_real_pool_create) {
        return kCVReturnError;
    }

    bool releasePatched = false;
    CFDictionaryRef attrs =
        ensure_iosurface_attrs(pixelBufferAttributes, &releasePatched);
    CVReturn ret = g_real_pool_create(allocator, poolAttributes, attrs, poolOut);
    if (releasePatched && attrs) {
        CFRelease(attrs);
    }
    return ret;
}

__attribute__((visibility("default")))
CVReturn CVPixelBufferCreate(
    CFAllocatorRef allocator,
    size_t width,
    size_t height,
    OSType pixelFormatType,
    CFDictionaryRef pixelBufferAttributes,
    CVPixelBufferRef *pixelBufferOut) {
    resolve_real_corevideo();
    if (!g_real_pb_create) {
        return kCVReturnError;
    }

    bool releasePatched = false;
    CFDictionaryRef attrs =
        ensure_iosurface_attrs(pixelBufferAttributes, &releasePatched);
    CVReturn ret = g_real_pb_create(
        allocator, width, height, pixelFormatType, attrs, pixelBufferOut);
    if (releasePatched && attrs) {
        CFRelease(attrs);
    }
    return ret;
}
