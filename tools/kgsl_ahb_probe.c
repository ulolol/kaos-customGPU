#include <android/hardware_buffer.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "msm_kgsl.h"

typedef struct native_handle {
    int version;
    int numFds;
    int numInts;
    int data[];
} native_handle_t;

static int get_prop_u32(int fd, unsigned int type, uint32_t *out) {
    *out = 0;
    struct kgsl_device_getproperty prop = {
        .type = type,
        .value = out,
        .sizebytes = sizeof(*out),
    };
    return ioctl(fd, IOCTL_KGSL_DEVICE_GETPROPERTY, &prop);
}

static int get_prop_u64(int fd, unsigned int type, uint64_t *out) {
    *out = 0;
    struct kgsl_device_getproperty prop = {
        .type = type,
        .value = out,
        .sizebytes = sizeof(*out),
    };
    return ioctl(fd, IOCTL_KGSL_DEVICE_GETPROPERTY, &prop);
}

static void probe_kgsl(void) {
    int fd = open("/dev/kgsl-3d0", O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        printf("KGSL open failed: %d (%s)\n", errno, strerror(errno));
        return;
    }

    struct kgsl_devinfo info = {0};
    struct kgsl_device_getproperty prop = {
        .type = KGSL_PROP_DEVICE_INFO,
        .value = &info,
        .sizebytes = sizeof(info),
    };
    if (ioctl(fd, IOCTL_KGSL_DEVICE_GETPROPERTY, &prop) == 0) {
        printf("KGSL_PROP_DEVICE_INFO: device_id=%u chip_id=0x%08x mmu=%u gmem_base=0x%lx gpu_id=%u gmem_size=0x%zx (%zu KiB)\n",
               info.device_id, info.chip_id, info.mmu_enabled, info.gmem_gpubaseaddr,
               info.gpu_id, info.gmem_sizebytes, info.gmem_sizebytes / 1024);
    } else {
        printf("KGSL_PROP_DEVICE_INFO failed: %d\n", errno);
    }

    struct {
        unsigned int id;
        const char *name;
    } u32_props[] = {
        {KGSL_PROP_MMU_ENABLE, "KGSL_PROP_MMU_ENABLE"},
        {KGSL_PROP_HIGHEST_BANK_BIT, "KGSL_PROP_HIGHEST_BANK_BIT"},
        {KGSL_PROP_DEVICE_BITNESS, "KGSL_PROP_DEVICE_BITNESS"},
        {KGSL_PROP_MIN_ACCESS_LENGTH, "KGSL_PROP_MIN_ACCESS_LENGTH"},
        {KGSL_PROP_UBWC_MODE, "KGSL_PROP_UBWC_MODE"},
        {KGSL_PROP_SPEED_BIN, "KGSL_PROP_SPEED_BIN"},
        {KGSL_PROP_GAMING_BIN, "KGSL_PROP_GAMING_BIN"},
        {KGSL_PROP_VK_DEVICE_ID, "KGSL_PROP_VK_DEVICE_ID"},
        {KGSL_PROP_IS_LPAC_ENABLED, "KGSL_PROP_IS_LPAC_ENABLED"},
        {KGSL_PROP_IS_RAYTRACING_ENABLED, "KGSL_PROP_IS_RAYTRACING_ENABLED"},
        {KGSL_PROP_IS_FASTBLEND_ENABLED, "KGSL_PROP_IS_FASTBLEND_ENABLED"},
        {KGSL_PROP_IS_AQE_ENABLED, "KGSL_PROP_IS_AQE_ENABLED"},
        {KGSL_PROP_SECURE_CTXT_SUPPORT, "KGSL_PROP_SECURE_CTXT_SUPPORT"},
    };
    for (size_t i = 0; i < sizeof(u32_props) / sizeof(u32_props[0]); i++) {
        uint32_t v = 0;
        int rc = get_prop_u32(fd, u32_props[i].id, &v);
        printf("%-32s: rc=%d val=%u (0x%x)\n", u32_props[i].name, rc, v, v);
    }

    uint64_t v64 = 0;
    if (get_prop_u64(fd, KGSL_PROP_UCHE_GMEM_VADDR, &v64) == 0)
        printf("%-32s: 0x%" PRIx64 "\n", "KGSL_PROP_UCHE_GMEM_VADDR", v64);
    if (get_prop_u64(fd, KGSL_PROP_GPU_VA64_SIZE, &v64) == 0)
        printf("%-32s: 0x%" PRIx64 "\n", "KGSL_PROP_GPU_VA64_SIZE", v64);

    char gpu_model[64] = {0};
    struct kgsl_device_getproperty mprop = {
        .type = KGSL_PROP_GPU_MODEL,
        .value = gpu_model,
        .sizebytes = sizeof(gpu_model),
    };
    if (ioctl(fd, IOCTL_KGSL_DEVICE_GETPROPERTY, &mprop) == 0)
        printf("%-32s: '%s'\n", "KGSL_PROP_GPU_MODEL", gpu_model);

    struct kgsl_version ver = {0};
    struct kgsl_device_getproperty vprop = {
        .type = KGSL_PROP_VERSION,
        .value = &ver,
        .sizebytes = sizeof(ver),
    };
    if (ioctl(fd, IOCTL_KGSL_DEVICE_GETPROPERTY, &vprop) == 0)
        printf("KGSL_PROP_VERSION               : drv=%u.%u dev=%u.%u\n",
               ver.drv_major, ver.drv_minor, ver.dev_major, ver.dev_minor);

    // Test IOCOHERENT allocation
    struct kgsl_gpuobj_alloc alloc = {
        .size = 4096,
        .flags = KGSL_MEMFLAGS_IOCOHERENT | KGSL_MEMFLAGS_USE_CPU_MAP,
    };
    int arc = ioctl(fd, IOCTL_KGSL_GPUOBJ_ALLOC, &alloc);
    printf("GPUOBJ_ALLOC(IOCOHERENT|USE_CPU_MAP): rc=%d errno=%d returned_flags=0x%llx id=%u\n",
           arc, arc < 0 ? errno : 0, (unsigned long long)alloc.flags, alloc.id);
    if (arc == 0) {
        struct kgsl_gpuobj_free fr = {.id = alloc.id};
        ioctl(fd, IOCTL_KGSL_GPUOBJ_FREE, &fr);
    }

    // Test TIMELINE_CREATE / DESTROY
    struct kgsl_timeline_create tc = {.seqno = 0};
    int trc = ioctl(fd, IOCTL_KGSL_TIMELINE_CREATE, &tc);
    printf("IOCTL_KGSL_TIMELINE_CREATE      : rc=%d errno=%d id=%u\n", trc, trc < 0 ? errno : 0, tc.id);
    if (trc == 0) {
        uint32_t tid = tc.id;
        ioctl(fd, IOCTL_KGSL_TIMELINE_DESTROY, &tid);
    }

    close(fd);
}

