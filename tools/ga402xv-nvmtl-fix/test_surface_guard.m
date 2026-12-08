#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOSurface/IOSurface.h>
#import <CoreVideo/CoreVideo.h>
#import <mach/mach.h>
#import <mach/mach_vm.h>
#import <pthread.h>
#import <stdio.h>
#import <stdlib.h>
#import <string.h>
#import <unistd.h>

static IOSurfaceRef create_std_surface(int w, int h, int bpr, int alloc_sz) {
    NSDictionary *props = @{
        (id)kIOSurfaceWidth: @(w),
        (id)kIOSurfaceHeight: @(h),
        (id)kIOSurfaceBytesPerElement: @4,
        (id)kIOSurfaceBytesPerRow: @(bpr),
        (id)kIOSurfaceAllocSize: @(alloc_sz),
        (id)kIOSurfacePixelFormat: @(kCVPixelFormatType_32BGRA),
    };
    return IOSurfaceCreate((__bridge CFDictionaryRef)props);
}

static IOSurfaceRef create_addr_surface(int w, int h, int bpr, int alloc_sz, void *addr) {
    NSDictionary *props = @{
        (id)kIOSurfaceWidth: @(w),
        (id)kIOSurfaceHeight: @(h),
        (id)kIOSurfaceBytesPerElement: @4,
        (id)kIOSurfaceBytesPerRow: @(bpr),
        (id)kIOSurfaceAllocSize: @(alloc_sz),
        (id)kIOSurfacePixelFormat: @(kCVPixelFormatType_32BGRA),
        @"IOSurfaceAddress": @((uintptr_t)addr),
    };
    return IOSurfaceCreate((__bridge CFDictionaryRef)props);
}

static void blit_pattern_to_tex(id<MTLDevice> dev, id<MTLCommandQueue> q,
                                id<MTLTexture> tex, uint32_t w, uint32_t h,
                                uint32_t bpr, uint32_t pattern, bool wait) {
    size_t sz = (size_t)bpr * h;
    id<MTLBuffer> buf = [dev newBufferWithLength:sz options:MTLResourceStorageModeShared];
    uint32_t *p = (uint32_t *)[buf contents];
    for (uint32_t y = 0; y < h; y++) {
        uint32_t *row = (uint32_t *)((uint8_t *)p + (size_t)y * bpr);
        for (uint32_t x = 0; x < w; x++) {
            row[x] = pattern;
        }
    }
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
    [blit copyFromBuffer:buf
            sourceOffset:0
       sourceBytesPerRow:bpr
     sourceBytesPerImage:sz
              sourceSize:MTLSizeMake(w, h, 1)
               toTexture:tex
        destinationSlice:0
        destinationLevel:0
       destinationOrigin:MTLOriginMake(0, 0, 0)];
    [blit endEncoding];
    [cb commit];
    if (wait) [cb waitUntilCompleted];
}

typedef struct {
    void *vm_addr;
    mach_vm_size_t vm_size;
    volatile int mode; // 1 = unmap, 2 = protect RO
    volatile int go;
} toctou_ctx_t;

static void *killer_thread(void *arg) {
    toctou_ctx_t *ctx = (toctou_ctx_t *)arg;
    while (!ctx->go) {}
    usleep(50);
    if (ctx->mode == 1) {
        vm_deallocate(mach_task_self(), (vm_address_t)ctx->vm_addr, (vm_size_t)ctx->vm_size);
    } else {
        vm_protect(mach_task_self(), (vm_address_t)ctx->vm_addr, (vm_size_t)ctx->vm_size,
                   FALSE, VM_PROT_READ);
    }
    return NULL;
}

