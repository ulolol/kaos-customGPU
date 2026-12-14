/*
 * Mesa 3-D graphics library
 *
 * Copyright (C) 2026 Kaos (kaos-customgpu-x60)
 * SPDX-License-Identifier: MIT
 *
 * Direct QTI Gralloc 4 backend for Adreno devices running Android 14
 * over a Vendor API 30 (HIDL mapper@4.0) partition where AIDL AIMapper 5
 * is absent and -Dandroid-stub=true disables Mesa's HIDL mapper4 backend.
 *
 * Binary layout and UBWC/YUV flags empirically verified against Vivo X60
 * (SM8250 / kona) vendor/lib64/libgrallocutils.so and libqdMetaData.so.
 */

#include "u_gralloc_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <hardware/gralloc.h>

#include "drm-uapi/drm_fourcc.h"
#include "util/log.h"
#include "util/macros.h"
#include "util/u_memory.h"

#define QTI_HANDLE_MAGIC              0x676d736du /* 'gmsm' */
#define QTI_PRIV_FLAGS_UBWC_ALIGNED   0x08000000u
#define QTI_PRIV_FLAGS_UBWC_ALIGNED_PI 0x40000000u

/* QTI vendor HAL pixel formats from display/gralloc & libgrallocutils.so */
#define QTI_HAL_PIXEL_FORMAT_YCbCr_420_SP          0x109
#define QTI_HAL_PIXEL_FORMAT_YCrCb_420_SP_ADRENO   0x113
#define QTI_HAL_PIXEL_FORMAT_YCrCb_420_SP_114      0x114
#define QTI_HAL_PIXEL_FORMAT_NV12_ENCODEABLE       0x102
#define QTI_HAL_PIXEL_FORMAT_YCbCr_420_SP_VENUS    0x7FA30C04
#define QTI_HAL_PIXEL_FORMAT_YCbCr_420_SP_VENUS_UBWC 0x7FA30C06
#define QTI_HAL_PIXEL_FORMAT_YCbCr_420_TP10_UBWC   0x7FA30C09
#define QTI_HAL_PIXEL_FORMAT_YCbCr_420_P010_UBWC   0x7FA30C0A
#define QTI_HAL_PIXEL_FORMAT_YCbCr_420_P010_VENUS  0x7FA30C0B

#ifndef HAL_PIXEL_FORMAT_YCBCR_P010
#define HAL_PIXEL_FORMAT_YCBCR_P010 0x36
#endif

/* QTI MetaData_t offsets verified from Vivo X60 libqdMetaData.so & libgrallocutils.so */
#define QTI_META_COLOR_OFFSET      0x28u
#define QTI_META_COLOR_MIN_SIZE    0x40u
#define QTI_META_IS_COLOR_VALID    0x73c5u

struct qti_color_metadata {
   uint32_t color_primaries;
   uint32_t range;
   uint32_t transfer;
   uint32_t matrix_coefficients;
};

struct qtigralloc4 {
   struct u_gralloc base;
   struct u_gralloc *fallback;
};

struct qti_parsed_handle {
   int buf_fd;
   int meta_fd;
   uint32_t flags;
   int width;
   int height;
   int unaligned_width;
   int unaligned_height;
   int format;
   uint32_t layer_count;
   uint32_t size;
   uint32_t offset;
};

static bool
qti_parse_handle(const native_handle_t *nh, struct qti_parsed_handle *out)
{
   if (!nh)
      return false;

   if (nh->version != (int)sizeof(native_handle_t) ||
       nh->numFds != 2 || nh->numInts < 20)
      return false;

   const int *ints = &nh->data[nh->numFds];
   if ((uint32_t)ints[0] != QTI_HANDLE_MAGIC)
      return false;

   out->buf_fd = nh->data[0];
   out->meta_fd = nh->data[1];
   out->flags = (uint32_t)ints[1];
   out->width = ints[2];
   out->height = ints[3];
   out->unaligned_width = ints[4];
   out->unaligned_height = ints[5];
   out->format = ints[6];
   out->layer_count = (uint32_t)ints[8];
   out->size = (uint32_t)ints[13];
   out->offset = (uint32_t)ints[14];

   if (out->buf_fd < 0 || out->width <= 0 || out->height <= 0)
      return false;

   return true;
}

static int
qtigralloc_get_buffer_basic_info(struct u_gralloc *gralloc,
                                 struct u_gralloc_buffer_handle *hnd,
                                 struct u_gralloc_buffer_basic_info *out)
{
   struct qtigralloc4 *gr = (struct qtigralloc4 *)gralloc;
   struct qti_parsed_handle qh;

