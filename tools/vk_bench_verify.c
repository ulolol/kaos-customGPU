#define _GNU_SOURCE
#include <android/hardware_buffer.h>
#include <dirent.h>
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define VK_NO_PROTOTYPES
#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>
#include <hardware/hwvulkan.h>

static const uint32_t fma_comp_spv[] = {
    0x07230203,0x00010000,0x0008000b,0x00000059,0x00000000,0x00020011,0x00000001,0x0006000b,
    0x00000001,0x4c534c47,0x6474732e,0x3035342e,0x00000000,0x0003000e,0x00000000,0x00000001,
    0x0006000f,0x00000005,0x00000004,0x6e69616d,0x00000000,0x0000000b,0x00060010,0x00000004,
    0x00000011,0x00000080,0x00000001,0x00000001,0x00030003,0x00000002,0x000001c2,0x00040005,
    0x00000004,0x6e69616d,0x00000000,0x00030005,0x00000008,0x00786469,0x00080005,0x0000000b,
    0x475f6c67,0x61626f6c,0x766e496c,0x7461636f,0x496e6f69,0x00000044,0x00040005,0x00000011,
    0x61726150,0x0000736d,0x00050006,0x00000011,0x00000000,0x6e756f63,0x00000074,0x00050006,
    0x00000011,0x00000001,0x706f6f6c,0x00000073,0x00030005,0x00000013,0x00006370,0x00030005,
    0x00000021,0x00000061,0x00040005,0x00000023,0x4274754f,0x00006675,0x00050006,0x00000023,
    0x00000000,0x61746164,0x00000000,0x00040005,0x00000025,0x5f74756f,0x00667562,0x00030005,
    0x0000002a,0x00000062,0x00030005,0x00000030,0x00000063,0x00030005,0x00000036,0x00000069,
    0x00040047,0x0000000b,0x0000000b,0x0000001c,0x00030047,0x00000011,0x00000002,0x00050048,
    0x00000011,0x00000000,0x00000023,0x00000000,0x00050048,0x00000011,0x00000001,0x00000023,
    0x00000004,0x00040047,0x00000022,0x00000006,0x00000010,0x00030047,0x00000023,0x00000003,
    0x00050048,0x00000023,0x00000000,0x00000023,0x00000000,0x00040047,0x00000025,0x00000021,
    0x00000000,0x00040047,0x00000025,0x00000022,0x00000000,0x00040047,0x00000058,0x0000000b,
    0x00000019,0x00020013,0x00000002,0x00030021,0x00000003,0x00000002,0x00040015,0x00000006,
    0x00000020,0x00000000,0x00040020,0x00000007,0x00000007,0x00000006,0x00040017,0x00000009,
    0x00000006,0x00000003,0x00040020,0x0000000a,0x00000001,0x00000009,0x0004003b,0x0000000a,
    0x0000000b,0x00000001,0x0004002b,0x00000006,0x0000000c,0x00000000,0x00040020,0x0000000d,
    0x00000001,0x00000006,0x0004001e,0x00000011,0x00000006,0x00000006,0x00040020,0x00000012,
    0x00000009,0x00000011,0x0004003b,0x00000012,0x00000013,0x00000009,0x00040015,0x00000014,
    0x00000020,0x00000001,0x0004002b,0x00000014,0x00000015,0x00000000,0x00040020,0x00000016,
    0x00000009,0x00000006,0x00020014,0x00000019,0x00030016,0x0000001e,0x00000020,0x00040017,
    0x0000001f,0x0000001e,0x00000004,0x00040020,0x00000020,0x00000007,0x0000001f,0x0003001d,
    0x00000022,0x0000001f,0x0003001e,0x00000023,0x00000022,0x00040020,0x00000024,0x00000002,
    0x00000023,0x0004003b,0x00000024,0x00000025,0x00000002,0x00040020,0x00000027,0x00000002,
    0x0000001f,0x0004002b,0x0000001e,0x0000002b,0x3f800347,0x0004002b,0x0000001e,0x0000002c,
    0x3f7ff972,0x0004002b,0x0000001e,0x0000002d,0x3f80068e,0x0004002b,0x0000001e,0x0000002e,
    0x3f7ff2e5,0x0007002c,0x0000001f,0x0000002f,0x0000002b,0x0000002c,0x0000002d,0x0000002e,
    0x0004002b,0x0000001e,0x00000031,0x38d1b717,0x0004002b,0x0000001e,0x00000032,0x3951b717,
    0x0004002b,0x0000001e,0x00000033,0xb8d1b717,0x0004002b,0x0000001e,0x00000034,0xb951b717,
    0x0007002c,0x0000001f,0x00000035,0x00000031,0x00000032,0x00000033,0x00000034,0x0004002b,
    0x00000014,0x0000003d,0x00000001,0x0004002b,0x00000006,0x00000056,0x00000080,0x0004002b,
    0x00000006,0x00000057,0x00000001,0x0006002c,0x00000009,0x00000058,0x00000056,0x00000057,
    0x00000057,0x00050036,0x00000002,0x00000004,0x00000000,0x00000003,0x000200f8,0x00000005,
    0x0004003b,0x00000007,0x00000008,0x00000007,0x0004003b,0x00000020,0x00000021,0x00000007,
    0x0004003b,0x00000020,0x0000002a,0x00000007,0x0004003b,0x00000020,0x00000030,0x00000007,
    0x0004003b,0x00000007,0x00000036,0x00000007,0x00050041,0x0000000d,0x0000000e,0x0000000b,
    0x0000000c,0x0004003d,0x00000006,0x0000000f,0x0000000e,0x0003003e,0x00000008,0x0000000f,
    0x0004003d,0x00000006,0x00000010,0x00000008,0x00050041,0x00000016,0x00000017,0x00000013,
    0x00000015,0x0004003d,0x00000006,0x00000018,0x00000017,0x000500ae,0x00000019,0x0000001a,
    0x00000010,0x00000018,0x000300f7,0x0000001c,0x00000000,0x000400fa,0x0000001a,0x0000001b,
    0x0000001c,0x000200f8,0x0000001b,0x000100fd,0x000200f8,0x0000001c,0x0004003d,0x00000006,
    0x00000026,0x00000008,0x00060041,0x00000027,0x00000028,0x00000025,0x00000015,0x00000026,
    0x0004003d,0x0000001f,0x00000029,0x00000028,0x0003003e,0x00000021,0x00000029,0x0003003e,
    0x0000002a,0x0000002f,0x0003003e,0x00000030,0x00000035,0x0003003e,0x00000036,0x0000000c,
    0x000200f9,0x00000037,0x000200f8,0x00000037,0x000400f6,0x00000039,0x0000003a,0x00000000,
    0x000200f9,0x0000003b,0x000200f8,0x0000003b,0x0004003d,0x00000006,0x0000003c,0x00000036,
    0x00050041,0x00000016,0x0000003e,0x00000013,0x0000003d,0x0004003d,0x00000006,0x0000003f,
    0x0000003e,0x000500b0,0x00000019,0x00000040,0x0000003c,0x0000003f,0x000400fa,0x00000040,
    0x00000038,0x00000039,0x000200f8,0x00000038,0x0004003d,0x0000001f,0x00000041,0x00000021,
    0x0004003d,0x0000001f,0x00000042,0x0000002a,0x0004003d,0x0000001f,0x00000043,0x00000030,
    0x0008000c,0x0000001f,0x00000044,0x00000001,0x00000032,0x00000041,0x00000042,0x00000043,
    0x0003003e,0x00000021,0x00000044,0x0004003d,0x0000001f,0x00000045,0x00000021,0x0004003d,
    0x0000001f,0x00000046,0x00000030,0x0004003d,0x0000001f,0x00000047,0x0000002a,0x0008000c,
    0x0000001f,0x00000048,0x00000001,0x00000032,0x00000045,0x00000046,0x00000047,0x0003003e,
    0x00000021,0x00000048,0x0004003d,0x0000001f,0x00000049,0x00000021,0x0004003d,0x0000001f,
    0x0000004a,0x0000002a,0x0004003d,0x0000001f,0x0000004b,0x00000030,0x0008000c,0x0000001f,
    0x0000004c,0x00000001,0x00000032,0x00000049,0x0000004a,0x0000004b,0x0003003e,0x00000021,
    0x0000004c,0x0004003d,0x0000001f,0x0000004d,0x00000021,0x0004003d,0x0000001f,0x0000004e,
    0x00000030,0x0004003d,0x0000001f,0x0000004f,0x0000002a,0x0008000c,0x0000001f,0x00000050,
    0x00000001,0x00000032,0x0000004d,0x0000004e,0x0000004f,0x0003003e,0x00000021,0x00000050,
    0x000200f9,0x0000003a,0x000200f8,0x0000003a,0x0004003d,0x00000006,0x00000051,0x00000036,
    0x00050080,0x00000006,0x00000052,0x00000051,0x0000003d,0x0003003e,0x00000036,0x00000052,
    0x000200f9,0x00000037,0x000200f8,0x00000039,0x0004003d,0x00000006,0x00000053,0x00000008,
    0x0004003d,0x0000001f,0x00000054,0x00000021,0x00060041,0x00000027,0x00000055,0x00000025,
    0x00000015,0x00000053,0x0003003e,0x00000055,0x00000054,0x000100fd,0x00010038
};

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1.0e6;
}

