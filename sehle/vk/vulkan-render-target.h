#ifndef __SEHLE_VULKAN_RENDER_TARGET_H__
#define __SEHLE_VULKAN_RENDER_TARGET_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

/*
 * Vulkan render-target backend.
 *
 * A render target is the pair (VkRenderPass, VkFramebuffer) over a set of
 * attachment image views. Phase 2 covers the single color (+ optional depth)
 * case used by SehleRenderTargetTexture; the N-attachment generalization
 * (GBuffer/deferred) is Phase 6.
 *
 * The render pass is format-keyed and rebuilt only when an attachment format
 * changes; the framebuffer is size/view-keyed and rebuilt when the extent or an
 * image view changes.
 */

#include <sehle/vk/vulkan-internal.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SehleVkRenderTarget SehleVkRenderTarget;

SehleVkRenderTarget *sehle_vk_render_target_new (SehleVkEngine *vk);
void sehle_vk_render_target_delete (SehleVkRenderTarget *rt);

/*
 * Set the current attachment set and (re)create the render pass / framebuffer
 * as needed. Pass VK_FORMAT_UNDEFINED / VK_NULL_HANDLE for an absent color or
 * depth attachment.
 */
void sehle_vk_render_target_configure (SehleVkRenderTarget *rt,
	unsigned int width, unsigned int height,
	VkFormat color_format, VkImageView color_view,
	VkFormat depth_format, VkImageView depth_view);

VkRenderPass sehle_vk_render_target_pass (SehleVkRenderTarget *rt);
VkFramebuffer sehle_vk_render_target_framebuffer (SehleVkRenderTarget *rt);

#ifdef __cplusplus
};
#endif

#endif