static void dump_ahb(const char *label, uint32_t w, uint32_t h, uint32_t fmt, uint64_t usage) {
    AHardwareBuffer_Desc desc = {
        .width = w,
        .height = h,
        .layers = 1,
        .format = fmt,
        .usage = usage,
    };
    AHardwareBuffer *ahb = NULL;
    int rc = AHardwareBuffer_allocate(&desc, &ahb);
    printf("\n--- AHB [%s] (%ux%u fmt=0x%x usage=0x%" PRIx64 ") rc=%d ---\n",
           label, w, h, fmt, usage, rc);
    if (rc != 0 || !ahb) return;

    AHardwareBuffer_Desc actual = {0};
    AHardwareBuffer_describe(ahb, &actual);
    printf("  describe: %ux%u layers=%u fmt=0x%x usage=0x%" PRIx64 " stride=%u\n",
           actual.width, actual.height, actual.layers, actual.format, actual.usage, actual.stride);

    typedef const native_handle_t *(*get_nh_fn)(const AHardwareBuffer *);
    static get_nh_fn p_get_nh = NULL;
    if (!p_get_nh) {
        p_get_nh = (get_nh_fn)dlsym(RTLD_DEFAULT, "AHardwareBuffer_getNativeHandle");
        if (!p_get_nh) {
            void *h = dlopen("libnativewindow.so", RTLD_NOW);
            if (h) p_get_nh = (get_nh_fn)dlsym(h, "AHardwareBuffer_getNativeHandle");
        }
    }
    const native_handle_t *nh = p_get_nh ? p_get_nh(ahb) : NULL;
    if (nh) {
        printf("  handle: version=%d numFds=%d numInts=%d\n", nh->version, nh->numFds, nh->numInts);
        for (int i = 0; i < nh->numFds; i++) {
            struct stat st = {0};
            fstat(nh->data[i], &st);
            printf("    fd[%d]=%d size=%lld\n", i, nh->data[i], (long long)st.st_size);
        }
        printf("    ints (%d):\n", nh->numInts);
        for (int i = 0; i < nh->numInts; i++) {
            int val = nh->data[nh->numFds + i];
            printf("      int[%2d] (off +0x%02x) = 0x%08x (%d)\n",
                   i, 12 + (nh->numFds + i) * 4, (uint32_t)val, val);
        }
        if (nh->numFds >= 2 && nh->data[1] >= 0) {
            struct stat st = {0};
            if (fstat(nh->data[1], &st) == 0 && st.st_size > 0) {
                size_t sz = (size_t)st.st_size;
                void *map = mmap(NULL, sz, PROT_READ, MAP_SHARED, nh->data[1], 0);
                if (map != MAP_FAILED) {
                    const uint32_t *u32 = (const uint32_t *)map;
                    size_t nwords = sz / 4;
                    printf("    metadata_fd mapped (%zu bytes), non-zero dwords:\n", sz);
                    for (size_t widx = 0; widx < nwords; widx++) {
                        if (u32[widx] != 0) {
                            printf("      meta+0x%04zx = 0x%08x (%u)\n", widx * 4, u32[widx], u32[widx]);
                        }
                    }
                    munmap(map, sz);
                }
            }
        }
    }
    AHardwareBuffer_release(ahb);
}

int main(void) {
    printf("=== KaosGFX iQOO 12 Hardware & AHB Calibration Probe ===\n");
    probe_kgsl();
    dump_ahb("RGBA8888_DEFAULT", 1080, 1920, AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
             AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE);
    dump_ahb("RGBA8888_UBWC_0x10000000", 1080, 1920, AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
             AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | 0x10000000ULL);
    dump_ahb("RGBA8888_COMPOSER_UBWC", 1080, 1920, AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
             AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
             AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY | 0x10000000ULL);
    dump_ahb("Y8Cb8Cr8_420_SAMPLED", 1280, 720, AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420,
             AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE);
    dump_ahb("Y8Cb8Cr8_420_VIDEO_ENC", 1280, 720, AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420,
             AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_VIDEO_ENCODE);
    dump_ahb("Y8Cb8Cr8_420_UBWC", 1280, 720, AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420,
             AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | 0x10000000ULL);
    return 0;
}