static long read_long_file(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    long v = -1;
    if (fscanf(f, "%ld", &v) != 1) v = -1;
    fclose(f);
    return v;
}

static long read_thermal_by_type(const char *target) {
    DIR *d = opendir("/sys/class/thermal");
    if (!d) return -1;
    struct dirent *de;
    long val = -1;
    while ((de = readdir(d)) != NULL) {
        if (strncmp(de->d_name, "thermal_zone", 12) != 0) continue;
        char tpath[256], vpath[256], buf[128] = {0};
        snprintf(tpath, sizeof(tpath), "/sys/class/thermal/%s/type", de->d_name);
        FILE *tf = fopen(tpath, "r");
        if (!tf) continue;
        if (fgets(buf, sizeof(buf), tf)) {
            buf[strcspn(buf, "\r\n")] = 0;
            if (strcmp(buf, target) == 0) {
                snprintf(vpath, sizeof(vpath), "/sys/class/thermal/%s/temp", de->d_name);
                val = read_long_file(vpath);
                fclose(tf);
                break;
            }
        }
        fclose(tf);
    }
    closedir(d);
    return val;
}

static void print_gmcinfo(const char *tag) {
    FILE *f = fopen("/sys/gmc/gmc0/gmcinfo", "r");
    if (!f) {
        printf("GMC_%s=unavailable\n", tag);
        return;
    }
    char line[256];
    printf("GMC_%s:", tag);
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0]) printf(" [%s]", line);
    }
    printf("\n");
    fclose(f);
}

static uint32_t find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t type_bits,
                              VkMemoryPropertyFlags req) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++) {
        if ((type_bits & (1u << i)) &&
            (mp->memoryTypes[i].propertyFlags & req) == req) {
            return i;
        }
    }
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++) {
        if (type_bits & (1u << i)) return i;
    }
    return UINT32_MAX;
}