   if (!hnd || !qti_parse_handle(hnd->handle, &qh)) {
      if (gr->fallback)
         return gr->fallback->ops.get_buffer_basic_info(gr->fallback, hnd, out);
      return -EINVAL;
   }

   const bool is_ubwc =
      (qh.flags & (QTI_PRIV_FLAGS_UBWC_ALIGNED | QTI_PRIV_FLAGS_UBWC_ALIGNED_PI)) != 0;
   const uint64_t modifier =
      is_ubwc ? DRM_FORMAT_MOD_QCOM_COMPRESSED : DRM_FORMAT_MOD_LINEAR;

   const int fmt = qh.format != 0 ? qh.format : hnd->hal_format;
   const int base_off = (int)qh.offset;

   out->modifier = modifier;
   out->alloc_size = qh.size;
   out->layer_count = qh.layer_count > 0 ? qh.layer_count : 1;

   switch (fmt) {
   case HAL_PIXEL_FORMAT_YCrCb_420_SP:
   case QTI_HAL_PIXEL_FORMAT_YCrCb_420_SP_ADRENO:
   case QTI_HAL_PIXEL_FORMAT_YCrCb_420_SP_114: {
      const int y_stride = qh.width;
      const int y_plane_bytes = y_stride * qh.height;
      out->drm_fourcc = DRM_FORMAT_NV21;
      out->num_planes = 2;
      out->fds[0] = qh.buf_fd;
      out->fds[1] = qh.buf_fd;
      out->strides[0] = y_stride;
      out->strides[1] = y_stride;
      out->offsets[0] = base_off;
      out->offsets[1] = base_off + y_plane_bytes;
      return 0;
   }

   case HAL_PIXEL_FORMAT_YCbCr_420_888:
   case QTI_HAL_PIXEL_FORMAT_NV12_ENCODEABLE:
   case QTI_HAL_PIXEL_FORMAT_YCbCr_420_SP:
   case QTI_HAL_PIXEL_FORMAT_YCbCr_420_SP_VENUS:
   case QTI_HAL_PIXEL_FORMAT_YCbCr_420_SP_VENUS_UBWC: {
      const int y_stride = qh.width;
      const int y_plane_bytes = y_stride * qh.height;
      out->drm_fourcc = DRM_FORMAT_NV12;
      out->num_planes = 2;
      out->fds[0] = qh.buf_fd;
      out->fds[1] = qh.buf_fd;
      out->strides[0] = y_stride;
      out->strides[1] = y_stride;
      out->offsets[0] = base_off;
      out->offsets[1] = base_off + y_plane_bytes;
      return 0;
   }

   case HAL_PIXEL_FORMAT_YCBCR_P010:
   case QTI_HAL_PIXEL_FORMAT_YCbCr_420_TP10_UBWC:
   case QTI_HAL_PIXEL_FORMAT_YCbCr_420_P010_UBWC:
   case QTI_HAL_PIXEL_FORMAT_YCbCr_420_P010_VENUS: {
      const int y_stride = qh.width * 2;
      const int y_plane_bytes = y_stride * qh.height;
      out->drm_fourcc = DRM_FORMAT_P010;
      out->num_planes = 2;
      out->fds[0] = qh.buf_fd;
      out->fds[1] = qh.buf_fd;
      out->strides[0] = y_stride;
      out->strides[1] = y_stride;
      out->offsets[0] = base_off;
      out->offsets[1] = base_off + y_plane_bytes;
      return 0;
   }

   case HAL_PIXEL_FORMAT_YV12: {
      const int y_stride = ALIGN_POT(qh.width, 16);
      const int c_stride = ALIGN_POT(y_stride / 2, 16);
      const int y_plane_bytes = y_stride * qh.height;
      const int c_plane_bytes = c_stride * (qh.height / 2);
      out->drm_fourcc = DRM_FORMAT_YVU420;
      out->num_planes = 3;
      out->fds[0] = qh.buf_fd;
      out->fds[1] = qh.buf_fd;
      out->fds[2] = qh.buf_fd;
      out->strides[0] = y_stride;
      out->strides[1] = c_stride;
      out->strides[2] = c_stride;
      out->offsets[0] = base_off;
      out->offsets[1] = base_off + y_plane_bytes;
      out->offsets[2] = base_off + y_plane_bytes + c_plane_bytes;
      return 0;
   }

   default:
      break;
   }

