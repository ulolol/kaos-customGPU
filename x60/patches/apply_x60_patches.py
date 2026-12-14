#!/usr/bin/env python3
"""
Apply Vivo X60 (V2045 / SM8250 / kona / Adreno 650v3 / Android 14) custom patches + NDK r29 build fixes.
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


# 1. Add opt-in TU_KGSL_PWR_HINT=1 (sets KGSL_CONTEXT_PWR_CONSTRAINT before CREATE + SETPROPERTY after)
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
    "         mesa_logi(\"kaos-customgpu-x60: TU_KGSL_PWR_HINT enabled for ctx %u\", req.drawctxt_id);\n"
    "      else\n"
    "         mesa_loge(\"kaos-customgpu-x60: TU_KGSL_PWR_HINT SETPROPERTY failed ctx=%u errno=%d\", req.drawctxt_id, errno);\n"
    "   }\n\n"
    "   return 0;\n"
    "}",
    "opt-in TU_KGSL_PWR_HINT support",
)

# 2. Identify fork in VkPhysicalDeviceDriverProperties::driverInfo and enable QTI UBWC hint on A6XX
tu_device_cc = "src/freedreno/vulkan/tu_device.cc"
edit_exact(
    tu_device_cc,
    '   snprintf(p->driverInfo, VK_MAX_DRIVER_INFO_SIZE,\n'
    '            "Mesa " PACKAGE_VERSION MESA_GIT_SHA1);',
    '   snprintf(p->driverInfo, VK_MAX_DRIVER_INFO_SIZE,\n'
    '            "kaos-customgpu-x60 (Mesa " PACKAGE_VERSION MESA_GIT_SHA1 ")");',
    "kaos-customgpu-x60 driverInfo string",
)
edit_exact(
    tu_device_cc,
    "   if (device->info->chip == A8XX)\n"
    "      device->vk.ahb_vendor_usage_compressed = 0x10000000ull;",
    "   if (device->info->chip == A6XX || device->info->chip == A7XX || device->info->chip == A8XX)\n"
    "      device->vk.ahb_vendor_usage_compressed = 0x10000000ull;",
    "enable QTI UBWC AHB swapchain usage (0x10000000) on A6XX",
)

# 3. NDK r29 Android-stub / Clang 19+ pointer compatibility + NV21/YUV420 AHB format mapping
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

print("apply_x60_patches.py: done")