struct VkProcs {
    PFN_vkGetInstanceProcAddr gipa;
    PFN_vkGetDeviceProcAddr gdpa;
    PFN_vkCreateInstance CreateInstance;
    PFN_vkDestroyInstance DestroyInstance;
    PFN_vkEnumerateInstanceExtensionProperties EnumerateInstanceExtensionProperties;
    PFN_vkEnumeratePhysicalDevices EnumeratePhysicalDevices;
    PFN_vkEnumerateDeviceExtensionProperties EnumerateDeviceExtensionProperties;
    PFN_vkGetPhysicalDeviceProperties2 GetPhysicalDeviceProperties2;
    PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties;
    PFN_vkGetPhysicalDeviceImageFormatProperties2 GetPhysicalDeviceImageFormatProperties2;
    PFN_vkCreateDevice CreateDevice;
    PFN_vkDestroyDevice DestroyDevice;
    PFN_vkGetDeviceQueue GetDeviceQueue;
    PFN_vkCreateCommandPool CreateCommandPool;
    PFN_vkDestroyCommandPool DestroyCommandPool;
    PFN_vkAllocateCommandBuffers AllocateCommandBuffers;
    PFN_vkBeginCommandBuffer BeginCommandBuffer;
    PFN_vkEndCommandBuffer EndCommandBuffer;
    PFN_vkResetCommandBuffer ResetCommandBuffer;
    PFN_vkQueueSubmit QueueSubmit;
    PFN_vkQueueWaitIdle QueueWaitIdle;
    PFN_vkDeviceWaitIdle DeviceWaitIdle;
    PFN_vkCreateFence CreateFence;
    PFN_vkDestroyFence DestroyFence;
    PFN_vkWaitForFences WaitForFences;
    PFN_vkResetFences ResetFences;
    PFN_vkCreateImage CreateImage;
    PFN_vkDestroyImage DestroyImage;
    PFN_vkGetImageMemoryRequirements GetImageMemoryRequirements;
    PFN_vkBindImageMemory BindImageMemory;
    PFN_vkBindImageMemory2 BindImageMemory2;
    PFN_vkCreateImageView CreateImageView;
    PFN_vkDestroyImageView DestroyImageView;
    PFN_vkCreateBuffer CreateBuffer;
    PFN_vkDestroyBuffer DestroyBuffer;
    PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements;
    PFN_vkBindBufferMemory BindBufferMemory;
    PFN_vkAllocateMemory AllocateMemory;
    PFN_vkFreeMemory FreeMemory;
    PFN_vkMapMemory MapMemory;
    PFN_vkUnmapMemory UnmapMemory;
    PFN_vkCreateRenderPass CreateRenderPass;
    PFN_vkDestroyRenderPass DestroyRenderPass;
    PFN_vkCreateFramebuffer CreateFramebuffer;
    PFN_vkDestroyFramebuffer DestroyFramebuffer;
    PFN_vkCmdBeginRenderPass CmdBeginRenderPass;
    PFN_vkCmdEndRenderPass CmdEndRenderPass;
    PFN_vkCmdPipelineBarrier CmdPipelineBarrier;
    PFN_vkCmdClearColorImage CmdClearColorImage;
    PFN_vkCreateShaderModule CreateShaderModule;
    PFN_vkDestroyShaderModule DestroyShaderModule;
    PFN_vkCreateDescriptorSetLayout CreateDescriptorSetLayout;
    PFN_vkDestroyDescriptorSetLayout DestroyDescriptorSetLayout;
    PFN_vkCreatePipelineLayout CreatePipelineLayout;
    PFN_vkDestroyPipelineLayout DestroyPipelineLayout;
    PFN_vkCreateComputePipelines CreateComputePipelines;
    PFN_vkDestroyPipeline DestroyPipeline;
    PFN_vkCreateDescriptorPool CreateDescriptorPool;
    PFN_vkDestroyDescriptorPool DestroyDescriptorPool;
    PFN_vkAllocateDescriptorSets AllocateDescriptorSets;
    PFN_vkUpdateDescriptorSets UpdateDescriptorSets;
    PFN_vkCmdBindPipeline CmdBindPipeline;
    PFN_vkCmdBindDescriptorSets CmdBindDescriptorSets;
    PFN_vkCmdPushConstants CmdPushConstants;
    PFN_vkCmdDispatch CmdDispatch;
    PFN_vkGetAndroidHardwareBufferPropertiesANDROID GetAndroidHardwareBufferPropertiesANDROID;
    PFN_vkCreateSamplerYcbcrConversion CreateSamplerYcbcrConversion;
    PFN_vkDestroySamplerYcbcrConversion DestroySamplerYcbcrConversion;
};

#define LOAD_INST(vk, inst, fn) (vk)->fn = (PFN_vk##fn)(vk)->gipa((inst), "vk" #fn)
#define LOAD_DEV(vk, dev, fn) (vk)->fn = (PFN_vk##fn)(vk)->gdpa((dev), "vk" #fn)

