//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sehle/buffer.h>

#include <sehle/vk/vulkan-buffer.h>

struct _SehleVkBuffer {
	SehleVkEngine *vk;
	VkDeviceSize size;
	VkBufferUsageFlags usage_flags;
	unsigned int usage; /* SEHLE_BUFFER_DYNAMIC / STATIC / STREAM */

	/* Final buffer (bound for rendering). */
	VkBuffer buffer;
	VkDeviceMemory memory;
	unsigned int coherent;       /* memory is HOST_COHERENT (address-taken) */
	unsigned int mapped : 1;     /* memory is currently vkMapMemory'd */

	/* Persistent host pointer (host-visible usage only). */
	void *mapped_ptr;

	/* Transient staging (STATIC only). */
	VkBuffer staging_buffer;
	VkDeviceMemory staging_memory;
	unsigned int staging_coherent; /* HOST_COHERENT (address-taken) */
	void *staging_ptr;
	unsigned int staging_active : 1;
};

static uint32_t
find_memory_type (SehleVkEngine *vk, uint32_t type_filter,
	VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred)
{
	VkPhysicalDeviceMemoryProperties props;
	vkGetPhysicalDeviceMemoryProperties (vk->physical_device, &props);

	/* First pass: required + preferred. */
	for (uint32_t i = 0; i < props.memoryTypeCount; i++) {
		if ((type_filter & (1u << i)) &&
			(props.memoryTypes[i].propertyFlags & required) == required &&
			(props.memoryTypes[i].propertyFlags & preferred) == preferred) {
			return i;
		}
	}
	/* Second pass: required only. */
	for (uint32_t i = 0; i < props.memoryTypeCount; i++) {
		if ((type_filter & (1u << i)) &&
			(props.memoryTypes[i].propertyFlags & required) == required) {
			return i;
		}
	}
	return UINT32_MAX;
}

static VkResult
allocate_buffer (SehleVkEngine *vk, VkDeviceSize size, VkBufferUsageFlags usage,
	VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred,
	VkBuffer *buffer_out, VkDeviceMemory *memory_out, unsigned int *coherent_out)
{
	VkBufferCreateInfo info;
	memset (&info, 0, sizeof (info));
	info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	info.size = size;
	info.usage = usage;
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	VkResult result = vkCreateBuffer (vk->device, &info, NULL, buffer_out);
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateBuffer failed: %d\n", (int) result);
		return result;
	}

	VkMemoryRequirements reqs;
	vkGetBufferMemoryRequirements (vk->device, *buffer_out, &reqs);

	uint32_t idx = find_memory_type (vk, reqs.memoryTypeBits, required, preferred);
	if (idx == UINT32_MAX) {
		fprintf (stderr, "SehleVulkan: no suitable memory type for buffer\n");
		vkDestroyBuffer (vk->device, *buffer_out, NULL);
		*buffer_out = VK_NULL_HANDLE;
		return VK_ERROR_INITIALIZATION_FAILED;
	}

	VkMemoryAllocateInfo alloc;
	memset (&alloc, 0, sizeof (alloc));
	alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	alloc.allocationSize = reqs.size;
	alloc.memoryTypeIndex = idx;

	result = vkAllocateMemory (vk->device, &alloc, NULL, memory_out);
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkAllocateMemory failed: %d\n", (int) result);
		vkDestroyBuffer (vk->device, *buffer_out, NULL);
		*buffer_out = VK_NULL_HANDLE;
		return result;
	}

	vkBindBufferMemory (vk->device, *buffer_out, *memory_out, 0);

	VkPhysicalDeviceMemoryProperties props;
	vkGetPhysicalDeviceMemoryProperties (vk->physical_device, &props);
	*coherent_out = (props.memoryTypes[idx].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) ? 1 : 0;

	return VK_SUCCESS;
}

static void
destroy_buffer (SehleVkEngine *vk, VkBuffer buffer, VkDeviceMemory memory)
{
	if (buffer != VK_NULL_HANDLE) vkDestroyBuffer (vk->device, buffer, NULL);
	if (memory != VK_NULL_HANDLE) vkFreeMemory (vk->device, memory, NULL);
}

