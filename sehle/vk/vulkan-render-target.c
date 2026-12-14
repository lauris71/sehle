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

	/* Cached keys for change detection. */
	VkFormat color_format;
	VkFormat depth_format;
	VkImageView color_view;
	VkImageView depth_view;
};

SehleVkRenderTarget *
sehle_vk_render_target_new (SehleVkEngine *vk)
{
	SehleVkRenderTarget *rt = (SehleVkRenderTarget *) calloc (1, sizeof (SehleVkRenderTarget));
	if (!rt) return NULL;
	rt->vk = vk;
	rt->render_pass = VK_NULL_HANDLE;
	rt->framebuffer = VK_NULL_HANDLE;
	rt->color_format = VK_FORMAT_UNDEFINED;
	rt->depth_format = VK_FORMAT_UNDEFINED;
	rt->color_view = VK_NULL_HANDLE;
	rt->depth_view = VK_NULL_HANDLE;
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
	VkAttachmentDescription attachments[2];
	VkAttachmentReference color_ref;
	VkAttachmentReference depth_ref;
	uint32_t n_attachments = 0;
	uint32_t color_index = VK_ATTACHMENT_UNUSED;
	uint32_t depth_index = VK_ATTACHMENT_UNUSED;

	if (rt->color_format != VK_FORMAT_UNDEFINED) {
		color_index = n_attachments;
		VkAttachmentDescription *a = &attachments[n_attachments++];
		memset (a, 0, sizeof (*a));
		a->format = rt->color_format;
		a->samples = VK_SAMPLE_COUNT_1_BIT;
		a->loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		a->storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		a->stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		a->stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		a->initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		a->finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	}

	if (rt->depth_format != VK_FORMAT_UNDEFINED) {
		depth_index = n_attachments;
		VkAttachmentDescription *a = &attachments[n_attachments++];
		memset (a, 0, sizeof (*a));
		a->format = rt->depth_format;
		a->samples = VK_SAMPLE_COUNT_1_BIT;
		a->loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		a->storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		a->stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		a->stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
		a->initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		/* The depth attachment is not sampled later in the single-subpass path,
		 * so it ends in the attachment layout (no SAMPLED usage required). */
		a->finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	}

	if (!n_attachments) return 0;

	if (color_index != VK_ATTACHMENT_UNUSED) {
		color_ref.attachment = color_index;
		color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	}
	if (depth_index != VK_ATTACHMENT_UNUSED) {
		depth_ref.attachment = depth_index;
		depth_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	}

	VkSubpassDescription subpass;
	memset (&subpass, 0, sizeof (subpass));
	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = (color_index != VK_ATTACHMENT_UNUSED) ? 1 : 0;
	subpass.pColorAttachments = (color_index != VK_ATTACHMENT_UNUSED) ? &color_ref : NULL;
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
	VkImageView views[2];
	uint32_t n_views = 0;
	if (rt->color_view != VK_NULL_HANDLE) views[n_views++] = rt->color_view;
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
	VkFormat color_format, VkImageView color_view,
	VkFormat depth_format, VkImageView depth_view)
{
	int format_changed = (rt->color_format != color_format) || (rt->depth_format != depth_format);
	int size_changed = (rt->width != width) || (rt->height != height);
	int views_changed = (rt->color_view != color_view) || (rt->depth_view != depth_view);

	/* A render pass rebuild also invalidates the framebuffer. */
	if (rt->render_pass == VK_NULL_HANDLE || format_changed) {
		destroy_framebuffer (rt);
		destroy_render_pass (rt);
		rt->color_format = color_format;
		rt->depth_format = depth_format;
		rt->color_view = color_view;
		rt->depth_view = depth_view;
		rt->width = width;
		rt->height = height;
		if (!create_render_pass (rt)) return;
	}

	if (rt->framebuffer == VK_NULL_HANDLE || size_changed || views_changed) {
		destroy_framebuffer (rt);
		rt->color_view = color_view;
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