static int test_ahb_import(struct VkProcs *vk, VkDevice dev,
                           const VkPhysicalDeviceMemoryProperties *mp,
                           const char *label, uint32_t w, uint32_t h,
                           uint32_t ahb_fmt, uint64_t ahb_usage,
                           bool is_yuv, bool mutable_rgba_srgb) {
    AHardwareBuffer_Desc desc = {
        .width = w,
        .height = h,
        .layers = 1,
        .format = ahb_fmt,
        .usage = ahb_usage,
    };
    AHardwareBuffer *ahb = NULL;
    int ar = AHardwareBuffer_allocate(&desc, &ahb);
    if (ar != 0 || !ahb) {
        printf("AHB[%s]: FAIL AHardwareBuffer_allocate rc=%d\n", label, ar);
        return 1;
    }

    VkAndroidHardwareBufferFormatPropertiesANDROID fmt_props = {
        .sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_FORMAT_PROPERTIES_ANDROID,
    };
    VkAndroidHardwareBufferPropertiesANDROID ahb_props = {
        .sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID,
        .pNext = &fmt_props,
    };
    VkResult vr = vk->GetAndroidHardwareBufferPropertiesANDROID(dev, ahb, &ahb_props);
    if (vr != VK_SUCCESS) {
        printf("AHB[%s]: FAIL vkGetAndroidHardwareBufferPropertiesANDROID vr=%d\n", label, vr);
        AHardwareBuffer_release(ahb);
        return 1;
    }

    VkExternalFormatANDROID ext_fmt = {
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_FORMAT_ANDROID,
        .externalFormat = is_yuv ? fmt_props.externalFormat : 0,
    };
    VkFormat fmt_list[2] = {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB};
    VkImageFormatListCreateInfo list_ci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO,
        .pNext = &ext_fmt,
        .viewFormatCount = 2,
        .pViewFormats = fmt_list,
    };
    VkExternalMemoryImageCreateInfo ext_img_ci = {
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
        .pNext = mutable_rgba_srgb ? (const void *)&list_ci : (const void *)&ext_fmt,
        .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID,
    };
    VkImageCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .pNext = &ext_img_ci,
        .flags = mutable_rgba_srgb ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = is_yuv ? VK_FORMAT_UNDEFINED : fmt_props.format,
        .extent = {w, h, 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = is_yuv ? VK_IMAGE_USAGE_SAMPLED_BIT
                        : (VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT),
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkImage img = VK_NULL_HANDLE;
    vr = vk->CreateImage(dev, &ici, NULL, &img);
    if (vr != VK_SUCCESS) {
        printf("AHB[%s]: FAIL vkCreateImage vr=%d (fmt=%d extFmt=%llu)\n",
               label, vr, fmt_props.format, (unsigned long long)fmt_props.externalFormat);
        AHardwareBuffer_release(ahb);
        return 1;
    }

    VkImportAndroidHardwareBufferInfoANDROID import_info = {
        .sType = VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID,
        .buffer = ahb,
    };
    VkMemoryDedicatedAllocateInfo ded_info = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
        .pNext = &import_info,
        .image = img,
    };
    uint32_t mtype = find_mem_type(mp, ahb_props.memoryTypeBits, 0);
    if (mtype == UINT32_MAX) mtype = 0;
    VkMemoryAllocateInfo mai = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .pNext = &ded_info,
        .allocationSize = ahb_props.allocationSize,
        .memoryTypeIndex = mtype,
    };
    VkDeviceMemory mem = VK_NULL_HANDLE;
    vr = vk->AllocateMemory(dev, &mai, NULL, &mem);
    if (vr != VK_SUCCESS) {
        printf("AHB[%s]: FAIL vkAllocateMemory vr=%d size=%llu bits=0x%x\n",
               label, vr, (unsigned long long)ahb_props.allocationSize, ahb_props.memoryTypeBits);
        vk->DestroyImage(dev, img, NULL);
        AHardwareBuffer_release(ahb);
        return 1;
    }

    VkBindImageMemoryInfo binfo = {
        .sType = VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO,
        .image = img,
        .memory = mem,
        .memoryOffset = 0,
    };
    vr = vk->BindImageMemory2(dev, 1, &binfo);
    if (vr != VK_SUCCESS) {
        printf("AHB[%s]: FAIL vkBindImageMemory2 vr=%d\n", label, vr);
        vk->FreeMemory(dev, mem, NULL);
        vk->DestroyImage(dev, img, NULL);
        AHardwareBuffer_release(ahb);
        return 1;
    }

    VkSamplerYcbcrConversion ycbcr = VK_NULL_HANDLE;
    VkSamplerYcbcrConversionInfo ycbcr_info = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO,
        .pNext = &ext_fmt,
    };
    if (is_yuv && vk->CreateSamplerYcbcrConversion) {
        VkSamplerYcbcrConversionCreateInfo yci = {
            .sType = VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_CREATE_INFO,
            .pNext = &ext_fmt,
            .format = VK_FORMAT_UNDEFINED,
            .ycbcrModel = fmt_props.suggestedYcbcrModel,
            .ycbcrRange = fmt_props.suggestedYcbcrRange,
            .components = fmt_props.samplerYcbcrConversionComponents,
            .xChromaOffset = fmt_props.suggestedXChromaOffset,
            .yChromaOffset = fmt_props.suggestedYChromaOffset,
            .chromaFilter = VK_FILTER_LINEAR,
        };
        vr = vk->CreateSamplerYcbcrConversion(dev, &yci, NULL, &ycbcr);
        if (vr != VK_SUCCESS) {
            printf("AHB[%s]: FAIL CreateSamplerYcbcrConversion vr=%d\n", label, vr);
            vk->FreeMemory(dev, mem, NULL);
            vk->DestroyImage(dev, img, NULL);
            AHardwareBuffer_release(ahb);
            return 1;
        }
        ycbcr_info.pNext = NULL;
        ycbcr_info.conversion = ycbcr;
    }

    VkImageViewCreateInfo ivci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .pNext = (is_yuv && ycbcr) ? (const void *)&ycbcr_info : NULL,
        .image = img,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = is_yuv ? VK_FORMAT_UNDEFINED
                         : (mutable_rgba_srgb ? VK_FORMAT_R8G8B8A8_SRGB : fmt_props.format),
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageView view = VK_NULL_HANDLE;
    vr = vk->CreateImageView(dev, &ivci, NULL, &view);
    if (vr != VK_SUCCESS) {
        printf("AHB[%s]: FAIL vkCreateImageView vr=%d\n", label, vr);
        if (ycbcr) vk->DestroySamplerYcbcrConversion(dev, ycbcr, NULL);
        vk->FreeMemory(dev, mem, NULL);
        vk->DestroyImage(dev, img, NULL);
        AHardwareBuffer_release(ahb);
        return 1;
    }

    printf("AHB[%s]: PASS size=%llu fmt=%d extFmt=%llu memTypeBits=0x%x features=0x%x\n",
           label, (unsigned long long)ahb_props.allocationSize, fmt_props.format,
           (unsigned long long)fmt_props.externalFormat, ahb_props.memoryTypeBits,
           fmt_props.formatFeatures);

    vk->DestroyImageView(dev, view, NULL);
    if (ycbcr) vk->DestroySamplerYcbcrConversion(dev, ycbcr, NULL);
    vk->FreeMemory(dev, mem, NULL);
    vk->DestroyImage(dev, img, NULL);
    AHardwareBuffer_release(ahb);
    return 0;
}

