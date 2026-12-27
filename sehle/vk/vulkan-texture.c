//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

#define VERBOSE 1

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sehle/texture.h>

#include <sehle/vk/vulkan-texture.h>

struct _SehleVkTexture {
	SehleVkEngine *vk;

	VkFormat format;
	uint32_t width;
	uint32_t height;
	uint32_t mip_levels;
	unsigned int depth; /* depth(-stencil) aspect */

	VkImage image;
	VkDeviceMemory memory;
	VkImageView view;
	VkImageView view_mip0; /* level 0 only, for render-target/framebuffer attachments */
	VkSampler sampler;

	/* Sampler dedup state. */
	unsigned int min_filter;
	unsigned int mag_filter;
	unsigned int clamp;
};

/* ---------------------------------------------------------------------------
 * Format mapping
 */

unsigned int
sehle_vk_texture_format (unsigned int format, unsigned int chtype, unsigned int color_space, VkFormat *out)
{
	VkFormat f = VK_FORMAT_UNDEFINED;

	switch (format) {
	case SEHLE_TEXTURE_R:
		switch (chtype) {
		case SEHLE_TEXTURE_U8: f = VK_FORMAT_R8_UNORM; break;
		case SEHLE_TEXTURE_I8: f = VK_FORMAT_R8_SNORM; break;
		case SEHLE_TEXTURE_U16: f = VK_FORMAT_R16_UNORM; break;
		case SEHLE_TEXTURE_F16: f = VK_FORMAT_R16_SFLOAT; break;
		case SEHLE_TEXTURE_F32: f = VK_FORMAT_R32_SFLOAT; break;
		}
		break;
	case SEHLE_TEXTURE_RG:
		switch (chtype) {
		case SEHLE_TEXTURE_U8: f = VK_FORMAT_R8G8_UNORM; break;
		case SEHLE_TEXTURE_I8: f = VK_FORMAT_R8G8_SNORM; break;
		case SEHLE_TEXTURE_U16: f = VK_FORMAT_R16G16_UNORM; break;
		case SEHLE_TEXTURE_F16: f = VK_FORMAT_R16G16_SFLOAT; break;
		case SEHLE_TEXTURE_F32: f = VK_FORMAT_R32G32_SFLOAT; break;
		}
		break;
	case SEHLE_TEXTURE_RGB:
	case SEHLE_TEXTURE_RGBA:
		/* 3-channel RGB has no Vulkan equivalent on MoltenVK; expand to RGBA. */
		switch (chtype) {
		case SEHLE_TEXTURE_U8: f = (color_space == SEHLE_TEXTURE_COLOR_SPACE_SRGB) ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM; break;
		case SEHLE_TEXTURE_I8: f = VK_FORMAT_R8G8B8A8_SNORM; break;
		case SEHLE_TEXTURE_U16: f = VK_FORMAT_R16G16B16A16_UNORM; break;
		case SEHLE_TEXTURE_F16: f = VK_FORMAT_R16G16B16A16_SFLOAT; break;
		case SEHLE_TEXTURE_F32: f = VK_FORMAT_R32G32B32A32_SFLOAT; break;
		}
		break;
	case SEHLE_TEXTURE_DEPTH:
		switch (chtype) {
		case SEHLE_TEXTURE_D16: f = VK_FORMAT_D16_UNORM; break;
		case SEHLE_TEXTURE_D24: f = VK_FORMAT_D32_SFLOAT; break;
		case SEHLE_TEXTURE_D32: f = VK_FORMAT_D32_SFLOAT; break;
		}
		break;
	case SEHLE_TEXTURE_DEPTH_STENCIL:
		/* MoltenVK/Metal has no D24 depth format; use the Metal-native
		 * D32_SFLOAT + S8 combination. */
		if (chtype == SEHLE_TEXTURE_D24) f = VK_FORMAT_D32_SFLOAT_S8_UINT;
		break;
	case SEHLE_TEXTURE_RG_COMPRESSED: f = VK_FORMAT_BC5_UNORM_BLOCK; break;
	case SEHLE_TEXTURE_RGB_COMPRESSED: f = VK_FORMAT_BC1_RGB_UNORM_BLOCK; break;
	case SEHLE_TEXTURE_RGBA_COMPRESSED: f = VK_FORMAT_BC3_UNORM_BLOCK; break;
	case SEHLE_TEXTURE_RGBA1_COMPRESSED: f = VK_FORMAT_BC1_RGBA_UNORM_BLOCK; break;
	case SEHLE_TEXTURE_FORMAT_BC1: f = VK_FORMAT_BC1_RGB_UNORM_BLOCK; break;
	case SEHLE_TEXTURE_FORMAT_BC2: f = VK_FORMAT_BC2_UNORM_BLOCK; break;
	case SEHLE_TEXTURE_FORMAT_BC3: f = VK_FORMAT_BC3_UNORM_BLOCK; break;
	}

	if (f == VK_FORMAT_UNDEFINED) return 0;
	*out = f;
	return 1;
}

