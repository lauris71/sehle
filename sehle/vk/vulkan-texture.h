#ifndef __SEHLE_VULKAN_TEXTURE_H__
#define __SEHLE_VULKAN_TEXTURE_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

/*
 * Vulkan texture backend (2D only for now).
 *
 * Owns VkImage / VkDeviceMemory / VkImageView / VkSampler for a single mip
 * chain. Uploads are one-shot (staging buffer + vkCmdCopyBufferToImage) and
 * mipmaps are auto-generated with vkCmdBlitImage, since Vulkan has no
 * glGenerateMipmap equivalent.
 */

#include <sehle/vk/vulkan-internal.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SehleVkTexture SehleVkTexture;

/*
 * Map a SehleTexture (format, channel type, color space) triplet to a VkFormat.
 * Returns 1 and stores the format in *out on success, 0 if the combination is
 * not supported by Vulkan/MoltenVK (e.g. 3-channel RGB is remapped to RGBA, but
 * compressed BC formats may be unsupported). the caller must verify
 * sehle_vk_engine_format_supported() before using it.
 */
unsigned int sehle_vk_texture_format (unsigned int format, unsigned int chtype, unsigned int color_space, VkFormat *out);

/* Create a 2D texture storage. `usage` must include the bits
 * VK_IMAGE_USAGE_SAMPLED_BIT | TRANSFER_SRC | TRANSFER_DST; `depth` selects the
 * depth(-stencil) aspect for the image view and layout barriers. */
SehleVkTexture *sehle_vk_texture_new_2d (SehleVkEngine *vk, const uint8_t *name, uint32_t width, uint32_t height,
	uint32_t mip_levels, VkFormat format, VkImageUsageFlags usage, unsigned int depth);
void sehle_vk_texture_delete (SehleVkTexture *tex);

/*
 * (Re)create the sampler. min/mag_filter are SEHLE_TEXTURE_FILTER_*, clamp is a
 * boolean (wrap vs clamp-to-edge). Dedupes on unchanged parameters.
 */
void sehle_vk_texture_set_sampler (SehleVkTexture *tex, unsigned int min_filter, unsigned int mag_filter, unsigned int clamp);

/*
 * Upload `n_levels` mip levels and, if `gen_mipmaps` is set, blit-generate the
 * remaining levels. `src_channels` (1..4) and `src_elem_size` (bytes) describe
 * the source layout; a 3-channel RGB source is expanded to 4 channels (alpha=1)
 * because MoltenVK has no 3-channel format. `row_strides` may be 0 to indicate
 * tightly packed rows (width * channels * elem_size bytes).
 */
void sehle_vk_texture_upload (SehleVkTexture *tex,
	unsigned int src_channels, unsigned int src_elem_size, unsigned int src_ch_type,
	const unsigned char *const *level_data,
	const unsigned int *level_widths, const unsigned int *level_heights,
	const unsigned int *level_row_strides,
	unsigned int n_levels, unsigned int gen_mipmaps);

VkImage sehle_vk_texture_image (SehleVkTexture *tex);
VkImageView sehle_vk_texture_view (SehleVkTexture *tex);
/* Level-0-only view for render-target/framebuffer attachments (framebuffers
 * require a single mip level). */
VkImageView sehle_vk_texture_view_mip0 (SehleVkTexture *tex);
VkSampler sehle_vk_texture_sampler (SehleVkTexture *tex);
VkFormat sehle_vk_texture_get_format (SehleVkTexture *tex);
/* Non-zero if the image uses the depth(-stencil) aspect (sampled during the
 * deferred-light pass in the read-only depth layout). */
unsigned int sehle_vk_texture_is_depth (SehleVkTexture *tex);

/*
 * Immediately transition a freshly-created (UNDEFINED) color image to
 * SHADER_READ_ONLY (one-shot command buffer + submit + wait). Used for color
 * render targets so their "resting" layout matches the sampled layout declared
 * by later render passes, avoiding a MoltenVK validation-layer layout-tracking
 * gap on re-rendered sampled attachments.
 */
void sehle_vk_texture_init_as_shader_read (SehleVkTexture *tex);

#ifdef __cplusplus
};
#endif

#endif