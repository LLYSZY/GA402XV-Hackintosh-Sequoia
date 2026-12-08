#import <Foundation/Foundation.h>
#import <IOSurface/IOSurface.h>
#import <objc/runtime.h>
#import <objc/message.h>
#import <mach/mach.h>
#import <mach/mach_vm.h>
#import <mach-o/dyld.h>
#import <mach-o/loader.h>
#import <mach-o/nlist.h>
#import <os/log.h>
#import <stdbool.h>
#import <stdint.h>
#import <string.h>

typedef void *(*MemcpyFn)(void *dst, const void *src, size_t n);
typedef BOOL (*SurfaceOutDirtiedIMP)(id self, SEL _cmd, BOOL dirtied);
typedef void (*SurfaceInIMP)(id self, SEL _cmd);
typedef id (*ParentTextureIMP)(id self, SEL _cmd);
typedef IOSurfaceRef (*IOSurfaceGetterIMP)(id self, SEL _cmd);
typedef NSUInteger (*IOSurfacePlaneGetterIMP)(id self, SEL _cmd);

static os_log_t g_log = NULL;
static uint64_t g_log_seq = 0;

static MemcpyFn g_orig_memcpy = memcpy;
static MemcpyFn g_orig_memmove = memmove;
static SurfaceOutDirtiedIMP g_orig_surfaceOutDirtied = NULL;
static SurfaceInIMP g_orig_surfaceIn = NULL;

static SEL g_sel_parentTexture = NULL;
static SEL g_sel_iosurface = NULL;
static SEL g_sel_iosurfacePlane = NULL;

static _Thread_local int t_out_depth = 0;
static _Thread_local uintptr_t t_out_base = 0;
static _Thread_local uintptr_t t_out_end = 0;
static _Thread_local IOSurfaceRef t_out_surf = NULL;
static _Thread_local NSUInteger t_out_plane = 0;
static _Thread_local int t_out_failed = 0;

static _Thread_local int t_in_depth = 0;
static _Thread_local uintptr_t t_in_base = 0;
static _Thread_local uintptr_t t_in_end = 0;
static _Thread_local int t_in_failed = 0;

static inline bool should_log_event(void) {
    uint64_t n = __atomic_fetch_add(&g_log_seq, 1, __ATOMIC_RELAXED);
    return (n < 32) || ((n % 1000) == 0);
}

static bool get_iosurface_span_from_ref(IOSurfaceRef surf, NSUInteger plane,
                                        uintptr_t *out_base, size_t *out_span) {
    if (!surf) return false;
    void *base = NULL;
    size_t bpr = 0;
    size_t height = 0;
    size_t plane_count = IOSurfaceGetPlaneCount(surf);
    size_t alloc_sz = IOSurfaceGetAllocSize(surf);

    if (plane_count > 0 && plane < plane_count) {
        base = IOSurfaceGetBaseAddressOfPlane(surf, plane);
        bpr = IOSurfaceGetBytesPerRowOfPlane(surf, plane);
        height = IOSurfaceGetHeightOfPlane(surf, plane);
    } else {
        base = IOSurfaceGetBaseAddress(surf);
        bpr = IOSurfaceGetBytesPerRow(surf);
        height = IOSurfaceGetHeight(surf);
    }

    if (!base) {
        *out_base = 0;
        *out_span = 0;
        return false;
    }

    size_t span = 0;
    if (bpr > 0 && height > 0) {
        if (__builtin_mul_overflow(bpr, height, &span)) {
            span = alloc_sz;
        }
        if (plane_count == 0 && alloc_sz > 0 && span > alloc_sz) {
            span = alloc_sz;
        }
    } else {
        span = alloc_sz;
    }

    if (span == 0) {
        *out_base = 0;
        *out_span = 0;
        return false;
    }

    *out_base = (uintptr_t)base;
    *out_span = span;
    return true;
}

