//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sehle/vk/vulkan-swapchain.h>
#include <sehle/vk/vulkan-post-process.h>

static VkSurfaceFormatKHR
choose_surface_format (SehleVkEngine *vk, VkSurfaceKHR surface)
{
	uint32_t count = 0;
	vkGetPhysicalDeviceSurfaceFormatsKHR (vk->physical_device, surface, &count, NULL);
	if (count) {
		VkSurfaceFormatKHR *formats = (VkSurfaceFormatKHR *) malloc (count * sizeof (VkSurfaceFormatKHR));
		vkGetPhysicalDeviceSurfaceFormatsKHR (vk->physical_device, surface, &count, formats);

		VkSurfaceFormatKHR chosen = formats[0];
		/* Prefer B8G8R8A8/SRGB (MoltenVK's native surface): the sRGB format
		 * performs the linear->sRGB encode on the final color write, matching
		 * GL's GL_FRAMEBUFFER_SRGB when presenting. A UNORM swapchain would
		 * store linear values verbatim and render noticeably darker. */
		for (uint32_t i = 0; i < count; i++) {
			if (formats[i].format == VK_FORMAT_B8G8R8A8_SRGB &&
				formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
				chosen = formats[i];
				break;
			}
		}
		free (formats);
		return chosen;
	}

	VkSurfaceFormatKHR fallback;
	fallback.format = VK_FORMAT_B8G8R8A8_SRGB;
	fallback.colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
	return fallback;
}

static VkPresentModeKHR
choose_present_mode (SehleVkEngine *vk, VkSurfaceKHR surface)
{
	uint32_t count = 0;
	vkGetPhysicalDeviceSurfacePresentModesKHR (vk->physical_device, surface, &count, NULL);
	if (!count) return VK_PRESENT_MODE_FIFO_KHR;
	VkPresentModeKHR *modes = (VkPresentModeKHR *) malloc (count * sizeof (VkPresentModeKHR));
	vkGetPhysicalDeviceSurfacePresentModesKHR (vk->physical_device, surface, &count, modes);

	VkPresentModeKHR chosen = VK_PRESENT_MODE_FIFO_KHR;
	for (uint32_t i = 0; i < count; i++) {
		if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR) { chosen = modes[i]; break; }
	}
	free (modes);
	return chosen;
}

unsigned int
sehle_vk_swapchain_query_surface (SehleVkEngine *vk, VkSurfaceKHR surface,
	VkFormat *format, VkColorSpaceKHR *color_space, VkPresentModeKHR *present_mode, VkExtent2D *extent)
{
	VkSurfaceCapabilitiesKHR caps;
	if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR (vk->physical_device, surface, &caps) != VK_SUCCESS) {
		return 0;
	}

	VkSurfaceFormatKHR sf = choose_surface_format (vk, surface);
	*format = sf.format;
	*color_space = sf.colorSpace;
	*present_mode = choose_present_mode (vk, surface);

	if (caps.currentExtent.width != UINT32_MAX) {
		*extent = caps.currentExtent;
	} else {
		VkExtent2D e;
		e.width = caps.minImageExtent.width;
		e.height = caps.minImageExtent.height;
		/* Window-provided extent is clamped by the parent via update_surface;
		 * here we only have the surface capabilities. */
		*extent = e;
	}
	return 1;
}

static void
destroy_swapchain_storage (SehleVkSwapchain *sc)
{
	VkDevice device = sc->vk->device;
	for (uint32_t i = 0; i < sc->n_images; i++) {
		if (sc->framebuffers[i] != VK_NULL_HANDLE) vkDestroyFramebuffer (device, sc->framebuffers[i], NULL);
		if (sc->views[i] != VK_NULL_HANDLE) vkDestroyImageView (device, sc->views[i], NULL);
	}
	free (sc->framebuffers);
	free (sc->views);
	free (sc->images);
	sc->framebuffers = NULL;
	sc->views = NULL;
	sc->images = NULL;
	sc->n_images = 0;
}