int main(int argc, char **argv) {
    const char *icd_path = NULL;
    bool use_loader = false;
    uint32_t gfx_iters = 300;
    uint32_t comp_loops = 512;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--loader") == 0) {
            use_loader = true;
        } else if (strcmp(argv[i], "--icd") == 0 && i + 1 < argc) {
            icd_path = argv[++i];
        } else if (strcmp(argv[i], "--iters") == 0 && i + 1 < argc) {
            gfx_iters = (uint32_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--comp-loops") == 0 && i + 1 < argc) {
            comp_loops = (uint32_t)atoi(argv[++i]);
        }
    }

    if (!use_loader && !icd_path) {
        fprintf(stderr, "Usage: %s (--loader | --icd <path>) [--iters N] [--comp-loops M]\n", argv[0]);
        return 2;
    }

    struct VkProcs vk = {0};
    void *lib = dlopen(use_loader ? "libvulkan.so" : icd_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        fprintf(stderr, "dlopen failed: %s\n", dlerror());
        return 1;
    }
    hwvulkan_device_t *hal_dev = NULL;
    if (use_loader) {
        vk.gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
        if (!vk.gipa) {
            fprintf(stderr, "Could not resolve vkGetInstanceProcAddr\n");
            return 1;
        }
        LOAD_INST(&vk, VK_NULL_HANDLE, CreateInstance);
        LOAD_INST(&vk, VK_NULL_HANDLE, EnumerateInstanceExtensionProperties);
    } else {
        typedef VkResult (*PFN_neg)(uint32_t *);
        PFN_neg neg = (PFN_neg)dlsym(lib, "vk_icdNegotiateLoaderICDInterfaceVersion");
        if (neg) {
            uint32_t v = 5;
            neg(&v);
        }
        vk.gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vk_icdGetInstanceProcAddr");
        if (!vk.gipa) vk.gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
        if (vk.gipa) {
            LOAD_INST(&vk, VK_NULL_HANDLE, CreateInstance);
            LOAD_INST(&vk, VK_NULL_HANDLE, EnumerateInstanceExtensionProperties);
        } else {
            hwvulkan_module_t *hmi = (hwvulkan_module_t *)dlsym(lib, HAL_MODULE_INFO_SYM_AS_STR);
            if (!hmi || !hmi->common.methods || !hmi->common.methods->open) {
                fprintf(stderr, "Could not resolve HMI or vkGetInstanceProcAddr\n");
                return 1;
            }
            int hrc = hmi->common.methods->open(&hmi->common, HWVULKAN_DEVICE_0,
                                                (struct hw_device_t **)&hal_dev);
            if (hrc != 0 || !hal_dev) {
                fprintf(stderr, "hal open(vk0) failed: %d\n", hrc);
                return 1;
            }
            vk.gipa = hal_dev->GetInstanceProcAddr;
            vk.CreateInstance = hal_dev->CreateInstance;
            vk.EnumerateInstanceExtensionProperties = hal_dev->EnumerateInstanceExtensionProperties;
        }
    }

    uint32_t ie_cnt = 0;
    vk.EnumerateInstanceExtensionProperties(NULL, &ie_cnt, NULL);
    VkExtensionProperties *ie_props = calloc(ie_cnt ? ie_cnt : 1, sizeof(VkExtensionProperties));
    if (ie_cnt) vk.EnumerateInstanceExtensionProperties(NULL, &ie_cnt, ie_props);
    const char *inst_exts[4];
    uint32_t inst_ext_cnt = 0;
    const char *want_iexts[] = {
        VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME,
        VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME,
    };
    for (int w = 0; w < 2; w++) {
        for (uint32_t j = 0; j < ie_cnt; j++) {
            if (strcmp(ie_props[j].extensionName, want_iexts[w]) == 0) {
                inst_exts[inst_ext_cnt++] = want_iexts[w];
                break;
            }
        }
    }
    free(ie_props);

    VkApplicationInfo app_info = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "vk_bench_verify",
        .applicationVersion = 1,
        .apiVersion = VK_API_VERSION_1_1,
    };
    VkInstanceCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app_info,
        .enabledExtensionCount = inst_ext_cnt,
        .ppEnabledExtensionNames = inst_exts,
    };
    VkInstance inst = VK_NULL_HANDLE;
    VkResult vr = vk.CreateInstance(&ici, NULL, &inst);
    if (vr != VK_SUCCESS) {
        fprintf(stderr, "vkCreateInstance failed: %d\n", vr);
        return 1;
    }

    LOAD_INST(&vk, inst, DestroyInstance);
    LOAD_INST(&vk, inst, EnumeratePhysicalDevices);
    LOAD_INST(&vk, inst, EnumerateDeviceExtensionProperties);
    LOAD_INST(&vk, inst, GetPhysicalDeviceProperties2);
    LOAD_INST(&vk, inst, GetPhysicalDeviceMemoryProperties);
    LOAD_INST(&vk, inst, GetPhysicalDeviceQueueFamilyProperties);
    LOAD_INST(&vk, inst, GetPhysicalDeviceImageFormatProperties2);
    LOAD_INST(&vk, inst, CreateDevice);
    vk.gdpa = (PFN_vkGetDeviceProcAddr)vk.gipa(inst, "vkGetDeviceProcAddr");

    uint32_t pd_cnt = 0;
    vk.EnumeratePhysicalDevices(inst, &pd_cnt, NULL);
    if (pd_cnt == 0) {
        fprintf(stderr, "No Vulkan physical devices\n");
        return 1;
    }
    VkPhysicalDevice pdevs[4];
    if (pd_cnt > 4) pd_cnt = 4;
    vk.EnumeratePhysicalDevices(inst, &pd_cnt, pdevs);
    VkPhysicalDevice pd = pdevs[0];

    VkPhysicalDeviceDriverProperties drv_props = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES,
    };
    VkPhysicalDeviceProperties2 props2 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
        .pNext = &drv_props,
    };
    vk.GetPhysicalDeviceProperties2(pd, &props2);
    uint32_t api = props2.properties.apiVersion;
    printf("DEVICE: %s | API %u.%u.%u | vendor=0x%04x device=0x%04x | driverID=%d\n",
           props2.properties.deviceName,
           VK_VERSION_MAJOR(api), VK_VERSION_MINOR(api), VK_VERSION_PATCH(api),
           props2.properties.vendorID, props2.properties.deviceID, drv_props.driverID);
    printf("DRIVER: %s | %s\n", drv_props.driverName, drv_props.driverInfo);

    VkPhysicalDeviceExternalImageFormatInfo ext_img_fmt = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO,
        .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID,
    };
    VkPhysicalDeviceImageFormatInfo2 ifi2 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2,
        .pNext = &ext_img_fmt,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .type = VK_IMAGE_TYPE_2D,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
    };
    VkAndroidHardwareBufferUsageANDROID ahb_usage_out = {
        .sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_USAGE_ANDROID,
    };
    VkImageFormatProperties2 ifp2 = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2,
        .pNext = &ahb_usage_out,
    };
    vr = vk.GetPhysicalDeviceImageFormatProperties2(pd, &ifi2, &ifp2);
    printf("AHB_RGBA8_USAGE: vr=%d androidHardwareBufferUsage=0x%llx (UBWC_0x10000000=%s)\n",
           vr, (unsigned long long)ahb_usage_out.androidHardwareBufferUsage,
           (ahb_usage_out.androidHardwareBufferUsage & 0x10000000ULL) ? "YES" : "NO");

    uint32_t qf_cnt = 0;
    vk.GetPhysicalDeviceQueueFamilyProperties(pd, &qf_cnt, NULL);
    VkQueueFamilyProperties *qfs = calloc(qf_cnt, sizeof(VkQueueFamilyProperties));
    vk.GetPhysicalDeviceQueueFamilyProperties(pd, &qf_cnt, qfs);
    uint32_t qfam = 0;
    for (uint32_t i = 0; i < qf_cnt; i++) {
        if ((qfs[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) ==
            (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) {
            qfam = i;
            break;
        }
    }
    free(qfs);

    uint32_t de_cnt = 0;
    vk.EnumerateDeviceExtensionProperties(pd, NULL, &de_cnt, NULL);
    VkExtensionProperties *de_props = calloc(de_cnt ? de_cnt : 1, sizeof(VkExtensionProperties));
    if (de_cnt) vk.EnumerateDeviceExtensionProperties(pd, NULL, &de_cnt, de_props);
    const char *want_dexts[] = {
        VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME,
        VK_KHR_SAMPLER_YCBCR_CONVERSION_EXTENSION_NAME,
        VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME,
        VK_KHR_DEDICATED_ALLOCATION_EXTENSION_NAME,
        VK_KHR_BIND_MEMORY_2_EXTENSION_NAME,
        VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME,
        VK_KHR_MAINTENANCE1_EXTENSION_NAME,
        VK_KHR_IMAGE_FORMAT_LIST_EXTENSION_NAME,
        VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME,
    };
    const char *dev_exts[12];
    uint32_t dev_ext_cnt = 0;
    for (size_t w = 0; w < sizeof(want_dexts) / sizeof(want_dexts[0]); w++) {
        for (uint32_t j = 0; j < de_cnt; j++) {
            if (strcmp(de_props[j].extensionName, want_dexts[w]) == 0) {
                dev_exts[dev_ext_cnt++] = want_dexts[w];
                break;
            }
        }
    }
    free(de_props);

    VkPhysicalDeviceSamplerYcbcrConversionFeatures ycbcr_feat = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES,
        .samplerYcbcrConversion = VK_TRUE,
    };
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = qfam,
        .queueCount = 1,
        .pQueuePriorities = &prio,
    };
    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &ycbcr_feat,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &qci,
        .enabledExtensionCount = dev_ext_cnt,
        .ppEnabledExtensionNames = dev_exts,
    };
    VkDevice dev = VK_NULL_HANDLE;
    vr = vk.CreateDevice(pd, &dci, NULL, &dev);
    if (vr != VK_SUCCESS) {
        fprintf(stderr, "vkCreateDevice failed: %d\n", vr);
        return 1;
    }

    LOAD_DEV(&vk, dev, DestroyDevice);
    LOAD_DEV(&vk, dev, GetDeviceQueue);
    LOAD_DEV(&vk, dev, CreateCommandPool);
    LOAD_DEV(&vk, dev, DestroyCommandPool);
    LOAD_DEV(&vk, dev, AllocateCommandBuffers);
    LOAD_DEV(&vk, dev, BeginCommandBuffer);
    LOAD_DEV(&vk, dev, EndCommandBuffer);
    LOAD_DEV(&vk, dev, ResetCommandBuffer);
    LOAD_DEV(&vk, dev, QueueSubmit);
    LOAD_DEV(&vk, dev, QueueWaitIdle);
    LOAD_DEV(&vk, dev, DeviceWaitIdle);
    LOAD_DEV(&vk, dev, CreateFence);
    LOAD_DEV(&vk, dev, DestroyFence);
    LOAD_DEV(&vk, dev, WaitForFences);
    LOAD_DEV(&vk, dev, ResetFences);
    LOAD_DEV(&vk, dev, CreateImage);
    LOAD_DEV(&vk, dev, DestroyImage);
    LOAD_DEV(&vk, dev, GetImageMemoryRequirements);
    LOAD_DEV(&vk, dev, BindImageMemory);
    LOAD_DEV(&vk, dev, BindImageMemory2);
    LOAD_DEV(&vk, dev, CreateImageView);
    LOAD_DEV(&vk, dev, DestroyImageView);
    LOAD_DEV(&vk, dev, CreateBuffer);
    LOAD_DEV(&vk, dev, DestroyBuffer);
    LOAD_DEV(&vk, dev, GetBufferMemoryRequirements);
    LOAD_DEV(&vk, dev, BindBufferMemory);
    LOAD_DEV(&vk, dev, AllocateMemory);
    LOAD_DEV(&vk, dev, FreeMemory);
    LOAD_DEV(&vk, dev, MapMemory);
    LOAD_DEV(&vk, dev, UnmapMemory);
    LOAD_DEV(&vk, dev, CreateRenderPass);
    LOAD_DEV(&vk, dev, DestroyRenderPass);
    LOAD_DEV(&vk, dev, CreateFramebuffer);
    LOAD_DEV(&vk, dev, DestroyFramebuffer);
    LOAD_DEV(&vk, dev, CmdBeginRenderPass);
    LOAD_DEV(&vk, dev, CmdEndRenderPass);
    LOAD_DEV(&vk, dev, CmdPipelineBarrier);
    LOAD_DEV(&vk, dev, CmdClearColorImage);
    LOAD_DEV(&vk, dev, CreateShaderModule);
    LOAD_DEV(&vk, dev, DestroyShaderModule);
    LOAD_DEV(&vk, dev, CreateDescriptorSetLayout);
    LOAD_DEV(&vk, dev, DestroyDescriptorSetLayout);
    LOAD_DEV(&vk, dev, CreatePipelineLayout);
    LOAD_DEV(&vk, dev, DestroyPipelineLayout);
    LOAD_DEV(&vk, dev, CreateComputePipelines);
    LOAD_DEV(&vk, dev, DestroyPipeline);
    LOAD_DEV(&vk, dev, CreateDescriptorPool);
    LOAD_DEV(&vk, dev, DestroyDescriptorPool);
    LOAD_DEV(&vk, dev, AllocateDescriptorSets);
    LOAD_DEV(&vk, dev, UpdateDescriptorSets);
    LOAD_DEV(&vk, dev, CmdBindPipeline);
    LOAD_DEV(&vk, dev, CmdBindDescriptorSets);
    LOAD_DEV(&vk, dev, CmdPushConstants);
    LOAD_DEV(&vk, dev, CmdDispatch);
    LOAD_DEV(&vk, dev, GetAndroidHardwareBufferPropertiesANDROID);
    LOAD_DEV(&vk, dev, CreateSamplerYcbcrConversion);
    LOAD_DEV(&vk, dev, DestroySamplerYcbcrConversion);

    VkPhysicalDeviceMemoryProperties mp;
    vk.GetPhysicalDeviceMemoryProperties(pd, &mp);

    int ahb_fails = 0;
    ahb_fails += test_ahb_import(&vk, dev, &mp, "RGBA8_UBWC_MUTABLE", 1080, 2400,
                                 AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
                                 AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                                 AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER,
                                 false, true);
    ahb_fails += test_ahb_import(&vk, dev, &mp, "RGBA8_LINEAR", 512, 512,
                                 AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
                                 AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN |
                                 AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE,
                                 false, false);
    ahb_fails += test_ahb_import(&vk, dev, &mp, "YUV420_NV12", 1920, 1080,
                                 AHARDWAREBUFFER_FORMAT_Y8Cb8Cr8_420,
                                 AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE,
                                 true, false);

    // Telemetry before
    long rst_before = read_long_file("/sys/class/kgsl/kgsl-3d0/reset_count");
    long gpu_t_before = read_thermal_by_type("gpuss-0");
    if (gpu_t_before < 0) gpu_t_before = read_thermal_by_type("gpuss-0-usr");
    if (gpu_t_before < 0) gpu_t_before = read_thermal_by_type("gpu-0");
    long skin_t_before = read_thermal_by_type("skin-msm-therm");
    if (skin_t_before < 0) skin_t_before = read_thermal_by_type("skin-therm-usr");
    print_gmcinfo("BEFORE");

    VkQueue queue = VK_NULL_HANDLE;
    vk.GetDeviceQueue(dev, qfam, 0, &queue);

    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandPoolCreateInfo cpci = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = qfam,
    };
    vk.CreateCommandPool(dev, &cpci, NULL, &pool);

    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo cbai = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    vk.AllocateCommandBuffers(dev, &cbai, &cmd);
    VkFenceCreateInfo fci = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence = VK_NULL_HANDLE;
    vk.CreateFence(dev, &fci, NULL, &fence);

    // Bench A: Graphics RenderPass with MUTABLE RGBA8 <-> SRGB target (1920x1080)
    VkFormat rt_fmts[2] = {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB};
    VkImageFormatListCreateInfo rt_list = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO,
        .viewFormatCount = 2,
        .pViewFormats = rt_fmts,
    };
    VkImageCreateInfo rt_ci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .pNext = &rt_list,
        .flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = {1920, 1080, 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    VkImage rt_img = VK_NULL_HANDLE;
    vk.CreateImage(dev, &rt_ci, NULL, &rt_img);
    VkMemoryRequirements rt_mr;
    vk.GetImageMemoryRequirements(dev, rt_img, &rt_mr);
    uint32_t rt_mt = find_mem_type(&mp, rt_mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkMemoryAllocateInfo rt_mai = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = rt_mr.size,
        .memoryTypeIndex = rt_mt,
    };
    VkDeviceMemory rt_mem = VK_NULL_HANDLE;
    vk.AllocateMemory(dev, &rt_mai, NULL, &rt_mem);
    vk.BindImageMemory(dev, rt_img, rt_mem, 0);

    VkImageViewCreateInfo rt_vci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = rt_img,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_SRGB,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    VkImageView rt_view = VK_NULL_HANDLE;
    vk.CreateImageView(dev, &rt_vci, NULL, &rt_view);

    VkAttachmentDescription att = {
        .format = VK_FORMAT_R8G8B8A8_SRGB,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
    };
    VkAttachmentReference att_ref = {.attachment = 0, .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subp = {
        .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1,
        .pColorAttachments = &att_ref,
    };
    VkRenderPassCreateInfo rpci = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 1,
        .pAttachments = &att,
        .subpassCount = 1,
        .pSubpasses = &subp,
    };
    VkRenderPass rp = VK_NULL_HANDLE;
    vk.CreateRenderPass(dev, &rpci, NULL, &rp);
    VkFramebufferCreateInfo fbci = {
        .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
        .renderPass = rp,
        .attachmentCount = 1,
        .pAttachments = &rt_view,
        .width = 1920,
        .height = 1080,
        .layers = 1,
    };
    VkFramebuffer fb = VK_NULL_HANDLE;
    vk.CreateFramebuffer(dev, &fbci, NULL, &fb);

    VkCommandBufferBeginInfo cbbi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VkClearValue cv = {.color = {.float32 = {0.2f, 0.4f, 0.8f, 1.0f}}};
    VkRenderPassBeginInfo rpbi = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = rp,
        .framebuffer = fb,
        .renderArea = {{0, 0}, {1920, 1080}},
        .clearValueCount = 1,
        .pClearValues = &cv,
    };
    VkSubmitInfo si = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers = &cmd,
    };

    // Record 4 renderpasses per submission for clear submission vs GPU overhead balance
    vk.BeginCommandBuffer(cmd, &cbbi);
    for (int k = 0; k < 4; k++) {
        vk.CmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);
        vk.CmdEndRenderPass(cmd);
    }
    vk.EndCommandBuffer(cmd);

    for (uint32_t i = 0; i < 15; i++) {
        vk.ResetFences(dev, 1, &fence);
        vk.QueueSubmit(queue, 1, &si, fence);
        vk.WaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX);
    }
    double t0 = now_ms();
    for (uint32_t i = 0; i < gfx_iters; i++) {
        vk.ResetFences(dev, 1, &fence);
        vk.QueueSubmit(queue, 1, &si, fence);
        vk.WaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX);
    }
    double gfx_ms = now_ms() - t0;
    long gfx_clk = read_long_file("/sys/class/kgsl/kgsl-3d0/clock_mhz");
    printf("BENCH_GFX: iters=%u (x4 passes=%u) total_ms=%.2f avg_submit_ms=%.3f pass_per_sec=%.1f gpuclk_mhz=%ld\n",
           gfx_iters, gfx_iters * 4, gfx_ms, gfx_ms / gfx_iters,
           ((double)gfx_iters * 4.0) / (gfx_ms / 1000.0), gfx_clk);

    vk.DestroyFramebuffer(dev, fb, NULL);
    vk.DestroyRenderPass(dev, rp, NULL);
    vk.DestroyImageView(dev, rt_view, NULL);
    vk.DestroyImage(dev, rt_img, NULL);
    vk.FreeMemory(dev, rt_mem, NULL);

    // Bench B: Compute FMA throughput
    const uint32_t elem_cnt = 131072; // 131072 * 16B = 2 MiB
    VkDeviceSize buf_bytes = (VkDeviceSize)elem_cnt * 16;
    VkBufferCreateInfo bci = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = buf_bytes,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
    };
    VkBuffer cbuf = VK_NULL_HANDLE;
    vk.CreateBuffer(dev, &bci, NULL, &cbuf);
    VkMemoryRequirements bmr;
    vk.GetBufferMemoryRequirements(dev, cbuf, &bmr);
    uint32_t bmt = find_mem_type(&mp, bmr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkMemoryAllocateInfo bmai = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = bmr.size,
        .memoryTypeIndex = bmt,
    };
    VkDeviceMemory bmem = VK_NULL_HANDLE;
    vk.AllocateMemory(dev, &bmai, NULL, &bmem);
    vk.BindBufferMemory(dev, cbuf, bmem, 0);

    VkShaderModuleCreateInfo smci = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = sizeof(fma_comp_spv),
        .pCode = fma_comp_spv,
    };
    VkShaderModule sm = VK_NULL_HANDLE;
    vk.CreateShaderModule(dev, &smci, NULL, &sm);

    VkDescriptorSetLayoutBinding dslb = {
        .binding = 0,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .descriptorCount = 1,
        .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
    };
    VkDescriptorSetLayoutCreateInfo dslci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 1,
        .pBindings = &dslb,
    };
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
    vk.CreateDescriptorSetLayout(dev, &dslci, NULL, &dsl);

    struct { uint32_t count; uint32_t loops; } pc = {elem_cnt, comp_loops};
    VkPushConstantRange pcr = {
        .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT,
        .offset = 0,
        .size = sizeof(pc),
    };
    VkPipelineLayoutCreateInfo plci = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1,
        .pSetLayouts = &dsl,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &pcr,
    };
    VkPipelineLayout pl = VK_NULL_HANDLE;
    vk.CreatePipelineLayout(dev, &plci, NULL, &pl);

    VkComputePipelineCreateInfo cppl = {
        .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_COMPUTE_BIT,
            .module = sm,
            .pName = "main",
        },
        .layout = pl,
    };
    VkPipeline pipe = VK_NULL_HANDLE;
    vk.CreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cppl, NULL, &pipe);

    VkDescriptorPoolSize dps = {
        .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .descriptorCount = 1,
    };
    VkDescriptorPoolCreateInfo dpci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 1,
        .poolSizeCount = 1,
        .pPoolSizes = &dps,
    };
    VkDescriptorPool dp = VK_NULL_HANDLE;
    vk.CreateDescriptorPool(dev, &dpci, NULL, &dp);
    VkDescriptorSetAllocateInfo dsai = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = dp,
        .descriptorSetCount = 1,
        .pSetLayouts = &dsl,
    };
    VkDescriptorSet ds = VK_NULL_HANDLE;
    vk.AllocateDescriptorSets(dev, &dsai, &ds);
    VkDescriptorBufferInfo dbi = {.buffer = cbuf, .offset = 0, .range = buf_bytes};
    VkWriteDescriptorSet wds = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = ds,
        .dstBinding = 0,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .pBufferInfo = &dbi,
    };
    vk.UpdateDescriptorSets(dev, 1, &wds, 0, NULL);

    vk.ResetCommandBuffer(cmd, 0);
    vk.BeginCommandBuffer(cmd, &cbbi);
    vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    vk.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
    vk.CmdPushConstants(cmd, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
    vk.CmdDispatch(cmd, elem_cnt / 128, 1, 1);
    vk.EndCommandBuffer(cmd);

    for (int i = 0; i < 3; i++) {
        vk.ResetFences(dev, 1, &fence);
        vk.QueueSubmit(queue, 1, &si, fence);
        vk.WaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX);
    }
    const uint32_t comp_dispatches = 30;
    t0 = now_ms();
    for (uint32_t i = 0; i < comp_dispatches; i++) {
        vk.ResetFences(dev, 1, &fence);
        vk.QueueSubmit(queue, 1, &si, fence);
        vk.WaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX);
    }
    double comp_ms = now_ms() - t0;
    long comp_clk = read_long_file("/sys/class/kgsl/kgsl-3d0/clock_mhz");
    // Per element per loop: 4 * vec4 fma = 4 * 4 * 2 = 32 FLOPs
    double total_flops = (double)comp_dispatches * (double)elem_cnt * (double)comp_loops * 32.0;
    double gflops = (total_flops / 1.0e9) / (comp_ms / 1000.0);
    printf("BENCH_COMP: dispatches=%u elem=%u loops=%u total_ms=%.2f gflops=%.2f gpuclk_mhz=%ld\n",
           comp_dispatches, elem_cnt, comp_loops, comp_ms, gflops, comp_clk);

    long rst_after = read_long_file("/sys/class/kgsl/kgsl-3d0/reset_count");
    long gpu_t_after = read_thermal_by_type("gpuss-0");
    if (gpu_t_after < 0) gpu_t_after = read_thermal_by_type("gpuss-0-usr");
    if (gpu_t_after < 0) gpu_t_after = read_thermal_by_type("gpu-0");
    long skin_t_after = read_thermal_by_type("skin-msm-therm");
    if (skin_t_after < 0) skin_t_after = read_thermal_by_type("skin-therm-usr");
    print_gmcinfo("AFTER");
    printf("TELEMETRY: reset_delta=%ld gpuss0_mC=%ld->%ld skin_mC=%ld->%ld\n",
           (rst_after >= 0 && rst_before >= 0) ? (rst_after - rst_before) : -1,
           gpu_t_before, gpu_t_after, skin_t_before, skin_t_after);

    vk.DestroyDescriptorPool(dev, dp, NULL);
    vk.DestroyPipeline(dev, pipe, NULL);
    vk.DestroyPipelineLayout(dev, pl, NULL);
    vk.DestroyDescriptorSetLayout(dev, dsl, NULL);
    vk.DestroyShaderModule(dev, sm, NULL);
    vk.DestroyBuffer(dev, cbuf, NULL);
    vk.FreeMemory(dev, bmem, NULL);
    vk.DestroyFence(dev, fence, NULL);
    vk.DestroyCommandPool(dev, pool, NULL);
    vk.DestroyDevice(dev, NULL);
    vk.DestroyInstance(inst, NULL);
    dlclose(lib);
    return ahb_fails ? 1 : 0;
}