static bool get_texture_surface_info(id tex, IOSurfaceRef *out_surf,
                                     NSUInteger *out_plane,
                                     uintptr_t *out_base, size_t *out_span) {
    if (!tex) return false;

    id root = tex;
    if (g_sel_parentTexture && [tex respondsToSelector:g_sel_parentTexture]) {
        ParentTextureIMP fn = (ParentTextureIMP)(void *)objc_msgSend;
        id p = fn(tex, g_sel_parentTexture);
        if (p) root = p;
    }

    if (!g_sel_iosurface || ![root respondsToSelector:g_sel_iosurface]) {
        return false;
    }
    IOSurfaceGetterIMP fn_surf = (IOSurfaceGetterIMP)(void *)objc_msgSend;
    IOSurfaceRef surf = fn_surf(root, g_sel_iosurface);
    if (!surf) return false;

    NSUInteger plane = 0;
    if (g_sel_iosurfacePlane && [root respondsToSelector:g_sel_iosurfacePlane]) {
        IOSurfacePlaneGetterIMP fn_plane = (IOSurfacePlaneGetterIMP)(void *)objc_msgSend;
        plane = fn_plane(root, g_sel_iosurfacePlane);
    }

    *out_surf = surf;
    *out_plane = plane;
    get_iosurface_span_from_ref(surf, plane, out_base, out_span);
    return true;
}

static bool vm_range_accessible(uintptr_t start, size_t len, vm_prot_t req_prot,
                                kern_return_t *out_kr, vm_prot_t *out_prot) {
    if (len == 0) return true;
    if (start > UINTPTR_MAX - len) return false;
    uintptr_t end = start + len;
    uintptr_t cur = start;

    while (cur < end) {
        mach_vm_address_t r_addr = (mach_vm_address_t)cur;
        mach_vm_size_t r_size = 0;
        vm_region_basic_info_data_64_t info;
        mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
        mach_port_t obj_name = MACH_PORT_NULL;

        kern_return_t kr = mach_vm_region(
            mach_task_self(), &r_addr, &r_size, VM_REGION_BASIC_INFO_64,
            (vm_region_info_t)&info, &count, &obj_name);
        if (obj_name != MACH_PORT_NULL) {
            mach_port_deallocate(mach_task_self(), obj_name);
        }

        if (kr != KERN_SUCCESS) {
            if (out_kr) *out_kr = kr;
            if (out_prot) *out_prot = 0;
            return false;
        }
        if (r_addr > cur || r_size == 0) {
            if (out_kr) *out_kr = KERN_INVALID_ADDRESS;
            if (out_prot) *out_prot = 0;
            return false;
        }
        if ((info.protection & req_prot) != req_prot) {
            if (out_kr) *out_kr = KERN_PROTECTION_FAILURE;
            if (out_prot) *out_prot = info.protection;
            return false;
        }
        if (r_addr + r_size <= cur) return false;
        cur = (uintptr_t)(r_addr + r_size);
    }
    return true;
}

static void lazy_resolve_out_span_if_needed(void) {
    if (t_out_base != 0 || t_out_surf == NULL) return;
    uintptr_t base = 0;
    size_t span = 0;
    if (get_iosurface_span_from_ref(t_out_surf, t_out_plane, &base, &span) &&
        base <= UINTPTR_MAX - span) {
        t_out_base = base;
        t_out_end = base + span;
    }
}

static inline void *guarded_copy_impl(void *dst, const void *src, size_t n,
                                      MemcpyFn orig_fn) {
    if (__builtin_expect(t_out_depth == 0 && t_in_depth == 0, 1)) {
        return orig_fn(dst, src, n);
    }

    if (t_out_depth > 0) {
        if (t_out_base == 0 && t_out_surf != NULL) {
            lazy_resolve_out_span_if_needed();
        }
        uintptr_t d = (uintptr_t)dst;
        if (t_out_base != 0 && d >= t_out_base && d <= t_out_end &&
            n <= (t_out_end - d)) {
            if (n == 0) return dst;
            if (t_out_failed) return dst;

            if (n <= (size_t)UINT32_MAX) {
                kern_return_t kr = mach_vm_write(
                    mach_task_self(), (mach_vm_address_t)d,
                    (vm_offset_t)src, (mach_msg_type_number_t)n);
                if (kr != KERN_SUCCESS) {
                    t_out_failed = 1;
                    if (g_log && should_log_event()) {
                        os_log_error(g_log,
                            "blocked unsafe IOSurface write dst=%p len=%zu kr=%d",
                            dst, n, kr);
                    }
                }
                return dst;
            }
        }
    }

    if (t_in_depth > 0) {
        uintptr_t s = (uintptr_t)src;
        if (t_in_base != 0 && s >= t_in_base && s <= t_in_end &&
            n <= (t_in_end - s)) {
            if (n == 0) return dst;
            if (t_in_failed) {
                memset(dst, 0, n);
                return dst;
            }
            mach_vm_size_t out_size = 0;
            kern_return_t kr = mach_vm_read_overwrite(
                mach_task_self(), (mach_vm_address_t)s,
                (mach_vm_size_t)n, (mach_vm_address_t)dst, &out_size);
            if (kr != KERN_SUCCESS || out_size != (mach_vm_size_t)n) {
                t_in_failed = 1;
                memset(dst, 0, n);
                if (g_log && should_log_event()) {
                    os_log_error(g_log,
                        "blocked unsafe IOSurface read src=%p len=%zu kr=%d",
                        src, n, kr);
                }
            }
            return dst;
        }
    }

    return orig_fn(dst, src, n);
}

