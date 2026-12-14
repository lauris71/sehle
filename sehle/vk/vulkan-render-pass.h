#ifndef __SEHLE_VULKAN_RENDER_PASS_H__
#define __SEHLE_VULKAN_RENDER_PASS_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

#include <sehle/vk/vulkan-internal.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Render-pass object separated from the swap chain because framebuffer
 * creation depends on it (and the offscreen passes added in later migration
 * phases reuse the same abstraction).
 *
 * Phase 1 only needs the present pass: a single color attachment cleared and
 * transitioned to VK_IMAGE_LAYOUT_PRESENT_SRC_KHR. Depth/multiple attachments
 * arrive with the offscreen GBuffer pass (Phase 6).
 */
struct _SehleVkRenderPass {
	SehleVkEngine *vk;
	VkRenderPass handle;
	VkFormat format;
};

/* Create a present render pass for a swapchain color attachment. */
SehleVkRenderPass *sehle_vk_render_pass_new_present (SehleVkEngine *vk, VkFormat format);
void sehle_vk_render_pass_delete (SehleVkRenderPass *rp);

#ifdef __cplusplus
};
#endif

#endif