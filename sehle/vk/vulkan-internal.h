#ifndef __SEHLE_VULKAN_INTERNAL_H__
#define __SEHLE_VULKAN_INTERNAL_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

/*
 * Internal-only Vulkan backend.
 *
 * This header is NOT installed and must never be #included from a public
 * header: the public API does not expose Vulkan. The `SehleEngine` struct
 * holds an opaque `SehleVkEngine *` (forward-declared in engine.h behind
 * SEHLE_VULKAN) whose layout only this translation unit knows.
 *
 * The engine owns the device-level infrastructure: instance, physical/logical
 * device, queues, the command pool, the descriptor pool and the per-frame
 * command buffers. Surface/swapchain creation is layered on top later.
 */

#include <vulkan/vulkan.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SehleVkEngine SehleVkEngine;
typedef struct _SehleVkSwapchain SehleVkSwapchain;
typedef struct _SehleVkRenderPass SehleVkRenderPass;
typedef struct _SehleVkPipelineCache SehleVkPipelineCache;
typedef struct _SehleVkPostProcess SehleVkPostProcess;
typedef struct _SehleVkTexture SehleVkTexture;

#ifndef SEHLE_VK_MAX_FRAMES_IN_FLIGHT
#define SEHLE_VK_MAX_FRAMES_IN_FLIGHT 3
#endif

/* Upper bound for the material push-constant range; the actual byte range is
 * clamped to the device maxPushConstantsSize at pipeline-layout creation. */
#ifndef SEHLE_VK_PUSH_CONSTANT_SIZE
#define SEHLE_VK_PUSH_CONSTANT_SIZE 544
#endif

struct _SehleVkEngine {
	VkInstance instance;
	VkPhysicalDevice physical_device;
	VkPhysicalDeviceProperties device_properties;
	VkDevice device;

	/* Queue family indices; -1 when absent. present is assumed == graphics
	 * until a surface exists (single combined queue family on MoltenVK). */
	int graphics_family;
	int present_family;
	int transfer_family;
	VkQueue graphics_queue;
	VkQueue present_queue;
	VkQueue transfer_queue;

#ifdef SEHLE_VK_VALIDATION
	/* Debug-utils messenger; VK_NULL_HANDLE when validation is off. */
	VkDebugUtilsMessengerEXT messenger;
#endif

	/*
	 * Preferred texture/framebuffer formats, resolved during initialization by
	 * querying vkGetPhysicalDeviceFormatProperties and falling back along a
	 * candidate list. NOTE: MoltenVK does not expose an RGB8 (3-channel
	 * R8G8B8_UNORM) format; clients must use an RGBA8/BGRA8 format instead.
	 */
	VkFormat color_format;         /* renderable + sampled 4-channel color */
	VkFormat srgb_color_format;    /* renderable sRGB color */
	VkFormat depth_format;         /* depth-only attachment */
	VkFormat depth_stencil_format; /* packed depth+stencil attachment */
	VkFormat normal_format;        /* G-buffer normal */
	VkFormat albedo_format;        /* G-buffer albedo */
	VkFormat specular_format;      /* G-buffer specular */

	/* Command / descriptor infrastructure owned by the engine. */
	VkCommandPool command_pool;
	VkDescriptorPool descriptor_pool;
	VkCommandBuffer command_buffers[SEHLE_VK_MAX_FRAMES_IN_FLIGHT];

	/* Shared uniform model (Phase 3/4): one descriptor set layout, one pipeline
	 * layout, and three persistent UBO buffers (frame/light/object), all bound
	 * into a single shared descriptor set. */
	VkDescriptorSetLayout descriptor_set_layout;
	VkPipelineLayout pipeline_layout;
	VkBuffer frame_buffer;
	VkDeviceMemory frame_memory;
	void *frame_mapped;
	VkBuffer light_buffer;
	VkDeviceMemory light_memory;
	void *light_mapped;
	VkBuffer object_buffer;
	VkDeviceMemory object_memory;
	void *object_mapped;
	VkDescriptorSet global_set;
	SehleVkPipelineCache *pipeline_cache;
	uint32_t push_constant_size;

	/* Shared 1x1 white fallback texture (created lazily at init). */
	SehleVkTexture *default_texture;

	/* Descriptor set bound for the current draw: a material's private set when
	 * drawing via sehle_material_bind, otherwise the engine global set. */
	VkDescriptorSet current_material_set;

	/* Deferred light-pass layout + GBuffer sampler descriptor set. The light
	 * program stores its per-light SehleParams in push constants (parallel to
	 * the object/material push data) and only the depth/normal/albedo/specular
	 * GBuffer samplers in a descriptor set, so it needs a separate pipeline
	 * layout with a push-constant range (and no UBO binding). */
	VkDescriptorSetLayout light_descriptor_set_layout;
	VkPipelineLayout light_pipeline_layout;
	VkDescriptorSet light_descriptor_set;

	/* Frame recorder state (Phase 4). */
	VkCommandBuffer command;
	unsigned int in_render_pass : 1;
	VkRenderPass current_render_pass;
	VkFramebuffer current_framebuffer;
	uint32_t framebuffer_width;
	uint32_t framebuffer_height;
	uint32_t color_attachment_count;
	uint8_t push_constants[SEHLE_VK_PUSH_CONSTANT_SIZE];
	uint32_t push_size;
	VkViewport viewport;
	VkRect2D scissor;

	/* Surface / swapchain (created by sehle_engine_setup_surface; NULL until
	 * a window surface is attached). */
	VkSurfaceKHR surface;
	SehleVkSwapchain *swapchain;
	SehleVkRenderPass *present_render_pass;
	SehleVkPostProcess *post_process;
};

/*
 * Create the Vulkan backend. `validate` requests enabling the Khronos
 * validation layer; it is honored only when the SEHLE_VK_VALIDATION macro is
 * defined, and is silently downgraded when the layer is unavailable.
 * Returns NULL on failure (the caller keeps the OpenGL path).
 */
SehleVkEngine *sehle_vk_engine_new (unsigned int validate);
void sehle_vk_engine_delete (SehleVkEngine *vk);

/*
 * Query whether `format` supports `features` in the optimal (linear-friendly)
 * tiling on the physical device.
 */
unsigned int sehle_vk_engine_format_supported (SehleVkEngine *vk, VkFormat format, VkFormatFeatureFlags features);

#ifdef __cplusplus
};
#endif

#endif