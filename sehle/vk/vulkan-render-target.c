//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sehle/vk/vulkan-render-target.h>

struct _SehleVkRenderTarget {
	SehleVkEngine *vk;

	VkRenderPass render_pass;
	VkFramebuffer framebuffer;

	unsigned int width;
	unsigned int height;

	/* Current attachment set (the render pass is keyed on format + depth ops;
	 * the framebuffer is additionally keyed on extent + views). */
	unsigned int n_colors;
	VkFormat color_formats[SEHLE_VK_MAX_COLOR_ATTACHMENTS];
	VkImageView color_views[SEHLE_VK_MAX_COLOR_ATTACHMENTS];
	VkAttachmentLoadOp color_load_op;
	VkFormat depth_format;
	VkImageView depth_view;
	VkAttachmentLoadOp depth_load_op;
	VkAttachmentStoreOp depth_store_op;
	unsigned int read_only_depth;
	unsigned int depth_sample;
};

SehleVkRenderTarget *
sehle_vk_render_target_new (SehleVkEngine *vk)
{
	SehleVkRenderTarget *rt = (SehleVkRenderTarget *) calloc (1, sizeof (SehleVkRenderTarget));
	if (!rt) return NULL;
	rt->vk = vk;
	rt->render_pass = VK_NULL_HANDLE;
	rt->framebuffer = VK_NULL_HANDLE;
	rt->depth_format = VK_FORMAT_UNDEFINED;
	rt->depth_view = VK_NULL_HANDLE;
	rt->color_load_op = VK_ATTACHMENT_LOAD_OP_CLEAR;
	rt->depth_load_op = VK_ATTACHMENT_LOAD_OP_CLEAR;
	rt->depth_store_op = VK_ATTACHMENT_STORE_OP_STORE;
	return rt;
}

void
sehle_vk_render_target_delete (SehleVkRenderTarget *rt)
{
	if (!rt) return;
	SehleVkEngine *vk = rt->vk;
	if (rt->framebuffer != VK_NULL_HANDLE) vkDestroyFramebuffer (vk->device, rt->framebuffer, NULL);
	if (rt->render_pass != VK_NULL_HANDLE) vkDestroyRenderPass (vk->device, rt->render_pass, NULL);
	free (rt);
}

static void
destroy_render_pass (SehleVkRenderTarget *rt)
{
	if (rt->render_pass != VK_NULL_HANDLE) {
		vkDestroyRenderPass (rt->vk->device, rt->render_pass, NULL);
		rt->render_pass = VK_NULL_HANDLE;
	}
}

static void
destroy_framebuffer (SehleVkRenderTarget *rt)
{
	if (rt->framebuffer != VK_NULL_HANDLE) {
		vkDestroyFramebuffer (rt->vk->device, rt->framebuffer, NULL);
		rt->framebuffer = VK_NULL_HANDLE;
	}
}