/* ---------------------------------------------------------------------------
 * Memory helpers
 */

static uint32_t
find_memory_type (SehleVkEngine *vk, uint32_t type_filter, VkMemoryPropertyFlags properties)
{
	VkPhysicalDeviceMemoryProperties props;
	vkGetPhysicalDeviceMemoryProperties (vk->physical_device, &props);
	for (uint32_t i = 0; i < props.memoryTypeCount; i++) {
		if ((type_filter & (1u << i)) && (props.memoryTypes[i].propertyFlags & properties) == properties) {
			return i;
		}
	}
	return UINT32_MAX;
}

/* ---------------------------------------------------------------------------
 * Lifecycle
 */

SehleVkTexture *
sehle_vk_texture_new_2d (SehleVkEngine *vk, const uint8_t *name, uint32_t width, uint32_t height,
	uint32_t mip_levels, VkFormat format, VkImageUsageFlags usage, unsigned int depth)
{
	SehleVkTexture *tex = (SehleVkTexture *) calloc (1, sizeof (SehleVkTexture));
	if (!tex) return NULL;
	tex->vk = vk;
	tex->format = format;
	tex->width = width;
	tex->height = height;
	tex->mip_levels = mip_levels;
	tex->depth = depth;
	tex->image = VK_NULL_HANDLE;
	tex->memory = VK_NULL_HANDLE;
	tex->view = VK_NULL_HANDLE;
	tex->view_mip0 = VK_NULL_HANDLE;
	tex->sampler = VK_NULL_HANDLE;

	VkImageCreateInfo info;
	memset (&info, 0, sizeof (info));
	info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	info.imageType = VK_IMAGE_TYPE_2D;
	info.format = format;
	info.extent.width = width;
	info.extent.height = height;
	info.extent.depth = 1;
	info.mipLevels = mip_levels;
	info.arrayLayers = 1;
	info.samples = VK_SAMPLE_COUNT_1_BIT;
	info.tiling = VK_IMAGE_TILING_OPTIMAL;
	info.usage = usage;
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

	VkResult result = vkCreateImage (vk->device, &info, NULL, &tex->image);
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateImage failed: %d\n", (int) result);
		goto error;
	}
	if (VERBOSE) fprintf(stderr, "SehleVulkan:texture_new_2d:vkImage %s : %p\n", name, tex->image);

	VkMemoryRequirements reqs;
	vkGetImageMemoryRequirements (vk->device, tex->image, &reqs);
	uint32_t idx = find_memory_type (vk, reqs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	if (idx == UINT32_MAX) {
		fprintf (stderr, "SehleVulkan: no device-local memory for texture\n");
		goto error;
	}

	VkMemoryAllocateInfo alloc;
	memset (&alloc, 0, sizeof (alloc));
	alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	alloc.allocationSize = reqs.size;
	alloc.memoryTypeIndex = idx;
	if (vkAllocateMemory (vk->device, &alloc, NULL, &tex->memory) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkAllocateMemory (texture) failed\n");
		goto error;
	}
	vkBindImageMemory (vk->device, tex->image, tex->memory, 0);

	VkImageViewCreateInfo view;
	memset (&view, 0, sizeof (view));
	view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	view.image = tex->image;
	view.viewType = VK_IMAGE_VIEW_TYPE_2D;
	view.format = format;

	VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
	if (depth) {
		aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
		if (format == VK_FORMAT_D24_UNORM_S8_UINT || format == VK_FORMAT_D32_SFLOAT_S8_UINT) {
			aspect |= VK_IMAGE_ASPECT_STENCIL_BIT;
		}
	}
	view.subresourceRange.aspectMask = aspect;
	view.subresourceRange.baseMipLevel = 0;
	view.subresourceRange.levelCount = mip_levels;
	view.subresourceRange.baseArrayLayer = 0;
	view.subresourceRange.layerCount = 1;

	if (vkCreateImageView (vk->device, &view, NULL, &tex->view) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateImageView failed\n");
		goto error;
	}
	if (VERBOSE) fprintf(stderr, "SehleVulkan:texture_new_2d:vkImageView %s : %p\n", name, tex->view);

	return tex;

error:
	sehle_vk_texture_delete (tex);
	return NULL;
}

