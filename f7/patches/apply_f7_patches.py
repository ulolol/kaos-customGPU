#!/usr/bin/env python3
"""
Apply Poco F7 (onyx / SM8735 / Adreno 825 / Android 16 AOSP) custom patches + NDK r29 build fixes.
Idempotent and cross-platform.
"""
import os
import re
import sys


def edit_exact(path, old, new, what, required=True):
    with open(path, "r") as f:
        content = f.read()
    if new in content:
        print(f"  {path}: {what} already applied")
        return
    if old not in content:
        if required:
            sys.exit(f"FATAL: {path}: anchor absent for {what}")
        print(f"  WARNING: {path}: anchor absent for {what}, skipping", file=sys.stderr)
        return
    with open(path, "w") as f:
        f.write(content.replace(old, new, 1))
    print(f"  {path}: {what} applied")


# 1. Harden AIMapper 5 SP-HAL lookup so sandboxed AOSP apps can load mapper.qti.so
#    even if opendir("/vendor/lib64/hw") is blocked by SELinux.
aimapper_c = "src/util/u_gralloc/u_gralloc_aimapper.c"
edit_exact(
    aimapper_c,
    "static void *\n"
    "load_vendor_mapper(sphal_load_fn sphal, load_imapper_fn *out_load)\n"
    "{\n"
    '   static const char *const dirs[] = {"/vendor/lib64/hw", "/vendor/lib/hw"};',
    "static void *\n"
    "load_vendor_mapper(sphal_load_fn sphal, load_imapper_fn *out_load)\n"
    "{\n"
    '   static const char *const direct_names[] = {"mapper.qti.so", "hw/mapper.qti.so"};\n'
    "   for (unsigned i = 0; i < ARRAY_SIZE(direct_names); i++) {\n"
    "      void *lib = sphal(direct_names[i], RTLD_NOW);\n"
    "      if (!lib)\n"
    "         continue;\n"
    '      load_imapper_fn fn = (load_imapper_fn)dlsym(lib, "AIMapper_loadIMapper");\n'
    "      if (fn) {\n"
    "         *out_load = fn;\n"
    "         return lib;\n"
    "      }\n"
    "   }\n\n"
    '   static const char *const dirs[] = {"/vendor/lib64/hw", "/vendor/lib/hw"};',
    "direct SP-HAL mapper.qti.so probe before opendir",
)

