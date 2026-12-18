#ifndef __SEHLE_VULKAN_POST_PROCESS_H__
#define __SEHLE_VULKAN_POST_PROCESS_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

/*
 * Engine-owned post-process program (Phase 5).
 *
 * A fixed fullscreen-triangle pipeline that samples an offscreen color texture
 * and writes each swap-chain image. It is not reachable as a material; the
 * engine's present call binds it directly.
 */

#include <sehle/vk/vulkan-internal.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SehleVkPostProcess SehleVkPostProcess;

SehleVkPostProcess *sehle_vk_post_process_new (SehleVkEngine *vk);
void sehle_vk_post_process_delete (SehleVkPostProcess *pp);

/* (Re)create the graphics pipeline for the given (present) render pass.
 * depth_mode selects between the color pass-through and the depth-to-grayscale
 * debug fragment. */
unsigned int sehle_vk_post_process_ensure_pipeline (SehleVkPostProcess *pp, VkRenderPass render_pass, unsigned int depth_mode);

/* Bind an offscreen texture (image view + sampler) to descriptor binding 3.
 * depth_mode picks the descriptor image layout (SHADER_READ_ONLY vs
 * DEPTH_STENCIL_READ_ONLY) and selects the matching pipeline on record. */
void sehle_vk_post_process_bind_texture (SehleVkPostProcess *pp, VkImageView view, VkSampler sampler, unsigned int depth_mode);

/* Record bind pipeline + descriptor set + viewport/scissor + draw into the
 * current command buffer. `extent` is the swap-chain image size. */
void sehle_vk_post_process_record (SehleVkPostProcess *pp, VkCommandBuffer cmd, VkExtent2D extent);

#ifdef __cplusplus
};
#endif

#endif