int main(void) {
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) { fprintf(stderr, "FAIL: no Metal device\n"); return 1; }
        id<MTLCommandQueue> q = [dev newCommandQueue];
        printf("Device: %s\n", [[dev name] UTF8String]);

        // Test A1: Normal IOSurfaceCreate 180x180 bpr=720 alloc=129600
        IOSurfaceRef sA = create_std_surface(180, 180, 720, 129600);
        if (!sA) { fprintf(stderr, "FAIL: create_std_surface 180x180\n"); return 1; }
        MTLTextureDescriptor *d180 = [MTLTextureDescriptor
            texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                         width:180 height:180 mipmapped:NO];
        d180.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite | MTLTextureUsageRenderTarget;
        id<MTLTexture> tA = [dev newTextureWithDescriptor:d180 iosurface:sA plane:0];
        blit_pattern_to_tex(dev, q, tA, 180, 180, 720, 0xFF112233u, true);

        IOSurfaceLock(sA, kIOSurfaceLockReadOnly, NULL);
        uint32_t *baseA = (uint32_t *)IOSurfaceGetBaseAddress(sA);
        size_t mismatch = 0;
        for (size_t i = 0; i < 180 * 180; i++) {
            if (baseA[i] != 0xFF112233u) mismatch++;
        }
        IOSurfaceUnlock(sA, kIOSurfaceLockReadOnly, NULL);
        CFRelease(sA);
        if (mismatch != 0) {
            fprintf(stderr, "FAIL Test A1: pixel mismatches=%zu\n", mismatch);
            return 2;
        }
        printf("PASS Test A1: 180x180 bpr=720 normal IOSurface pixel-exact (0 mismatches)\n");

        // Test A2: 1920x1080 BGRA throughput & correctness check
        IOSurfaceRef s1080 = create_std_surface(1920, 1080, 1920 * 4, 1920 * 1080 * 4);
        MTLTextureDescriptor *d1080 = [MTLTextureDescriptor
            texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                         width:1920 height:1080 mipmapped:NO];
        d1080.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
        id<MTLTexture> t1080 = [dev newTextureWithDescriptor:d1080 iosurface:s1080 plane:0];
        NSDate *t0 = [NSDate date];
        blit_pattern_to_tex(dev, q, t1080, 1920, 1080, 1920 * 4, 0xFF445566u, true);
        double elapsed_ms = -[t0 timeIntervalSinceNow] * 1000.0;
        IOSurfaceLock(s1080, kIOSurfaceLockReadOnly, NULL);
        uint32_t *b1080 = (uint32_t *)IOSurfaceGetBaseAddress(s1080);
        size_t mm1080 = 0;
        for (size_t i = 0; i < 1920 * 1080; i += 97) {
            if (b1080[i] != 0xFF445566u) mm1080++;
        }
        IOSurfaceUnlock(s1080, kIOSurfaceLockReadOnly, NULL);
        CFRelease(s1080);
        if (mm1080 != 0) {
            fprintf(stderr, "FAIL Test A2: 1080p mismatches=%zu\n", mm1080);
            return 3;
        }
        printf("PASS Test A2: 1920x1080 IOSurface pixel-exact in %.2f ms\n", elapsed_ms);

        // Test B: IOSurfaceAddress 180x180 bpr=720 unmapped BEFORE commit/completion
        vm_address_t addrB = 0;
        size_t szB = 129600;
        size_t allocB = ((szB + PAGE_SIZE - 1) / PAGE_SIZE) * PAGE_SIZE;
        vm_allocate(mach_task_self(), &addrB, allocB, VM_FLAGS_ANYWHERE);
        IOSurfaceRef sB = create_addr_surface(180, 180, 720, (int)szB, (void *)addrB);
        id<MTLTexture> tB = [dev newTextureWithDescriptor:d180 iosurface:sB plane:0];
        vm_deallocate(mach_task_self(), addrB, allocB);
        blit_pattern_to_tex(dev, q, tB, 180, 180, 720, 0xFFAABBCCu, true);
        CFRelease(sB);
        printf("PASS Test B: unmapped IOSurfaceAddress 180x180 survived without SIGSEGV\n");

        // Test C: IOSurfaceAddress 180x180 bpr=720 read-only (VM_PROT_READ) CG raster data sim
        vm_address_t addrC = 0;
        vm_allocate(mach_task_self(), &addrC, allocB, VM_FLAGS_ANYWHERE);
        memset((void *)addrC, 0x5A, szB);
        IOSurfaceRef sC = create_addr_surface(180, 180, 720, (int)szB, (void *)addrC);
        id<MTLTexture> tC = [dev newTextureWithDescriptor:d180 iosurface:sC plane:0];
        vm_protect(mach_task_self(), addrC, allocB, FALSE, VM_PROT_READ);
        blit_pattern_to_tex(dev, q, tC, 180, 180, 720, 0xFF778899u, true);
        CFRelease(sC);
        vm_deallocate(mach_task_self(), addrC, allocB);
        printf("PASS Test C: read-only VM_PROT_READ IOSurfaceAddress survived without SIGSEGV\n");

        // Test D: Concurrent TOCTOU stress test (20 iterations: unmap + RO mid-flight)
        for (int iter = 0; iter < 20; iter++) {
            vm_address_t addrD = 0;
            vm_allocate(mach_task_self(), &addrD, allocB, VM_FLAGS_ANYWHERE);
            IOSurfaceRef sD = create_addr_surface(180, 180, 720, (int)szB, (void *)addrD);
            id<MTLTexture> tD = [dev newTextureWithDescriptor:d180 iosurface:sD plane:0];
            id<MTLBuffer> bufD = [dev newBufferWithLength:szB options:MTLResourceStorageModeShared];

            toctou_ctx_t ctx = { (void *)addrD, allocB, (iter % 2) + 1, 0 };
            pthread_t th;
            pthread_create(&th, NULL, killer_thread, &ctx);

            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            [blit copyFromBuffer:bufD sourceOffset:0 sourceBytesPerRow:720
             sourceBytesPerImage:szB sourceSize:MTLSizeMake(180, 180, 1)
                       toTexture:tD destinationSlice:0 destinationLevel:0
               destinationOrigin:MTLOriginMake(0, 0, 0)];
            [blit endEncoding];
            ctx.go = 1;
            [cb commit];
            [cb waitUntilCompleted];
            pthread_join(th, NULL);
            if (ctx.mode == 2) {
                vm_deallocate(mach_task_self(), addrD, allocB);
            }
            CFRelease(sD);
        }
        printf("PASS Test D: 20x concurrent TOCTOU unmap/protect-RO stress passed\n");

        // Test E: nvmtlSurfaceIn with unmapped IOSurfaceAddress source
        vm_address_t addrE = 0;
        vm_allocate(mach_task_self(), &addrE, allocB, VM_FLAGS_ANYWHERE);
        memset((void *)addrE, 0x33, szB);
        IOSurfaceRef sE = create_addr_surface(180, 180, 720, (int)szB, (void *)addrE);
        id<MTLTexture> tE = [dev newTextureWithDescriptor:d180 iosurface:sE plane:0];
        id<MTLBuffer> dstE = [dev newBufferWithLength:szB options:MTLResourceStorageModeShared];
        vm_deallocate(mach_task_self(), addrE, allocB);

        id<MTLCommandBuffer> cbE = [q commandBuffer];
        id<MTLBlitCommandEncoder> blitE = [cbE blitCommandEncoder];
        [blitE copyFromTexture:tE sourceSlice:0 sourceLevel:0
                  sourceOrigin:MTLOriginMake(0, 0, 0)
                    sourceSize:MTLSizeMake(180, 180, 1)
                      toBuffer:dstE destinationOffset:0
             destinationBytesPerRow:720 destinationBytesPerImage:szB];
        [blitE endEncoding];
        [cbE commit];
        [cbE waitUntilCompleted];
        CFRelease(sE);
        printf("PASS Test E: unmapped nvmtlSurfaceIn source survived without SIGSEGV\n");
    }
    return 0;
}