   int drm_fourcc = get_fourcc_from_hal_format(fmt);
   int bpp = get_hal_format_bpp(fmt);
   if (fmt == HAL_PIXEL_FORMAT_RGB_888) {
      drm_fourcc = DRM_FORMAT_BGR888;
      bpp = 3;
   }

   if (drm_fourcc == -1 || bpp <= 0) {
      if (gr->fallback)
         return gr->fallback->ops.get_buffer_basic_info(gr->fallback, hnd, out);
      return -EINVAL;
   }

   out->drm_fourcc = (uint32_t)drm_fourcc;
   out->num_planes = 1;
   out->fds[0] = qh.buf_fd;
   out->offsets[0] = base_off;
   out->strides[0] = qh.width * bpp;

   return 0;
}

static int
qtigralloc_get_buffer_color_info(struct u_gralloc *gralloc,
                                 struct u_gralloc_buffer_handle *hnd,
                                 struct u_gralloc_buffer_color_info *out)
{
   *out = (struct u_gralloc_buffer_color_info){
      .yuv_color_space = __DRI_YUV_COLOR_SPACE_ITU_REC601,
      .sample_range = __DRI_YUV_NARROW_RANGE,
      .horizontal_siting = __DRI_YUV_CHROMA_SITING_0_5,
      .vertical_siting = __DRI_YUV_CHROMA_SITING_0_5,
   };

   struct qti_parsed_handle qh;
   if (!hnd || !qti_parse_handle(hnd->handle, &qh) || qh.meta_fd < 0)
      return 0;

   struct stat st;
   if (fstat(qh.meta_fd, &st) != 0 ||
       st.st_size < (off_t)(QTI_META_COLOR_OFFSET + QTI_META_COLOR_MIN_SIZE))
      return 0;

   size_t map_size = (size_t)st.st_size;
   if (map_size > 128u * 1024u)
      map_size = 128u * 1024u;

   const uint8_t *meta =
      mmap(NULL, map_size, PROT_READ, MAP_SHARED, qh.meta_fd, 0);
   if (meta == MAP_FAILED)
      return 0;

   struct qti_color_metadata color;
   const bool valid = map_size > QTI_META_IS_COLOR_VALID &&
                      meta[QTI_META_IS_COLOR_VALID] != 0;
   if (valid)
      memcpy(&color, meta + QTI_META_COLOR_OFFSET, sizeof(color));
   munmap((void *)meta, map_size);
   if (!valid)
      return 0;

   /* ColorPrimaries values verified in libgrallocutils.so GetColorSpaceFromMetadata:
    * 1 = ITU_R_2020, 5 = ITU_R_601_525, 6 = ITU_R_601_625, 9 = ITU_R_709_2
    */
   switch (color.color_primaries) {
   case 1:
      out->yuv_color_space = __DRI_YUV_COLOR_SPACE_ITU_REC2020;
      break;
   case 9:
      out->yuv_color_space = __DRI_YUV_COLOR_SPACE_ITU_REC709;
      break;
   case 5:
   case 6:
   default:
      out->yuv_color_space = __DRI_YUV_COLOR_SPACE_ITU_REC601;
      break;
   }

   out->sample_range = color.range != 0 ? __DRI_YUV_FULL_RANGE
                                        : __DRI_YUV_NARROW_RANGE;
   return 0;
}

static int
qtigralloc_destroy(struct u_gralloc *gralloc)
{
   struct qtigralloc4 *gr = (struct qtigralloc4 *)gralloc;
   if (gr->fallback)
      gr->fallback->ops.destroy(gr->fallback);
   FREE(gr);
   return 0;
}

struct u_gralloc *
u_gralloc_qtigralloc_create(void)
{
   if (access("/vendor/lib64/hw/android.hardware.graphics.mapper@4.0-impl-qti-display.so", F_OK) != 0 &&
       access("/vendor/lib64/libgrallocutils.so", F_OK) != 0)
      return NULL;

   struct qtigralloc4 *gr = CALLOC_STRUCT(qtigralloc4);
   if (!gr)
      return NULL;

   gr->fallback = u_gralloc_fallback_create();
   gr->base.ops.get_buffer_basic_info = qtigralloc_get_buffer_basic_info;
   gr->base.ops.get_buffer_color_info = qtigralloc_get_buffer_color_info;
   gr->base.ops.destroy = qtigralloc_destroy;

   mesa_logi("Using QTI Gralloc4 direct backend (kaos-customgpu-x60)");
   return &gr->base;
}