void
sehle_vk_texture_delete (SehleVkTexture *tex)
{
	if (!tex) return;
	SehleVkEngine *vk = tex->vk;
	if (tex->sampler != VK_NULL_HANDLE) vkDestroySampler (vk->device, tex->sampler, NULL);
	if (tex->view_mip0 != VK_NULL_HANDLE) vkDestroyImageView (vk->device, tex->view_mip0, NULL);
	if (tex->view != VK_NULL_HANDLE) vkDestroyImageView (vk->device, tex->view, NULL);
	if (tex->image != VK_NULL_HANDLE) vkDestroyImage (vk->device, tex->image, NULL);
	if (tex->memory != VK_NULL_HANDLE) vkFreeMemory (vk->device, tex->memory, NULL);
	free (tex);
}

void
sehle_vk_texture_set_sampler (SehleVkTexture *tex, unsigned int min_filter, unsigned int mag_filter, unsigned int clamp)
{
	if (tex->sampler != VK_NULL_HANDLE &&
		tex->min_filter == min_filter && tex->mag_filter == mag_filter && tex->clamp == clamp) {
		return;
	}
	if (tex->sampler != VK_NULL_HANDLE) {
		vkDestroySampler (tex->vk->device, tex->sampler, NULL);
		tex->sampler = VK_NULL_HANDLE;
	}

	VkFilter mag = mag_filter == SEHLE_TEXTURE_FILTER_NEAREST ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
	VkFilter min = VK_FILTER_NEAREST;
	VkSamplerMipmapMode mip_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
	float max_lod = 0.0f;
	if (min_filter == SEHLE_TEXTURE_FILTER_LINEAR) {
		min = VK_FILTER_LINEAR;
		max_lod = 0.0f;
	} else if (min_filter == SEHLE_TEXTURE_FILTER_MIPMAP) {
		min = VK_FILTER_LINEAR;
		mip_mode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
		max_lod = (float) (tex->mip_levels > 1 ? tex->mip_levels - 1 : 0);
	}

	VkSamplerAddressMode address = clamp ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;

	VkSamplerCreateInfo info;
	memset (&info, 0, sizeof (info));
	info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
	info.magFilter = mag;
	info.minFilter = min;
	info.mipmapMode = mip_mode;
	info.addressModeU = address;
	info.addressModeV = address;
	info.addressModeW = address;
	info.mipLodBias = 0.0f;
	info.anisotropyEnable = VK_FALSE;
	info.maxAnisotropy = 1.0f;
	info.compareEnable = VK_FALSE;
	info.minLod = 0.0f;
	info.maxLod = max_lod;
	info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
	info.unnormalizedCoordinates = VK_FALSE;

	if (vkCreateSampler (tex->vk->device, &info, NULL, &tex->sampler) == VK_SUCCESS) {
		tex->min_filter = min_filter;
		tex->mag_filter = mag_filter;
		tex->clamp = clamp;
	} else {
		fprintf (stderr, "SehleVulkan: vkCreateSampler failed\n");
	}
}

/* ---------------------------------------------------------------------------
 * Upload
 */

