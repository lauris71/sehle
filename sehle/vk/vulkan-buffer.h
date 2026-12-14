#ifndef __SEHLE_VULKAN_BUFFER_H__
#define __SEHLE_VULKAN_BUFFER_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

/*
 * Vulkan buffer backend for SehleBuffer.
 *
 * Usage-dependent layout:
 *  - SEHLE_BUFFER_DYNAMIC / STREAM: a single host-visible, host-coherent buffer
 *    that stays persistently mapped. map() returns the persistent pointer,
 *    unmap() only clears the mapped flag.
 *  - SEHLE_BUFFER_STATIC: a device-local final buffer for rendering plus a
 *    transient host-visible staging buffer created in map() and destroyed in
 *    unmap() (the write-once upload case).
 */

#include <sehle/vk/vulkan-internal.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SehleVkBuffer SehleVkBuffer;

SehleVkBuffer *sehle_vk_buffer_new (SehleVkEngine *vk, VkDeviceSize size, VkBufferUsageFlags usage, unsigned int sehle_usage);
void sehle_vk_buffer_delete (SehleVkBuffer *buf);

/* Return a CPU pointer for writing. For STATIC this creates/maps the staging
 * buffer; for DYNAMIC/STREAM it returns the persistent mapping. */
void *sehle_vk_buffer_map (SehleVkBuffer *buf);
/* Flush and (for STATIC) copy the staging buffer into the final buffer, then
 * free the staging buffer. For DYNAMIC/STREAM this is a flush + flag clear. */
void sehle_vk_buffer_unmap (SehleVkBuffer *buf);

/* Upload host data into the final buffer in one shot (build-time backing-store
 * flush). For DYNAMIC/STREAM this is a memcpy into the mapping; for STATIC it is
 * a transient staging upload. */
void sehle_vk_buffer_upload (SehleVkBuffer *buf, const void *data, VkDeviceSize size);

VkBuffer sehle_vk_buffer_handle (SehleVkBuffer *buf);
VkDeviceSize sehle_vk_buffer_size (SehleVkBuffer *buf);

#ifdef __cplusplus
};
#endif

#endif