static int
create_render_pass (SehleVkRenderTarget *rt)
{
	VkAttachmentDescription attachments[SEHLE_VK_MAX_COLOR_ATTACHMENTS + 1];
	VkAttachmentReference color_refs[SEHLE_VK_MAX_COLOR_ATTACHMENTS];
	VkAttachmentReference depth_ref;
	uint32_t n_attachments = 0;

	memset (attachments, 0, sizeof (attachments));
	memset (color_refs, 0, sizeof (color_refs));

	for (unsigned int i = 0; i < rt->n_colors; i++) {
		color_refs[i].attachment = n_attachments;
		color_refs[i].layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

		VkAttachmentDescription *a = &attachments[n_attachments++];
		a->format = rt->color_formats[i];
		a->samples = VK_SAMPLE_COUNT_1_BIT;
		a->loadOp = rt->color_load_op;
		a->storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		a->stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		a->stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		/* The color attachment is always sampled by a later pass (deferred light,
		 * reflection, or present), and it is created in SHADER_READ_ONLY_OPTIMAL
		 * (texture_2d_build_vk), so both CLEAR and LOAD enter it in that layout:
		 * CLEAR discards the previous contents, LOAD preserves them. Declaring
		 * SHADER_READ_ONLY explicitly (rather than UNDEFINED) keeps the layout
		 * tracked consistently when the same render pass re-runs each frame. */
		a->initialLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		/* Sampled by a later pass (deferred GBuffer) or by the post-process. */
		a->finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	}

	uint32_t depth_index = VK_ATTACHMENT_UNUSED;
	if (rt->depth_format != VK_FORMAT_UNDEFINED && rt->depth_view != VK_NULL_HANDLE) {
		depth_index = n_attachments;
		VkAttachmentDescription *a = &attachments[n_attachments++];
		a->format = rt->depth_format;
		a->samples = VK_SAMPLE_COUNT_1_BIT;
		a->loadOp = rt->depth_load_op;
		a->storeOp = rt->depth_store_op;
		a->stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		a->stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		/* Read-only depth: the image is simultaneously a (write-disabled)
		 * depth-test attachment and a sampled shader resource. Its producer
		 * (a depth-write pass with depth_sample, or a prior read-only pass)
		 * always leaves it in the read-only layout, so a LOAD enters it in
		 * that same layout (no transition needed). */
		a->initialLayout = (rt->depth_load_op == VK_ATTACHMENT_LOAD_OP_LOAD)
			? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
			: VK_IMAGE_LAYOUT_UNDEFINED;
		/* Final layout is read-only whenever the depth is later sampled either
		 * as a write-disabled attachment (read_only_depth) or purely as a
		 * shadow-map texture (depth_sample). */
		a->finalLayout = (rt->read_only_depth || rt->depth_sample)
			? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
			: VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	}

	if (!n_attachments) return 0;

	if (depth_index != VK_ATTACHMENT_UNUSED) {
		depth_ref.attachment = depth_index;
		/* The subpass reference is read-only only when depth is *tested but not
		 * written* (read_only_depth); a depth_sample pass still writes, so it
		 * uses the ordinary attachment layout during the subpass even though
		 * its final layout will be read-only. */
		depth_ref.layout = rt->read_only_depth
			? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
			: VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	}

	VkSubpassDescription subpass;
	memset (&subpass, 0, sizeof (subpass));
	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = rt->n_colors;
	subpass.pColorAttachments = rt->n_colors ? color_refs : NULL;
	subpass.pDepthStencilAttachment = (depth_index != VK_ATTACHMENT_UNUSED) ? &depth_ref : NULL;

	/* Two dependencies: (1) external -> subpass 0 transitions the attachments to
	 * their usage layout and makes the loads/clears visible; (2) subpass 0 ->
	 * external transitions the (sampled) color attachment to SHADER_READ_ONLY
	 * and makes the writes visible to the next submission's fragment stage. */
	VkSubpassDependency dependencies[2];
	memset (dependencies, 0, sizeof (dependencies));

	dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
	dependencies[0].dstSubpass = 0;
	dependencies[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
	dependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
	dependencies[0].srcAccessMask = 0;
	dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

	dependencies[1].srcSubpass = 0;
	dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
	dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
	dependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
	dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	dependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

	VkRenderPassCreateInfo info;
	memset (&info, 0, sizeof (info));
	info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	info.attachmentCount = n_attachments;
	info.pAttachments = attachments;
	info.subpassCount = 1;
	info.pSubpasses = &subpass;
	info.dependencyCount = 2;
	info.pDependencies = dependencies;

	VkResult result = vkCreateRenderPass (rt->vk->device, &info, NULL, &rt->render_pass);
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateRenderPass (offscreen) failed: %d\n", (int) result);
		return 0;
	}
	return 1;
}