# 1b. Fix QtiMapper5 YUV420 (hal_format 0x23) FourCC derivation & fd_metadata fd_index bug
edit_exact(
    aimapper_c,
    "   if (fourcc == 0) {\n"
    "      int derived = get_fourcc_from_hal_format(hnd->hal_format);\n"
    "      if (derived == -1) {\n"
    "         mesa_logw(\"aimapper: no fourcc from mapper and none for hal_format %d\",\n"
    "                   hnd->hal_format);\n"
    "         return -EINVAL;\n"
    "      }\n"
    "      fourcc = (uint32_t) derived;\n"
    "   }\n\n"
    "   out->drm_fourcc = fourcc;",
    "   if (fourcc == 0) {\n"
    "      int derived = get_fourcc_from_hal_format(hnd->hal_format);\n"
    "      if (derived != -1)\n"
    "         fourcc = (uint32_t) derived;\n"
    "   }\n\n"
    "   out->drm_fourcc = fourcc;",
    "defer missing fourcc failure until after SMT_PLANE_LAYOUTS decode",
)
edit_exact(
    aimapper_c,
    "   int64_t num_planes = 0;\n"
    "   struct md_reader r = {NULL, NULL, false};",
    "   int64_t num_planes = 0;\n"
    "   struct md_reader r = {NULL, NULL, false};\n"
    "   int y_plane = -1, cb_plane = -1, cr_plane = -1;\n"
    "   int64_t cb_bit_off = 0, cr_bit_off = 0, y_size_bits = 0, chroma_inc_bits = 0;",
    "declare YUV layout tracking variables before goto out_free",
)
edit_exact(
    aimapper_c,
    "      for (int64_t j = 0; j < num_components && r.ok; j++) {\n"
    "         md_skip_str(&r);   /* component type name */\n"
    "         md_i64(&r);        /* component type value */\n"
    "         md_i64(&r);        /* offsetInBits */\n"
    "         md_i64(&r);        /* sizeInBits */\n"
    "      }\n\n"
    "      int64_t offset_bytes = md_i64(&r);\n"
    "      md_i64(&r);                            /* sampleIncrementInBits */\n"
    "      int64_t stride_bytes = md_i64(&r);",
    "      for (int64_t j = 0; j < num_components && r.ok; j++) {\n"
    "         md_skip_str(&r);   /* component type name */\n"
    "         int64_t comp_type = md_i64(&r);\n"
    "         int64_t comp_off = md_i64(&r);\n"
    "         int64_t comp_sz = md_i64(&r);\n"
    "         if (comp_type == 1 && y_plane == -1) {\n"
    "            y_plane = (int)i;\n"
    "            y_size_bits = comp_sz;\n"
    "         } else if (comp_type == 2 && cb_plane == -1) {\n"
    "            cb_plane = (int)i;\n"
    "            cb_bit_off = comp_off;\n"
    "         } else if (comp_type == 4 && cr_plane == -1) {\n"
    "            cr_plane = (int)i;\n"
    "            cr_bit_off = comp_off;\n"
    "         }\n"
    "      }\n\n"
    "      int64_t offset_bytes = md_i64(&r);\n"
    "      int64_t sample_inc = md_i64(&r);\n"
    "      int64_t stride_bytes = md_i64(&r);\n"
    "      if (i == cb_plane || i == cr_plane)\n"
    "         chroma_inc_bits = sample_inc;",
    "capture AIDL PlaneLayout component layout for YUV derivation",
)
edit_exact(
    aimapper_c,
    "   out->num_planes = (int)num_planes;",
    "   out->num_planes = (int)num_planes;\n\n"
    "   if (fourcc == 0) {\n"
    "      if (num_planes == 2 && y_plane == 0 && cb_plane == 1 && cr_plane == 1) {\n"
    "         if (y_size_bits >= 10 || chroma_inc_bits == 32)\n"
    "            fourcc = DRM_FORMAT_P010;\n"
    "         else if (cb_bit_off < cr_bit_off)\n"
    "            fourcc = DRM_FORMAT_NV12;\n"
    "         else\n"
    "            fourcc = DRM_FORMAT_NV21;\n"
    "      } else if (num_planes == 3 && y_plane == 0) {\n"
    "         if (cb_plane == 1 && cr_plane == 2)\n"
    "            fourcc = DRM_FORMAT_YUV420;\n"
    "         else if (cr_plane == 1 && cb_plane == 2)\n"
    "            fourcc = DRM_FORMAT_YVU420;\n"
    "      }\n"
    "      if (fourcc == 0) {\n"
    "         mesa_logw(\"aimapper: no fourcc from mapper and none for hal_format %d (planes=%\" PRId64 \")\",\n"
    "                   hnd->hal_format, num_planes);\n"
    "         goto out_free;\n"
    "      }\n"
    "   }\n"
    "   out->drm_fourcc = fourcc;",
    "derive NV12/NV21/YUV420/YVU420/P010 from SMT_PLANE_LAYOUTS when mapper returns fourcc=0",
)
edit_exact(
    aimapper_c,
    "   if (compr_says_compressed || layout_says_ubwc) {",
    "   bool is_yuv = (fourcc == DRM_FORMAT_NV12 || fourcc == DRM_FORMAT_NV21 ||\n"
    "                  fourcc == DRM_FORMAT_YUV420 || fourcc == DRM_FORMAT_YVU420 ||\n"
    "                  fourcc == DRM_FORMAT_P010);\n"
    "   if (!is_yuv && (compr_says_compressed || layout_says_ubwc)) {",
    "skip 1-plane RGB UBWC collapse on multi-plane YUV buffers",
)
edit_exact(
    aimapper_c,
    "   if (hnd->handle->numFds >= num_planes) {\n"
    "      for (int64_t i = 0; i < num_planes; i++)\n"
    "         out->fds[i] = hnd->handle->data[i];\n"
    "   } else {\n"
    "      for (int64_t i = 0; i < num_planes; i++)\n"
    "         out->fds[i] = hnd->handle->data[0];\n"
    "   }",
    "   int fd_index = 0;\n"
    "   for (int64_t i = 0; i < num_planes; i++) {\n"
    "      if (i > 0 && out->offsets[i] == 0 && fd_index + 1 < hnd->handle->numFds)\n"
    "         fd_index++;\n"
    "      out->fds[i] = hnd->handle->data[fd_index];\n"
    "   }",
    "fix multi-plane non-disjoint fd_index so data[1] metadata fd is never bound as plane 1",
)

