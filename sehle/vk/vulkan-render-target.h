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
 * attachment image views: N color attachments (N == 0 for depth-only) plus an
 * optional depth/stencil attachment.
 *
 * The render pass is keyed by the full attachment set (formats, view count,
 * depth load/store op) and rebuilt only when any of those change; the
 * framebuffer is size/view-keyed and rebuilt when the extent or an image view
 * changes.
 *
 * Color attachments are always loaded with CLEAR and stored (their final
 * layout is SHADER_READ_ONLY_OPTIMAL so the color textures can be sampled by a
 * later pass / the post-process). The depth attachment load/store op is passed
 * in per-attachment-set because deferred lighting needs LOAD to preserve the
 * geometry depth when lighting into a framebuffer that shares the GBuffer
 * depth texture.
 */

#include <sehle/vk/vulkan-internal.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SehleVkRenderTarget SehleVkRenderTarget;

#define SEHLE_VK_MAX_COLOR_ATTACHMENTS 8

SehleVkRenderTarget *sehle_vk_render_target_new (SehleVkEngine *vk);
void sehle_vk_render_target_delete (SehleVkRenderTarget *rt);

/*
 * Set the current attachment set and (re)create the render pass / framebuffer
 * as needed. Pass VK_FORMAT_UNDEFINED / VK_NULL_HANDLE for an absent depth
 * attachment; color_formats/color_views are only consulted for the first
 * n_colors entries.
 *
 * color_load_op: how each color attachment is loaded. CLEAR (the default)
 * discards prior contents; LOAD preserves them so a later pass (e.g. the
 * ambient-occlusion pass) can re-enter the same render pass and modify the
 * already-written GBuffer without clearing it.
 *
 * read_only_depth: the depth attachment reference is placed in
 * VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL for the whole subpass so the
 * same image is simultaneously a (write-disabled) depth-test attachment and a
 * sampled shader resource. Requires the bound pipeline to have
 * depthWriteEnable == VK_FALSE (the deferred light / density passes clear
 * SEHLE_DEPTH_WRITE) and a matching sampled-image descriptor declaring the
 * same read-only depth layout. Used to share the GBuffer/shadow depth without
 * copying.
 *
 * depth_sample: the depth attachment itself is written this pass, but its
 * FINAL layout is VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL so it can be
 * sampled by a later pass (shadow maps). The subpass reference stays
 * DEPTH_STENCIL_ATTACHMENT_OPTIMAL (writing is allowed). Ignored when
 * read_only_depth is also set (read-only wins).
 */
void sehle_vk_render_target_configure (SehleVkRenderTarget *rt,
	unsigned int width, unsigned int height,
	unsigned int n_colors,
	const VkFormat *color_formats, const VkImageView *color_views,
	VkAttachmentLoadOp color_load_op,
	VkFormat depth_format, VkImageView depth_view,
	VkAttachmentLoadOp depth_load_op, VkAttachmentStoreOp depth_store_op,
	unsigned int read_only_depth, unsigned int depth_sample);

VkRenderPass sehle_vk_render_target_pass (SehleVkRenderTarget *rt);
VkFramebuffer sehle_vk_render_target_framebuffer (SehleVkRenderTarget *rt);
unsigned int sehle_vk_render_target_n_colors (SehleVkRenderTarget *rt);
unsigned int sehle_vk_render_target_has_depth (SehleVkRenderTarget *rt);

#ifdef __cplusplus
};
#endif

#endif