static void *nvmtl_guarded_memcpy(void *dst, const void *src, size_t n) {
    return guarded_copy_impl(dst, src, n, g_orig_memcpy);
}

static void *nvmtl_guarded_memmove(void *dst, const void *src, size_t n) {
    return guarded_copy_impl(dst, src, n, g_orig_memmove);
}

static BOOL hooked_nvmtlSurfaceOutDirtied(id self, SEL _cmd, BOOL dirtied) {
    IOSurfaceRef surf = NULL;
    NSUInteger plane = 0;
    uintptr_t base = 0;
    size_t span = 0;

    if (get_texture_surface_info(self, &surf, &plane, &base, &span) && base != 0) {
        kern_return_t kr = KERN_SUCCESS;
        vm_prot_t prot = 0;
        if (!vm_range_accessible(base, span, VM_PROT_WRITE, &kr, &prot)) {
            if (g_log && should_log_event()) {
                os_log_error(g_log,
                    "skipping nvmtlSurfaceOutDirtied: invalid/non-writable IOSurface VM base=%p span=%zu kr=%d prot=0x%x",
                    (void *)base, span, kr, prot);
            }
            return NO;
        }
    }

    uintptr_t prev_base = t_out_base;
    uintptr_t prev_end = t_out_end;
    IOSurfaceRef prev_surf = t_out_surf;
    NSUInteger prev_plane = t_out_plane;
    int prev_failed = t_out_failed;

    t_out_surf = surf;
    t_out_plane = plane;
    if (base != 0 && base <= UINTPTR_MAX - span) {
        t_out_base = base;
        t_out_end = base + span;
    } else {
        t_out_base = 0;
        t_out_end = 0;
    }
    t_out_failed = 0;
    t_out_depth++;

    BOOL ok = g_orig_surfaceOutDirtied(self, _cmd, dirtied);
    if (t_out_failed) {
        ok = NO;
    }

    t_out_depth--;
    t_out_base = prev_base;
    t_out_end = prev_end;
    t_out_surf = prev_surf;
    t_out_plane = prev_plane;
    t_out_failed = prev_failed;
    return ok;
}

static void hooked_nvmtlSurfaceIn(id self, SEL _cmd) {
    IOSurfaceRef surf = NULL;
    NSUInteger plane = 0;
    uintptr_t base = 0;
    size_t span = 0;

    if (get_texture_surface_info(self, &surf, &plane, &base, &span) && base != 0) {
        kern_return_t kr = KERN_SUCCESS;
        vm_prot_t prot = 0;
        if (!vm_range_accessible(base, span, VM_PROT_READ, &kr, &prot)) {
            if (g_log && should_log_event()) {
                os_log_error(g_log,
                    "skipping nvmtlSurfaceIn: unreadable IOSurface VM base=%p span=%zu kr=%d prot=0x%x",
                    (void *)base, span, kr, prot);
            }
            return;
        }
    }

    uintptr_t prev_base = t_in_base;
    uintptr_t prev_end = t_in_end;
    int prev_failed = t_in_failed;

    if (base != 0 && base <= UINTPTR_MAX - span) {
        t_in_base = base;
        t_in_end = base + span;
    } else {
        t_in_base = 0;
        t_in_end = 0;
    }
    t_in_failed = 0;
    t_in_depth++;

    g_orig_surfaceIn(self, _cmd);

    t_in_depth--;
    t_in_base = prev_base;
    t_in_end = prev_end;
    t_in_failed = prev_failed;
}