SehleVkSwapchain *
sehle_vk_swapchain_new (SehleVkEngine *vk, VkSurfaceKHR surface,
	VkFormat format, VkColorSpaceKHR color_space, VkPresentModeKHR present_mode,
	VkExtent2D extent, SehleVkRenderPass *rp)
{
	SehleVkSwapchain *sc = (SehleVkSwapchain *) calloc (1, sizeof (SehleVkSwapchain));
	if (!sc) return NULL;
	sc->vk = vk;
	sc->surface = surface;
	sc->render_pass = rp;
	sc->format = format;
	sc->color_space = color_space;
	sc->present_mode = present_mode;
	sc->extent = extent;

	VkSurfaceCapabilitiesKHR caps;
	vkGetPhysicalDeviceSurfaceCapabilitiesKHR (vk->physical_device, surface, &caps);
	uint32_t image_count = caps.minImageCount + 1;
	if (caps.maxImageCount > 0 && image_count > caps.maxImageCount) image_count = caps.maxImageCount;

	VkSwapchainCreateInfoKHR info;
	memset (&info, 0, sizeof (info));
	info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
	info.surface = surface;
	info.minImageCount = image_count;
	info.imageFormat = format;
	info.imageColorSpace = color_space;
	info.imageExtent = extent;
	info.imageArrayLayers = 1;
	info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	/* Phase 1: combined graphics/present family (MoltenVK). */
	info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	info.queueFamilyIndexCount = 0;
	info.pQueueFamilyIndices = NULL;
	info.preTransform = caps.currentTransform;
	info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	info.presentMode = present_mode;
	info.clipped = VK_TRUE;
	info.oldSwapchain = VK_NULL_HANDLE;

	VkResult result = vkCreateSwapchainKHR (vk->device, &info, NULL, &sc->handle);
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateSwapchainKHR failed: %d\n", (int) result);
		free (sc);
		return NULL;
	}

	vkGetSwapchainImagesKHR (vk->device, sc->handle, &sc->n_images, NULL);
	sc->images = (VkImage *) calloc (sc->n_images, sizeof (VkImage));
	sc->views = (VkImageView *) calloc (sc->n_images, sizeof (VkImageView));
	sc->framebuffers = (VkFramebuffer *) calloc (sc->n_images, sizeof (VkFramebuffer));
	vkGetSwapchainImagesKHR (vk->device, sc->handle, &sc->n_images, sc->images);

	for (uint32_t i = 0; i < sc->n_images; i++) {
		VkImageViewCreateInfo view;
		memset (&view, 0, sizeof (view));
		view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		view.image = sc->images[i];
		view.viewType = VK_IMAGE_VIEW_TYPE_2D;
		view.format = format;
		view.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
		view.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
		view.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
		view.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
		view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		view.subresourceRange.baseMipLevel = 0;
		view.subresourceRange.levelCount = 1;
		view.subresourceRange.baseArrayLayer = 0;
		view.subresourceRange.layerCount = 1;

		if (vkCreateImageView (vk->device, &view, NULL, &sc->views[i]) != VK_SUCCESS) {
			fprintf (stderr, "SehleVulkan: vkCreateImageView failed\n");
			goto error;
		}

		VkFramebufferCreateInfo fb;
		memset (&fb, 0, sizeof (fb));
		fb.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		fb.renderPass = rp->handle;
		fb.attachmentCount = 1;
		fb.pAttachments = &sc->views[i];
		fb.width = extent.width;
		fb.height = extent.height;
		fb.layers = 1;

		if (vkCreateFramebuffer (vk->device, &fb, NULL, &sc->framebuffers[i]) != VK_SUCCESS) {
			fprintf (stderr, "SehleVulkan: vkCreateFramebuffer failed\n");
			goto error;
		}
	}

	/* Synchronization primitives: single acquire semaphore, per-image present
	 * semaphores, and one in-flight fence. */
	sc->render_finished = (VkSemaphore *) calloc (sc->n_images, sizeof (VkSemaphore));

	VkSemaphoreCreateInfo sem;
	memset (&sem, 0, sizeof (sem));
	sem.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
	vkCreateSemaphore (vk->device, &sem, NULL, &sc->image_available);
	for (uint32_t i = 0; i < sc->n_images; i++) {
		vkCreateSemaphore (vk->device, &sem, NULL, &sc->render_finished[i]);
	}

	VkFenceCreateInfo fence;
	memset (&fence, 0, sizeof (fence));
	fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
	vkCreateFence (vk->device, &fence, NULL, &sc->in_flight);

	return sc;

error:
	destroy_swapchain_storage (sc);
	vkDestroySwapchainKHR (vk->device, sc->handle, NULL);
	sc->handle = VK_NULL_HANDLE;
	free (sc);
	return NULL;
}

