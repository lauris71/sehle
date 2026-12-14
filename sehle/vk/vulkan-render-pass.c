//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sehle/vk/vulkan-render-pass.h>

SehleVkRenderPass *
sehle_vk_render_pass_new_present (SehleVkEngine *vk, VkFormat format)
{
	SehleVkRenderPass *rp = (SehleVkRenderPass *) calloc (1, sizeof (SehleVkRenderPass));
	if (!rp) return NULL;
	rp->vk = vk;
	rp->format = format;

	VkAttachmentDescription attachment;
	memset (&attachment, 0, sizeof (attachment));
	attachment.format = format;
	attachment.samples = VK_SAMPLE_COUNT_1_BIT;
	attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
	attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

	VkAttachmentReference color_ref;
	color_ref.attachment = 0;
	color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

	VkSubpassDescription subpass;
	memset (&subpass, 0, sizeof (subpass));
	subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	subpass.colorAttachmentCount = 1;
	subpass.pColorAttachments = &color_ref;

	/* Two dependencies: (1) external -> subpass 0 makes the acquired image
	 * writable; (2) subpass 0 -> external makes the color writes visible to the
	 * present stage (the attachment's finalLayout is PRESENT_SRC). */
	VkSubpassDependency dependencies[2];
	memset (dependencies, 0, sizeof (dependencies));

	dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
	dependencies[0].dstSubpass = 0;
	dependencies[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependencies[0].srcAccessMask = 0;
	dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

	dependencies[1].srcSubpass = 0;
	dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
	dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dependencies[1].dstStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
	dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
	dependencies[1].dstAccessMask = 0;

	VkRenderPassCreateInfo info;
	memset (&info, 0, sizeof (info));
	info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	info.attachmentCount = 1;
	info.pAttachments = &attachment;
	info.subpassCount = 1;
	info.pSubpasses = &subpass;
	info.dependencyCount = 2;
	info.pDependencies = dependencies;

	VkResult result = vkCreateRenderPass (vk->device, &info, NULL, &rp->handle);
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateRenderPass failed: %d\n", (int) result);
		free (rp);
		return NULL;
	}

	return rp;
}

void
sehle_vk_render_pass_delete (SehleVkRenderPass *rp)
{
	if (!rp) return;
	if (rp->handle != VK_NULL_HANDLE && rp->vk && rp->vk->device != VK_NULL_HANDLE) {
		vkDestroyRenderPass (rp->vk->device, rp->handle, NULL);
	}
	free (rp);
}