static int
create_framebuffer (SehleVkRenderTarget *rt)
{
	VkImageView views[SEHLE_VK_MAX_COLOR_ATTACHMENTS + 1];
	uint32_t n_views = 0;
	for (unsigned int i = 0; i < rt->n_colors; i++) views[n_views++] = rt->color_views[i];
	if (rt->depth_view != VK_NULL_HANDLE) views[n_views++] = rt->depth_view;

	VkFramebufferCreateInfo info;
	memset (&info, 0, sizeof (info));
	info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
	info.renderPass = rt->render_pass;
	info.attachmentCount = n_views;
	info.pAttachments = views;
	info.width = rt->width;
	info.height = rt->height;
	info.layers = 1;

	VkResult result = vkCreateFramebuffer (rt->vk->device, &info, NULL, &rt->framebuffer);
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateFramebuffer (offscreen) failed: %d\n", (int) result);
		return 0;
	}
	return 1;
}

void
sehle_vk_render_target_configure (SehleVkRenderTarget *rt,
	unsigned int width, unsigned int height,
	unsigned int n_colors,
	const VkFormat *color_formats, const VkImageView *color_views,
	VkAttachmentLoadOp color_load_op,
	VkFormat depth_format, VkImageView depth_view,
	VkAttachmentLoadOp depth_load_op, VkAttachmentStoreOp depth_store_op,
	unsigned int read_only_depth, unsigned int depth_sample)
{
	if (!rt) return;

	/* A render pass rebuild also invalidates the framebuffer. */
	int format_changed = (rt->n_colors != n_colors) || (rt->color_load_op != color_load_op)
		|| (rt->depth_format != depth_format)
		|| (rt->depth_load_op != depth_load_op) || (rt->depth_store_op != depth_store_op)
		|| (rt->read_only_depth != read_only_depth) || (rt->depth_sample != depth_sample);
	if (!format_changed) {
		for (unsigned int i = 0; i < n_colors; i++) {
			if (rt->color_formats[i] != color_formats[i]) { format_changed = 1; break; }
		}
	}
	int size_changed = (rt->width != width) || (rt->height != height);
	int views_changed = (rt->depth_view != depth_view);
	if (!views_changed) {
		for (unsigned int i = 0; i < n_colors; i++) {
			if (rt->color_views[i] != color_views[i]) { views_changed = 1; break; }
		}
	}

	if (rt->render_pass == VK_NULL_HANDLE || format_changed) {
		destroy_framebuffer (rt);
		destroy_render_pass (rt);
		rt->n_colors = n_colors;
		for (unsigned int i = 0; i < n_colors; i++) {
			rt->color_formats[i] = color_formats[i];
			rt->color_views[i] = color_views[i];
		}
		rt->color_load_op = color_load_op;
		rt->depth_format = depth_format;
		rt->depth_view = depth_view;
		rt->depth_load_op = depth_load_op;
		rt->depth_store_op = depth_store_op;
		rt->read_only_depth = read_only_depth;
		rt->depth_sample = depth_sample;
		rt->width = width;
		rt->height = height;
		if (!create_render_pass (rt)) return;
	}

	if (rt->framebuffer == VK_NULL_HANDLE || size_changed || views_changed) {
		destroy_framebuffer (rt);
		for (unsigned int i = 0; i < n_colors; i++) rt->color_views[i] = color_views[i];
		rt->depth_view = depth_view;
		rt->width = width;
		rt->height = height;
		create_framebuffer (rt);
	}
}

VkRenderPass
sehle_vk_render_target_pass (SehleVkRenderTarget *rt)
{
	return rt->render_pass;
}

VkFramebuffer
sehle_vk_render_target_framebuffer (SehleVkRenderTarget *rt)
{
	return rt->framebuffer;
}

unsigned int
sehle_vk_render_target_n_colors (SehleVkRenderTarget *rt)
{
	return rt->n_colors;
}

unsigned int
sehle_vk_render_target_has_depth (SehleVkRenderTarget *rt)
{
	return (rt->depth_view != VK_NULL_HANDLE && rt->depth_format != VK_FORMAT_UNDEFINED);
}