static void
flush_if_needed (SehleVkEngine *vk, VkDeviceMemory memory, unsigned int coherent, VkDeviceSize size)
{
	if (coherent) return;
	VkMappedMemoryRange range;
	memset (&range, 0, sizeof (range));
	range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
	range.memory = memory;
	range.offset = 0;
	range.size = size;
	vkFlushMappedMemoryRanges (vk->device, 1, &range);
}

/* One-shot (blocking) buffer->buffer copy via a transient command buffer. */
static void
copy_buffer (SehleVkEngine *vk, VkBuffer src, VkBuffer dst, VkDeviceSize size)
{
	VkCommandBufferAllocateInfo alloc;
	memset (&alloc, 0, sizeof (alloc));
	alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	alloc.commandPool = vk->command_pool;
	alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	alloc.commandBufferCount = 1;

	VkCommandBuffer cmd;
	if (vkAllocateCommandBuffers (vk->device, &alloc, &cmd) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: cannot allocate upload command buffer\n");
		return;
	}

	VkCommandBufferBeginInfo begin;
	memset (&begin, 0, sizeof (begin));
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

	vkBeginCommandBuffer (cmd, &begin);

	VkBufferCopy region;
	region.srcOffset = 0;
	region.dstOffset = 0;
	region.size = size;
	vkCmdCopyBuffer (cmd, src, dst, 1, &region);

	vkEndCommandBuffer (cmd);

	VkSubmitInfo submit;
	memset (&submit, 0, sizeof (submit));
	submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submit.commandBufferCount = 1;
	submit.pCommandBuffers = &cmd;

	VkFenceCreateInfo fence_info;
	memset (&fence_info, 0, sizeof (fence_info));
	fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	VkFence fence;
	vkCreateFence (vk->device, &fence_info, NULL, &fence);

	vkQueueSubmit (vk->graphics_queue, 1, &submit, fence);
	vkWaitForFences (vk->device, 1, &fence, VK_TRUE, UINT64_MAX);
	vkDestroyFence (vk->device, fence, NULL);

	vkFreeCommandBuffers (vk->device, vk->command_pool, 1, &cmd);
}

SehleVkBuffer *
sehle_vk_buffer_new (SehleVkEngine *vk, VkDeviceSize size, VkBufferUsageFlags usage, unsigned int sehle_usage)
{
	SehleVkBuffer *buf = (SehleVkBuffer *) calloc (1, sizeof (SehleVkBuffer));
	if (!buf) return NULL;
	buf->vk = vk;
	buf->size = size;
	buf->usage_flags = usage;
	buf->usage = sehle_usage;
	buf->staging_buffer = VK_NULL_HANDLE;
	buf->staging_memory = VK_NULL_HANDLE;
	buf->buffer = VK_NULL_HANDLE;
	buf->memory = VK_NULL_HANDLE;

	if (sehle_usage == SEHLE_BUFFER_STATIC) {
		/* Device-local final buffer; uploaded via a transient staging buffer. */
		if (allocate_buffer (vk, size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
				VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0,
				&buf->buffer, &buf->memory, &buf->coherent) != VK_SUCCESS) {
			free (buf);
			return NULL;
		}
	} else {
		/* Host-visible, persistently mapped buffer. */
		if (allocate_buffer (vk, size, usage,
				VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
				VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
				&buf->buffer, &buf->memory, &buf->coherent) != VK_SUCCESS) {
			free (buf);
			return NULL;
		}
		if (vkMapMemory (vk->device, buf->memory, 0, size, 0, &buf->mapped_ptr) != VK_SUCCESS) {
			fprintf (stderr, "SehleVulkan: vkMapMemory failed\n");
			destroy_buffer (vk, buf->buffer, buf->memory);
			free (buf);
			return NULL;
		}
		buf->mapped = 1;
	}

	return buf;
}