void
sehle_vk_swapchain_delete (SehleVkSwapchain *sc)
{
	if (!sc) return;
	VkDevice device = sc->vk->device;

	if (sc->in_flight != VK_NULL_HANDLE) vkDestroyFence (device, sc->in_flight, NULL);
	for (uint32_t i = 0; i < sc->n_images; i++) {
		if (sc->render_finished[i] != VK_NULL_HANDLE) vkDestroySemaphore (device, sc->render_finished[i], NULL);
	}
	free (sc->render_finished);
	sc->render_finished = NULL;
	if (sc->image_available != VK_NULL_HANDLE) vkDestroySemaphore (device, sc->image_available, NULL);

	destroy_swapchain_storage (sc);
	if (sc->handle != VK_NULL_HANDLE) {
		vkDestroySwapchainKHR (device, sc->handle, NULL);
	}
	free (sc);
}

unsigned int
sehle_vk_swapchain_acquire (SehleVkSwapchain *sc, uint32_t *image_index)
{
	VkDevice device = sc->vk->device;

	vkWaitForFences (device, 1, &sc->in_flight, VK_TRUE, UINT64_MAX);
	vkResetFences (device, 1, &sc->in_flight);

	VkResult result = vkAcquireNextImageKHR (device, sc->handle, UINT64_MAX, sc->image_available, VK_NULL_HANDLE, image_index);
	if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) return 0;
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkAcquireNextImageKHR failed: %d\n", (int) result);
		return 0;
	}
	return 1;
}

unsigned int
sehle_vk_swapchain_submit_and_present (SehleVkSwapchain *sc, VkCommandBuffer cmd, uint32_t image_index)
{
	VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	VkSubmitInfo submit;
	memset (&submit, 0, sizeof (submit));
	submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submit.waitSemaphoreCount = 1;
	submit.pWaitSemaphores = &sc->image_available;
	submit.pWaitDstStageMask = &wait_stage;
	submit.commandBufferCount = 1;
	submit.pCommandBuffers = &cmd;
	submit.signalSemaphoreCount = 1;
	submit.pSignalSemaphores = &sc->render_finished[image_index];

	if (vkQueueSubmit (sc->vk->graphics_queue, 1, &submit, sc->in_flight) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkQueueSubmit failed\n");
		return 0;
	}

	VkPresentInfoKHR present;
	memset (&present, 0, sizeof (present));
	present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	present.waitSemaphoreCount = 1;
	present.pWaitSemaphores = &sc->render_finished[image_index];
	present.swapchainCount = 1;
	present.pSwapchains = &sc->handle;
	present.pImageIndices = &image_index;

	VkResult result = vkQueuePresentKHR (sc->vk->present_queue, &present);
	if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) return 0;
	return 1;
}

unsigned int
sehle_vk_swapchain_present_texture (SehleVkSwapchain *sc, SehleVkPostProcess *pp,
	VkImageView view, VkSampler sampler, unsigned int depth_mode)
{
	uint32_t image_index;
	if (!sehle_vk_swapchain_acquire (sc, &image_index)) return 0;
	if (!sehle_vk_post_process_ensure_pipeline (pp, sc->render_pass->handle, depth_mode)) return 0;
	sehle_vk_post_process_bind_texture (pp, view, sampler, depth_mode);

	/* Use a command buffer distinct from the offscreen-frame recorder (which
	 * occupies command_buffers[0]); present is a separate submission. */
	VkCommandBuffer cmd = sc->vk->command_buffers[1];
	VkCommandBufferBeginInfo begin;
	memset (&begin, 0, sizeof (begin));
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkResetCommandBuffer (cmd, 0);
	vkBeginCommandBuffer (cmd, &begin);

	VkClearValue clear;
	memset (&clear, 0, sizeof (clear));
	clear.color.float32[0] = 0.2f;
	clear.color.float32[1] = 0.0f;
	clear.color.float32[2] = 0.6f;
	clear.color.float32[3] = 1.0f;

	VkRenderPassBeginInfo rpbegin;
	memset (&rpbegin, 0, sizeof (rpbegin));
	rpbegin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	rpbegin.renderPass = sc->render_pass->handle;
	rpbegin.framebuffer = sc->framebuffers[image_index];
	rpbegin.renderArea.offset.x = 0;
	rpbegin.renderArea.offset.y = 0;
	rpbegin.renderArea.extent = sc->extent;
	rpbegin.clearValueCount = 1;
	rpbegin.pClearValues = &clear;

	vkCmdBeginRenderPass (cmd, &rpbegin, VK_SUBPASS_CONTENTS_INLINE);
	sehle_vk_post_process_record (pp, cmd, sc->extent);
	vkCmdEndRenderPass (cmd);
	vkEndCommandBuffer (cmd);

	return sehle_vk_swapchain_submit_and_present (sc, cmd, image_index);
}