static bool patch_got_slot(void **slot, void *replacement) {
    mach_vm_address_t page = (mach_vm_address_t)trunc_page((uintptr_t)slot);
    mach_vm_address_t r_addr = page;
    mach_vm_size_t r_size = 0;
    vm_region_basic_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t obj_name = MACH_PORT_NULL;

    vm_prot_t orig_prot = VM_PROT_READ;
    kern_return_t kr = mach_vm_region(
        mach_task_self(), &r_addr, &r_size, VM_REGION_BASIC_INFO_64,
        (vm_region_info_t)&info, &count, &obj_name);
    if (obj_name != MACH_PORT_NULL) {
        mach_port_deallocate(mach_task_self(), obj_name);
    }
    if (kr == KERN_SUCCESS) {
        orig_prot = info.protection;
    }

    bool need_protect = ((orig_prot & VM_PROT_WRITE) == 0);
    if (need_protect) {
        kr = mach_vm_protect(mach_task_self(), page, PAGE_SIZE, FALSE,
                             VM_PROT_READ | VM_PROT_WRITE);
        if (kr != KERN_SUCCESS) {
            kr = mach_vm_protect(mach_task_self(), page, PAGE_SIZE, FALSE,
                                 VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
        }
        if (kr != KERN_SUCCESS) {
            if (g_log) {
                os_log_error(g_log, "mach_vm_protect RW failed on %p: kr=%d", slot, kr);
            }
            return false;
        }
    }

    *slot = replacement;

    if (need_protect) {
        mach_vm_protect(mach_task_self(), page, PAGE_SIZE, FALSE, orig_prot);
    }
    return true;
}

static bool ends_with(const char *str, const char *suffix) {
    if (!str || !suffix) return false;
    size_t slen = strlen(str);
    size_t flen = strlen(suffix);
    if (slen < flen) return false;
    return strcmp(str + slen - flen, suffix) == 0;
}

static int rebind_nvmtl_driver_memcpy(void) {
    int patched = 0;
    uint32_t img_count = _dyld_image_count();

    for (uint32_t i = 0; i < img_count; i++) {
        const char *img_name = _dyld_get_image_name(i);
        if (!ends_with(img_name, "/NVMTLDriver")) continue;

        const struct mach_header_64 *mh =
            (const struct mach_header_64 *)_dyld_get_image_header(i);
        if (!mh || mh->magic != MH_MAGIC_64) continue;

        intptr_t slide = _dyld_get_image_vmaddr_slide(i);
        const struct segment_command_64 *linkedit_seg = NULL;
        const struct symtab_command *symtab = NULL;
        const struct dysymtab_command *dysymtab = NULL;

        const uint8_t *cmd_ptr = (const uint8_t *)(mh + 1);
        for (uint32_t c = 0; c < mh->ncmds; c++) {
            const struct load_command *lc = (const struct load_command *)cmd_ptr;
            if (lc->cmd == LC_SEGMENT_64) {
                const struct segment_command_64 *seg =
                    (const struct segment_command_64 *)lc;
                if (strcmp(seg->segname, SEG_LINKEDIT) == 0) {
                    linkedit_seg = seg;
                }
            } else if (lc->cmd == LC_SYMTAB) {
                symtab = (const struct symtab_command *)lc;
            } else if (lc->cmd == LC_DYSYMTAB) {
                dysymtab = (const struct dysymtab_command *)lc;
            }
            cmd_ptr += lc->cmdsize;
        }

        if (!linkedit_seg || !symtab || !dysymtab) {
            if (g_log) {
                os_log_error(g_log, "NVMTLDriver missing LINKEDIT/SYMTAB/DYSYMTAB");
            }
            return 0;
        }

        uintptr_t linkedit_base =
            (uintptr_t)slide + (uintptr_t)linkedit_seg->vmaddr -
            (uintptr_t)linkedit_seg->fileoff;
        const struct nlist_64 *syms =
            (const struct nlist_64 *)(linkedit_base + symtab->symoff);
        const char *strtab = (const char *)(linkedit_base + symtab->stroff);
        const uint32_t *indirect_syms =
            (const uint32_t *)(linkedit_base + dysymtab->indirectsymoff);

        cmd_ptr = (const uint8_t *)(mh + 1);
        for (uint32_t c = 0; c < mh->ncmds; c++) {
            const struct load_command *lc = (const struct load_command *)cmd_ptr;
            if (lc->cmd == LC_SEGMENT_64) {
                const struct segment_command_64 *seg =
                    (const struct segment_command_64 *)lc;
                if (strcmp(seg->segname, "__DATA_CONST") == 0 ||
                    strcmp(seg->segname, "__DATA") == 0) {
                    const struct section_64 *secs =
                        (const struct section_64 *)(seg + 1);
                    for (uint32_t s = 0; s < seg->nsects; s++) {
                        uint32_t stype = secs[s].flags & SECTION_TYPE;
                        if (stype != S_NON_LAZY_SYMBOL_POINTERS &&
                            stype != S_LAZY_SYMBOL_POINTERS) {
                            continue;
                        }
                        if (secs[s].reserved1 >= dysymtab->nindirectsyms) continue;

                        uint32_t count = (uint32_t)(secs[s].size / sizeof(void *));
                        if (secs[s].reserved1 + count > dysymtab->nindirectsyms) {
                            count = dysymtab->nindirectsyms - secs[s].reserved1;
                        }
                        const uint32_t *ind = indirect_syms + secs[s].reserved1;
                        void **ptrs = (void **)((uintptr_t)slide + secs[s].addr);

                        for (uint32_t j = 0; j < count; j++) {
                            uint32_t sym_idx = ind[j];
                            if ((sym_idx & (INDIRECT_SYMBOL_ABS | INDIRECT_SYMBOL_LOCAL)) != 0) {
                                continue;
                            }
                            if (sym_idx >= symtab->nsyms) continue;
                            uint32_t strx = syms[sym_idx].n_un.n_strx;
                            if (strx >= symtab->strsize) continue;
                            const char *sname = strtab + strx;

                            if (strcmp(sname, "_memcpy") == 0) {
                                if (ptrs[j] != (void *)nvmtl_guarded_memcpy) {
                                    if (ptrs[j] && g_orig_memcpy == memcpy) {
                                        g_orig_memcpy = (MemcpyFn)ptrs[j];
                                    }
                                    if (patch_got_slot(&ptrs[j], (void *)nvmtl_guarded_memcpy)) {
                                        patched++;
                                    }
                                }
                            } else if (strcmp(sname, "_memmove") == 0) {
                                if (ptrs[j] != (void *)nvmtl_guarded_memmove) {
                                    if (ptrs[j] && g_orig_memmove == memmove) {
                                        g_orig_memmove = (MemcpyFn)ptrs[j];
                                    }
                                    if (patch_got_slot(&ptrs[j], (void *)nvmtl_guarded_memmove)) {
                                        patched++;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            cmd_ptr += lc->cmdsize;
        }
    }

    return patched;
}

__attribute__((constructor))
static void nvmtl_surface_guard_init(void) {
    g_log = os_log_create("com.ga402xv.nvmtlfix", "guard");

    g_sel_parentTexture = sel_registerName("parentTexture");
    g_sel_iosurface = sel_registerName("iosurface");
    g_sel_iosurfacePlane = sel_registerName("iosurfacePlane");

    int patched_got = rebind_nvmtl_driver_memcpy();

    int swizzled = 0;
    Class cls = objc_getClass("NVMTLTexture");
    if (cls) {
        Method m_out = class_getInstanceMethod(
            cls, sel_registerName("nvmtlSurfaceOutDirtied:"));
        if (m_out) {
            g_orig_surfaceOutDirtied = (SurfaceOutDirtiedIMP)method_setImplementation(
                m_out, (IMP)hooked_nvmtlSurfaceOutDirtied);
            swizzled++;
        }

        Method m_in = class_getInstanceMethod(
            cls, sel_registerName("nvmtlSurfaceIn"));
        if (m_in) {
            g_orig_surfaceIn = (SurfaceInIMP)method_setImplementation(
                m_in, (IMP)hooked_nvmtlSurfaceIn);
            swizzled++;
        }
    }

    if (g_log) {
        os_log_info(g_log,
            "initialized ga402xv-nvmtl-fix (got_patched=%d, swizzled=%d)",
            patched_got, swizzled);
    }
}