# 2. Add opt-in TU_KGSL_PWR_HINT=1 (sets KGSL_CONTEXT_PWR_CONSTRAINT before CREATE + SETPROPERTY after)
kgsl_cc = "src/freedreno/vulkan/tu_knl_kgsl.cc"
edit_exact(
    kgsl_cc,
    "static int\n"
    "kgsl_context_create(struct tu_device *dev, uint32_t *context_id)\n"
    "{\n"
    "   struct kgsl_drawctxt_create req = {\n"
    "      .flags = KGSL_CONTEXT_SAVE_GMEM |\n"
    "              KGSL_CONTEXT_NO_GMEM_ALLOC |\n"
    "              KGSL_CONTEXT_PREAMBLE,\n"
    "   };\n\n"
    "   int ret = safe_ioctl(dev->physical_device->local_fd, IOCTL_KGSL_DRAWCTXT_CREATE, &req);\n"
    "   if (ret)\n"
    "      return ret;\n\n"
    "   *context_id = req.drawctxt_id;\n\n"
    "   return 0;\n"
    "}",
    "static int\n"
    "kgsl_context_create(struct tu_device *dev, uint32_t *context_id)\n"
    "{\n"
    "   const bool pwr_hint = debug_get_bool_option(\"TU_KGSL_PWR_HINT\", false);\n"
    "   struct kgsl_drawctxt_create req = {\n"
    "      .flags = KGSL_CONTEXT_SAVE_GMEM |\n"
    "              KGSL_CONTEXT_NO_GMEM_ALLOC |\n"
    "              KGSL_CONTEXT_PREAMBLE |\n"
    "              (pwr_hint ? KGSL_CONTEXT_PWR_CONSTRAINT : 0),\n"
    "   };\n\n"
    "   int ret = safe_ioctl(dev->physical_device->local_fd, IOCTL_KGSL_DRAWCTXT_CREATE, &req);\n"
    "   if (ret)\n"
    "      return ret;\n\n"
    "   *context_id = req.drawctxt_id;\n\n"
    "   if (pwr_hint) {\n"
    "      struct kgsl_device_constraint_pwrlevel pwrlevel = {\n"
    "         .level = KGSL_CONSTRAINT_PWR_MAX,\n"
    "      };\n"
    "      struct kgsl_device_constraint constraint = {\n"
    "         .type = KGSL_CONSTRAINT_PWRLEVEL,\n"
    "         .context_id = req.drawctxt_id,\n"
    "         .data = &pwrlevel,\n"
    "         .size = sizeof(pwrlevel),\n"
    "      };\n"
    "      struct kgsl_device_getproperty prop = {\n"
    "         .type = KGSL_PROP_PWR_CONSTRAINT,\n"
    "         .value = &constraint,\n"
    "         .sizebytes = sizeof(constraint),\n"
    "      };\n"
    "      if (safe_ioctl(dev->physical_device->local_fd, IOCTL_KGSL_SETPROPERTY, &prop) == 0)\n"
    "         mesa_logi(\"kaos-customgpu-f7: TU_KGSL_PWR_HINT enabled for ctx %u\", req.drawctxt_id);\n"
    "      else\n"
    "         mesa_loge(\"kaos-customgpu-f7: TU_KGSL_PWR_HINT SETPROPERTY failed ctx=%u errno=%d\", req.drawctxt_id, errno);\n"
    "   }\n\n"
    "   return 0;\n"
    "}",
    "opt-in TU_KGSL_PWR_HINT support",
)

