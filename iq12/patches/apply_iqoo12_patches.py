#!/usr/bin/env python3
"""
Apply iQOO 12 (SM8650 / Adreno 750v2 / Android 16) custom patches + NDK r29 build fixes.
Idempotent and cross-platform (no BSD vs GNU sed differences).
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


# 1. Enable KGSL context recovery on Gen 7 (Adreno 750)
kgsl_cc = "src/freedreno/vulkan/tu_knl_kgsl.cc"
edit_exact(
    kgsl_cc,
    "   return fd_dev_gen(&device->physical_device->dev_id) == 6 || fd_dev_gen(&device->physical_device->dev_id) == 8;",
    "   const unsigned gen = fd_dev_gen(&device->physical_device->dev_id);\n"
    "   return gen == 6 || gen == 7 || gen == 8;",
    "enable KGSL context recovery on Gen 7 (A750)",
)

# 2. Add opt-in TU_KGSL_PWR_HINT=1 (sets KGSL_CONTEXT_PWR_CONSTRAINT before CREATE + SETPROPERTY after)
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
    "         mesa_logi(\"kaos-customgpu-iq12: TU_KGSL_PWR_HINT enabled for ctx %u\", req.drawctxt_id);\n"
    "      else\n"
    "         mesa_loge(\"kaos-customgpu-iq12: TU_KGSL_PWR_HINT SETPROPERTY failed ctx=%u errno=%d\", req.drawctxt_id, errno);\n"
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
    '            "kaos-customgpu-iq12 (Mesa " PACKAGE_VERSION MESA_GIT_SHA1 ")");',
    "kaos-customgpu-iq12 driverInfo string",
)

# 3b. Enable QTI UBWC AHB swapchain usage hint (0x10000000) on A7XX (Adreno 750) too
edit_exact(
    tu_device_cc,
    "   if (device->info->chip == A8XX)\n"
    "      device->vk.ahb_vendor_usage_compressed = 0x10000000ull;",
    "   if (device->info->chip == A7XX || device->info->chip == A8XX)\n"
    "      device->vk.ahb_vendor_usage_compressed = 0x10000000ull;",
    "enable QTI UBWC AHB swapchain usage (0x10000000) on A7XX",
)

# 3c. Guard BR-only RB_CCU_CNTL (0x8e07) write in tu6_init_static_regs on A7XX
cmdbuf_cc = "src/freedreno/vulkan/tu_cmd_buffer.cc"
edit_exact(
    cmdbuf_cc,
    "tu6_init_static_regs(struct tu_device *dev, struct tu_cs *cs)\n"
    "{\n"
    "   const struct tu_physical_device *phys_dev = dev->physical_device;\n\n"
    "   if (CHIP == A7XX) {\n"
    "      /* On A7XX, RB_CCU_CNTL was broken into two registers, RB_CCU_CNTL which has\n"
    "       * static properties that can be set once, this requires a WFI to take effect.\n"
    "       * While the newly introduced register RB_CCU_CACHE_CNTL has properties that may\n"
    "       * change per-RP and don't require a WFI to take effect, only CCU inval/flush\n"
    "       * events are required.\n"
    "       */\n\n"
    "      enum a7xx_concurrent_resolve_mode resolve_mode = CONCURRENT_RESOLVE_MODE_2;\n"
    "      if (TU_DEBUG(NO_CONCURRENT_RESOLVES))\n"
    "         resolve_mode = CONCURRENT_RESOLVE_MODE_DISABLED;\n\n"
    "      enum a7xx_concurrent_unresolve_mode unresolve_mode = CONCURRENT_UNRESOLVE_MODE_FULL;\n"
    "      if (TU_DEBUG(NO_CONCURRENT_UNRESOLVES))\n"
    "         unresolve_mode = CONCURRENT_UNRESOLVE_MODE_DISABLED;\n\n"
    "      tu_cs_emit_regs(cs, RB_CCU_CNTL(A7XX,\n"
    "         .gmem_fast_clear_disable =\n"
    "           !dev->physical_device->info->props.has_gmem_fast_clear,\n"
    "         .concurrent_resolve_mode = resolve_mode,\n"
    "         .concurrent_unresolve_mode = unresolve_mode,\n"
    "      ));\n"
    "   }",
    "tu6_init_static_regs(struct tu_device *dev, struct tu_cs *cs, bool bv = false, bool is_both = false)\n"
    "{\n"
    "   const struct tu_physical_device *phys_dev = dev->physical_device;\n\n"
    "   if (CHIP == A7XX && !bv) {\n"
    "      /* On A7XX, RB_CCU_CNTL was broken into two registers, RB_CCU_CNTL which has\n"
    "       * static properties that can be set once, this requires a WFI to take effect.\n"
    "       * While the newly introduced register RB_CCU_CACHE_CNTL has properties that may\n"
    "       * change per-RP and don't require a WFI to take effect, only CCU inval/flush\n"
    "       * events are required.\n"
    "       */\n\n"
    "      enum a7xx_concurrent_resolve_mode resolve_mode = CONCURRENT_RESOLVE_MODE_2;\n"
    "      if (TU_DEBUG(NO_CONCURRENT_RESOLVES))\n"
    "         resolve_mode = CONCURRENT_RESOLVE_MODE_DISABLED;\n\n"
    "      enum a7xx_concurrent_unresolve_mode unresolve_mode = CONCURRENT_UNRESOLVE_MODE_FULL;\n"
    "      if (TU_DEBUG(NO_CONCURRENT_UNRESOLVES))\n"
    "         unresolve_mode = CONCURRENT_UNRESOLVE_MODE_DISABLED;\n\n"
    "      if (is_both)\n"
    "         tu7_thread_control(cs, CP_SET_THREAD_BR);\n\n"
    "      tu_cs_emit_regs(cs, RB_CCU_CNTL(A7XX,\n"
    "         .gmem_fast_clear_disable =\n"
    "           !dev->physical_device->info->props.has_gmem_fast_clear,\n"
    "         .concurrent_resolve_mode = resolve_mode,\n"
    "         .concurrent_unresolve_mode = unresolve_mode,\n"
    "      ));\n\n"
    "      if (is_both)\n"
    "         tu7_thread_control(cs, CP_SET_THREAD_BOTH);\n"
    "   }",
    "guard RB_CCU_CNTL (0x8e07) as BR-only in tu6_init_static_regs",
)
edit_exact(
    cmdbuf_cc,
    "      tu_cs_emit_write_reg(cs, magic_reg.reg, value);\n   }",
    "      const bool is_br_only = (CHIP == A7XX) && (magic_reg.reg >= 0x8e00 && magic_reg.reg <= 0x8eff);\n"
    "      if (is_br_only && bv)\n"
    "         continue;\n"
    "      if (is_br_only && is_both)\n"
    "         tu7_thread_control(cs, CP_SET_THREAD_BR);\n"
    "      tu_cs_emit_write_reg(cs, magic_reg.reg, value);\n"
    "      if (is_br_only && is_both)\n"
    "         tu7_thread_control(cs, CP_SET_THREAD_BOTH);\n"
    "   }",
    "guard magic_raw 0x8e0x (BR-only) writes on A7XX",
)
edit_exact(
    cmdbuf_cc,
    "   tu6_init_static_regs<CHIP>(dev, cs);",
    "   tu6_init_static_regs<CHIP>(dev, cs, bv, false);",
    "pass bv flag from tu_emit_bin_preamble to tu6_init_static_regs",
)
edit_exact(
    cmdbuf_cc,
    "   tu6_init_static_regs<CHIP>(cmd->device, cs);",
    "   tu6_init_static_regs<CHIP>(cmd->device, cs, false, true);",
    "pass is_both=true from tu_init_hw to tu6_init_static_regs",
)

# 4. NDK r29 Android-stub / Clang 19+ pointer compatibility fixes (cross-platform)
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

meson_build = "meson.build"
if os.path.exists(meson_build):
    with open(meson_build, "r") as f:
        lines = f.readlines()
    new_lines = [l for l in lines if "-Werror=gnu-empty-initializer" not in l]
    if len(new_lines) != len(lines):
        with open(meson_build, "w") as f:
            f.writelines(new_lines)
        print(f"  {meson_build}: removed -Werror=gnu-empty-initializer")

print("apply_iqoo12_patches.py: done")