static void
image_barrier (VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect,
	uint32_t base_mip, uint32_t mip_count,
	VkImageLayout old_layout, VkImageLayout new_layout,
	VkAccessFlags src_access, VkAccessFlags dst_access,
	VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage)
{
	VkImageMemoryBarrier barrier;
	memset (&barrier, 0, sizeof (barrier));
	barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	barrier.srcAccessMask = src_access;
	barrier.dstAccessMask = dst_access;
	barrier.oldLayout = old_layout;
	barrier.newLayout = new_layout;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = image;
	barrier.subresourceRange.aspectMask = aspect;
	barrier.subresourceRange.baseMipLevel = base_mip;
	barrier.subresourceRange.levelCount = mip_count;
	barrier.subresourceRange.baseArrayLayer = 0;
	barrier.subresourceRange.layerCount = 1;

	vkCmdPipelineBarrier (cmd, src_stage, dst_stage, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static VkBuffer
create_staging_buffer (SehleVkEngine *vk, VkDeviceSize size, VkDeviceMemory *memory)
{
	VkBufferCreateInfo binfo;
	memset (&binfo, 0, sizeof (binfo));
	binfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	binfo.size = size;
	binfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
	binfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	VkBuffer buffer;
	if (vkCreateBuffer (vk->device, &binfo, NULL, &buffer) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: staging vkCreateBuffer failed\n");
		return VK_NULL_HANDLE;
	}
	VkMemoryRequirements reqs;
	vkGetBufferMemoryRequirements (vk->device, buffer, &reqs);
	uint32_t idx = find_memory_type (vk, reqs.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
	if (idx == UINT32_MAX) {
		fprintf (stderr, "SehleVulkan: no host-visible memory for staging\n");
		vkDestroyBuffer (vk->device, buffer, NULL);
		return VK_NULL_HANDLE;
	}
	VkMemoryAllocateInfo alloc;
	memset (&alloc, 0, sizeof (alloc));
	alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	alloc.allocationSize = reqs.size;
	alloc.memoryTypeIndex = idx;
	if (vkAllocateMemory (vk->device, &alloc, NULL, memory) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: staging vkAllocateMemory failed\n");
		vkDestroyBuffer (vk->device, buffer, NULL);
		return VK_NULL_HANDLE;
	}
	vkBindBufferMemory (vk->device, buffer, *memory, 0);
	return buffer;
}

static void
fill_alpha_component (unsigned char *dst, unsigned int ch_type)
{
	switch (ch_type) {
	case SEHLE_TEXTURE_U8: dst[0] = 0xFF; break;
	case SEHLE_TEXTURE_I8: dst[0] = 0x7F; break;
	case SEHLE_TEXTURE_U16: dst[0] = 0xFF; dst[1] = 0xFF; break;
	case SEHLE_TEXTURE_F16: { uint16_t h = 0x3C00; memcpy (dst, &h, sizeof (h)); break; }
	case SEHLE_TEXTURE_F32: { float f = 1.0f; memcpy (dst, &f, sizeof (f)); break; }
	default: dst[0] = 0xFF; break;
	}
}

/* Convert one row from src (src_channels components) into dst (target_channels
 * components), expanding a 3-channel RGB row to 4 channels. */
static void
convert_row (unsigned char *dst, const unsigned char *src, unsigned int width,
	unsigned int src_channels, unsigned int target_channels, unsigned int elem_size, unsigned int ch_type)
{
	if (src_channels == target_channels) {
		memcpy (dst, src, (size_t) width * src_channels * elem_size);
		return;
	}
	/* src_channels == 3, target_channels == 4. */
	for (unsigned int x = 0; x < width; x++) {
		memcpy (dst + x * 4 * elem_size, src + x * 3 * elem_size, 3 * elem_size);
		fill_alpha_component (dst + x * 4 * elem_size + 3 * elem_size, ch_type);
	}
}

void
sehle_vk_texture_upload (SehleVkTexture *tex,
	unsigned int src_channels, unsigned int src_elem_size, unsigned int src_ch_type,
	const unsigned char *const *level_data,
	const unsigned int *level_widths, const unsigned int *level_heights,
	const unsigned int *level_row_strides,
	unsigned int n_levels, unsigned int gen_mipmaps)
{
	SehleVkEngine *vk = tex->vk;
	const unsigned int target_channels = (src_channels == 3) ? 4 : src_channels;
	const VkImageAspectFlags aspect = tex->depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;

	/* Allocate a transient command buffer. */
	VkCommandBufferAllocateInfo alloc;
	memset (&alloc, 0, sizeof (alloc));
	alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	alloc.commandPool = vk->command_pool;
	alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	alloc.commandBufferCount = 1;
	VkCommandBuffer cmd;
	if (vkAllocateCommandBuffers (vk->device, &alloc, &cmd) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: cannot allocate texture upload command buffer\n");
		return;
	}

	VkCommandBufferBeginInfo begin;
	memset (&begin, 0, sizeof (begin));
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkBeginCommandBuffer (cmd, &begin);

	/* Bring all levels into TRANSFER_DST for the copies. */
	image_barrier (cmd, tex->image, aspect, 0, tex->mip_levels,
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		0, VK_ACCESS_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);

	/* Staging buffers are kept alive until the command buffer finishes. */
	VkBuffer staging_buffers[16];
	VkDeviceMemory staging_memories[16];
	uint32_t n_staging = 0;

	for (unsigned int i = 0; i < n_levels && n_staging < 16; i++) {
		uint32_t w = level_widths[i];
		uint32_t h = level_heights[i];
		unsigned int row_stride = level_row_strides[i];
		if (!row_stride) row_stride = w * src_channels * src_elem_size;
		VkDeviceSize dst_row = (VkDeviceSize) w * target_channels * src_elem_size;
		VkDeviceSize size = dst_row * h;

		VkBuffer staging = create_staging_buffer (vk, size, &staging_memories[n_staging]);
		if (staging == VK_NULL_HANDLE) continue;
		staging_buffers[n_staging] = staging;
		n_staging++;

		void *mapped;
		vkMapMemory (vk->device, staging_memories[n_staging - 1], 0, size, 0, &mapped);
		unsigned char *dst = (unsigned char *) mapped;
		const unsigned char *src = level_data[i];
		for (uint32_t y = 0; y < h; y++) {
			convert_row (dst + y * dst_row, src + y * row_stride, w,
				src_channels, target_channels, src_elem_size, src_ch_type);
		}
		vkUnmapMemory (vk->device, staging_memories[n_staging - 1]);

		VkBufferImageCopy region;
		memset (&region, 0, sizeof (region));
		region.bufferOffset = 0;
		region.bufferRowLength = 0;
		region.bufferImageHeight = 0;
		region.imageSubresource.aspectMask = aspect;
		region.imageSubresource.mipLevel = i;
		region.imageSubresource.baseArrayLayer = 0;
		region.imageSubresource.layerCount = 1;
		region.imageOffset.x = 0;
		region.imageOffset.y = 0;
		region.imageOffset.z = 0;
		region.imageExtent.width = w;
		region.imageExtent.height = h;
		region.imageExtent.depth = 1;

		vkCmdCopyBufferToImage (cmd, staging, tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
	}

	if (gen_mipmaps && tex->mip_levels > 1) {
		/* Blit-generate the remaining levels. Level 0 (and any explicit levels)
		 * are in TRANSFER_DST; each is moved to TRANSFER_SRC before it becomes
		 * the source of the next blit. */
		uint32_t last_explicit = n_levels > 0 ? n_levels - 1 : 0;
		for (uint32_t level = last_explicit + 1; level < tex->mip_levels; level++) {
			uint32_t src_level = level - 1;
			/* Source level -> TRANSFER_SRC. */
			image_barrier (cmd, tex->image, aspect, src_level, 1,
				VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
				VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
				VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);

			uint32_t sw = tex->width >> src_level;
			uint32_t sh = tex->height >> src_level;
			uint32_t dw = sw > 1 ? sw >> 1 : 1;
			uint32_t dh = sh > 1 ? sh >> 1 : 1;

			VkImageBlit blit;
			memset (&blit, 0, sizeof (blit));
			blit.srcSubresource.aspectMask = aspect;
			blit.srcSubresource.mipLevel = src_level;
			blit.srcSubresource.baseArrayLayer = 0;
			blit.srcSubresource.layerCount = 1;
			blit.srcOffsets[0].x = 0; blit.srcOffsets[0].y = 0; blit.srcOffsets[0].z = 0;
			blit.srcOffsets[1].x = (int32_t) sw; blit.srcOffsets[1].y = (int32_t) sh; blit.srcOffsets[1].z = 1;
			blit.dstSubresource.aspectMask = aspect;
			blit.dstSubresource.mipLevel = level;
			blit.dstSubresource.baseArrayLayer = 0;
			blit.dstSubresource.layerCount = 1;
			blit.dstOffsets[0].x = 0; blit.dstOffsets[0].y = 0; blit.dstOffsets[0].z = 0;
			blit.dstOffsets[1].x = (int32_t) dw; blit.dstOffsets[1].y = (int32_t) dh; blit.dstOffsets[1].z = 1;

			vkCmdBlitImage (cmd, tex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
				tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);

			/* Move the source level back to TRANSFER_DST so the final barrier
			 * below transitions everything uniformly. */
			image_barrier (cmd, tex->image, aspect, src_level, 1,
				VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
				VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
				VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
		}
	}

	/* All levels -> SHADER_READ_ONLY. */
	image_barrier (cmd, tex->image, aspect, 0, tex->mip_levels,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
		VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);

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

	/* Release staging buffers now that the copy has completed. */
	for (uint32_t i = 0; i < n_staging; i++) {
		vkDestroyBuffer (vk->device, staging_buffers[i], NULL);
		vkFreeMemory (vk->device, staging_memories[i], NULL);
	}
}

VkImage
sehle_vk_texture_image (SehleVkTexture *tex)
{
	return tex->image;
}

VkImageView
sehle_vk_texture_view (SehleVkTexture *tex)
{
	return tex->view;
}

VkImageView
sehle_vk_texture_view_mip0 (SehleVkTexture *tex)
{
	/* Lazily create a single-mip view for render-target/framebuffer
	 * attachments (VK_FRAMEBUFFER_CREATE requires levelCount == 1). */
	if (tex->view_mip0 == VK_NULL_HANDLE) {
		VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
		if (tex->depth) {
			aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
			if (tex->format == VK_FORMAT_D24_UNORM_S8_UINT || tex->format == VK_FORMAT_D32_SFLOAT_S8_UINT) {
				aspect |= VK_IMAGE_ASPECT_STENCIL_BIT;
			}
		}
		VkImageViewCreateInfo view;
		memset (&view, 0, sizeof (view));
		view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		view.image = tex->image;
		view.viewType = VK_IMAGE_VIEW_TYPE_2D;
		view.format = tex->format;
		view.subresourceRange.aspectMask = aspect;
		view.subresourceRange.baseMipLevel = 0;
		view.subresourceRange.levelCount = 1;
		view.subresourceRange.baseArrayLayer = 0;
		view.subresourceRange.layerCount = 1;
		if (vkCreateImageView (tex->vk->device, &view, NULL, &tex->view_mip0) != VK_SUCCESS) {
			fprintf (stderr, "SehleVulkan: vkCreateImageView (mip0) failed\n");
			return VK_NULL_HANDLE;
		}
	}
	return tex->view_mip0;
}

VkSampler
sehle_vk_texture_sampler (SehleVkTexture *tex)
{
	return tex->sampler;
}

VkFormat
sehle_vk_texture_get_format (SehleVkTexture *tex)
{
	return tex->format;
}

unsigned int
sehle_vk_texture_is_depth (SehleVkTexture *tex)
{
	return tex->depth;
}

void
sehle_vk_texture_init_as_shader_read (SehleVkTexture *tex)
{
	if (!tex || !tex->vk || tex->image == VK_NULL_HANDLE || tex->depth) return;
	SehleVkEngine *vk = tex->vk;

	VkCommandBufferAllocateInfo alloc;
	memset (&alloc, 0, sizeof (alloc));
	alloc.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	alloc.commandPool = vk->command_pool;
	alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	alloc.commandBufferCount = 1;
	VkCommandBuffer cmd;
	if (vkAllocateCommandBuffers (vk->device, &alloc, &cmd) != VK_SUCCESS) return;

	VkCommandBufferBeginInfo begin;
	memset (&begin, 0, sizeof (begin));
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkBeginCommandBuffer (cmd, &begin);

	image_barrier (cmd, tex->image, VK_IMAGE_ASPECT_COLOR_BIT, 0, tex->mip_levels,
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		0, VK_ACCESS_SHADER_READ_BIT,
		VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);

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
	fprintf(stderr, "SehleVulkan:texture_init_as_shader_read: vkImage %p\n", tex->image);

	vkFreeCommandBuffers (vk->device, vk->command_pool, 1, &cmd);
}