# 3. Identify fork in VkPhysicalDeviceDriverProperties::driverInfo while keeping standard deviceName
tu_device_cc = "src/freedreno/vulkan/tu_device.cc"
edit_exact(
    tu_device_cc,
    '   snprintf(p->driverInfo, VK_MAX_DRIVER_INFO_SIZE,\n'
    '            "Mesa " PACKAGE_VERSION MESA_GIT_SHA1);',
    '   snprintf(p->driverInfo, VK_MAX_DRIVER_INFO_SIZE,\n'
    '            "kaos-customgpu-f7 (Mesa " PACKAGE_VERSION MESA_GIT_SHA1 ")");',
    "kaos-customgpu-f7 driverInfo string",
)

# 4. NDK r29 Android-stub / Clang 19+ pointer compatibility fixes
native_h = "include/android_stub/cutils/native_handle.h"
edit_exact(
    native_h,
    "typedef const native_handle_t* buffer_handle_t;",
    "typedef void* buffer_handle_t;",
    "NDK r29 buffer_handle_t typedef",
    required=False,
)

fallback_c = "src/util/u_gralloc/u_gralloc_fallback.c"
edit_exact(
    fallback_c,
    ", hnd->handle",
    ", (void *)hnd->handle",
    "u_gralloc_fallback void* cast",
    required=False,
)

vk_android_c = "src/vulkan/runtime/vk_android.c"
if os.path.exists(vk_android_c):
    with open(vk_android_c, "r") as f:
        src = f.read()
    new_src = re.sub(
        r"(?<!\))([A-Za-z_][A-Za-z0-9_]*)->handle->",
        r"((const native_handle_t *)\1->handle)->",
        src,
    )
    if new_src != src:
        with open(vk_android_c, "w") as f:
            f.write(new_src)
        print(f"  {vk_android_c}: NDK r29 buffer_handle_t cast applied")

edit_exact(
    vk_android_c,
    """   case DRM_FORMAT_YVU420:
      /* Assuming that U and V planes are swapped earlier */
      external_format = VK_FORMAT_G8_B8_R8_3PLANE_420_UNORM;
      break;
   case DRM_FORMAT_NV12:
      external_format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
      break;""",
    """   case DRM_FORMAT_YVU420:
   case DRM_FORMAT_YUV420:
      /* Assuming that U and V planes are swapped earlier for YVU420 */
      external_format = VK_FORMAT_G8_B8_R8_3PLANE_420_UNORM;
      break;
   case DRM_FORMAT_NV12:
      external_format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
      break;
   case DRM_FORMAT_NV21:
      external_format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
      p->samplerYcbcrConversionComponents.r = VK_COMPONENT_SWIZZLE_B;
      p->samplerYcbcrConversionComponents.b = VK_COMPONENT_SWIZZLE_R;
      break;""",
    "vk_android: map DRM_FORMAT_YUV420 and DRM_FORMAT_NV21",
)

meson_build = "meson.build"
if os.path.exists(meson_build):
    with open(meson_build, "r") as f:
        lines = f.readlines()
    new_lines = [l for l in lines if "-Werror=gnu-empty-initializer" not in l]
    if len(new_lines) != len(lines):
        with open(meson_build, "w") as f:
            f.writelines(new_lines)
        print(f"  {meson_build}: removed -Werror=gnu-empty-initializer")

print("apply_f7_patches.py: done")