void
sehle_vk_buffer_delete (SehleVkBuffer *buf)
{
	if (!buf) return;
	SehleVkEngine *vk = buf->vk;

	if (buf->staging_active) {
		if (buf->staging_ptr && buf->staging_memory != VK_NULL_HANDLE) {
			vkUnmapMemory (vk->device, buf->staging_memory);
		}
		destroy_buffer (vk, buf->staging_buffer, buf->staging_memory);
	}
	if (buf->mapped && buf->mapped_ptr && buf->memory != VK_NULL_HANDLE) {
		vkUnmapMemory (vk->device, buf->memory);
	}
	destroy_buffer (vk, buf->buffer, buf->memory);
	free (buf);
}

void *
sehle_vk_buffer_map (SehleVkBuffer *buf)
{
	if (buf->usage == SEHLE_BUFFER_STATIC) {
		if (buf->staging_active) return buf->staging_ptr;
		/* Create + map a transient staging buffer. */
		if (allocate_buffer (buf->vk, buf->size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
				VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
				VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
				&buf->staging_buffer, &buf->staging_memory, &buf->staging_coherent) != VK_SUCCESS) {
			return NULL;
		}
		if (vkMapMemory (buf->vk->device, buf->staging_memory, 0, buf->size, 0, &buf->staging_ptr) != VK_SUCCESS) {
			fprintf (stderr, "SehleVulkan: vkMapMemory (staging) failed\n");
			destroy_buffer (buf->vk, buf->staging_buffer, buf->staging_memory);
			buf->staging_buffer = VK_NULL_HANDLE;
			return NULL;
		}
		buf->staging_active = 1;
		return buf->staging_ptr;
	}
	return buf->mapped_ptr;
}

void
sehle_vk_buffer_unmap (SehleVkBuffer *buf)
{
	if (buf->usage == SEHLE_BUFFER_STATIC) {
		if (!buf->staging_active) return;
		flush_if_needed (buf->vk, buf->staging_memory, buf->staging_coherent, buf->size);
		vkUnmapMemory (buf->vk->device, buf->staging_memory);
		copy_buffer (buf->vk, buf->staging_buffer, buf->buffer, buf->size);
		destroy_buffer (buf->vk, buf->staging_buffer, buf->staging_memory);
		buf->staging_buffer = VK_NULL_HANDLE;
		buf->staging_memory = VK_NULL_HANDLE;
		buf->staging_ptr = NULL;
		buf->staging_active = 0;
	} else {
		flush_if_needed (buf->vk, buf->memory, buf->coherent, buf->size);
	}
}

void
sehle_vk_buffer_upload (SehleVkBuffer *buf, const void *data, VkDeviceSize size)
{
	if (buf->usage == SEHLE_BUFFER_STATIC) {
		/* Transient staging upload. */
		VkBuffer staging;
		VkDeviceMemory staging_mem;
		unsigned int staging_coherent;
		if (allocate_buffer (buf->vk, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
				VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
				VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
				&staging, &staging_mem, &staging_coherent) != VK_SUCCESS) {
			return;
		}
		void *ptr;
		if (vkMapMemory (buf->vk->device, staging_mem, 0, size, 0, &ptr) == VK_SUCCESS) {
			memcpy (ptr, data, size);
			flush_if_needed (buf->vk, staging_mem, staging_coherent, size);
			vkUnmapMemory (buf->vk->device, staging_mem);
		}
		copy_buffer (buf->vk, staging, buf->buffer, size);
		destroy_buffer (buf->vk, staging, staging_mem);
	} else {
		memcpy (buf->mapped_ptr, data, size);
		flush_if_needed (buf->vk, buf->memory, buf->coherent, size);
	}
}

VkBuffer
sehle_vk_buffer_handle (SehleVkBuffer *buf)
{
	return buf->buffer;
}

VkDeviceSize
sehle_vk_buffer_size (SehleVkBuffer *buf)
{
	return buf->size;
}
#if 0
void sehle_vk_buffer_debug_count(void) {}
#endif
