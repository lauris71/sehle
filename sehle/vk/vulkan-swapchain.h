#ifndef __SEHLE_VULKAN_SWAPCHAIN_H__
#define __SEHLE_VULKAN_SWAPCHAIN_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

#include <sehle/vk/vulkan-internal.h>
#include <sehle/vk/vulkan-render-pass.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Swap chain owned by the engine alongside the surface and present render
 * pass. Framebuffers are built from the (separately-owned) render pass.
 *
 * Phase 1 only presents a cleared image; the frame-acquire/submit/present
 * loop is factored out when the real RenderContext recorder lands (Phase 4/5).
 * A single in-flight frame (one fence + two semaphores) is sufficient here.
 */
struct _SehleVkSwapchain {
	SehleVkEngine *vk;
	SehleVkRenderPass *render_pass; /* non-owning */

	VkSurfaceKHR surface;
	VkSwapchainKHR handle;

	VkFormat format;
	VkColorSpaceKHR color_space;
	VkPresentModeKHR present_mode;
	VkExtent2D extent;

	uint32_t n_images;
	VkImage *images;
	VkImageView *views;
	VkFramebuffer *framebuffers;

	/* Synchronization. `image_available` (acquire -> submit) is a single
	 * semaphore, safe to reuse because the in_flight fence serializes frames.
	 * `render_finished` (submit -> present) is per-image: the presentation
	 * engine holds it until the image is re-acquired, so it is indexed by the
	 * acquired image to avoid reuse racing a pending present. */
	VkSemaphore image_available;
	VkSemaphore *render_finished;
	VkFence in_flight;
};

/*
 * Query the surface and fill the chosen format/color space/present mode and
 * extent. Returns 0 on failure.
 */
unsigned int sehle_vk_swapchain_query_surface (SehleVkEngine *vk, VkSurfaceKHR surface,
	VkFormat *format, VkColorSpaceKHR *color_space, VkPresentModeKHR *present_mode, VkExtent2D *extent);

/* Create the swap chain, image views and per-image framebuffers using `rp`. */
SehleVkSwapchain *sehle_vk_swapchain_new (SehleVkEngine *vk, VkSurfaceKHR surface,
	VkFormat format, VkColorSpaceKHR color_space, VkPresentModeKHR present_mode,
	VkExtent2D extent, SehleVkRenderPass *rp);

/* Destroy swap chain, framebuffers, views and images (keeps the render pass). */
void sehle_vk_swapchain_delete (SehleVkSwapchain *sc);

/* Acquire the next swap-chain image. Returns 1 on success and stores the index;
 * 0 on out-of-date/suboptimal. Serializes on the in-flight fence. */
unsigned int sehle_vk_swapchain_acquire (SehleVkSwapchain *sc, uint32_t *image_index);

/* Submit an (already-ended) command buffer for the acquired image and present. */
unsigned int sehle_vk_swapchain_submit_and_present (SehleVkSwapchain *sc, VkCommandBuffer cmd, uint32_t image_index);

/*
 * Present the offscreen texture into the swap chain: acquire, record a
 * fullscreen post-process pass sampling `view`/`sampler`, submit and present.
 * depth_mode selects the depth-to-grayscale fragment + read-only depth layout.
 * Returns 1 on success, 0 on out-of-date/suboptimal/failure.
 */
unsigned int sehle_vk_swapchain_present_texture (SehleVkSwapchain *sc, SehleVkPostProcess *pp,
	VkImageView view, VkSampler sampler, unsigned int depth_mode);

#ifdef __cplusplus
};
#endif

#endif