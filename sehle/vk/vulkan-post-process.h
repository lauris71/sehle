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

/* (Re)create the graphics pipeline for the given (present) render pass. */
unsigned int sehle_vk_post_process_ensure_pipeline (SehleVkPostProcess *pp, VkRenderPass render_pass);

/* Bind an offscreen color texture (image view + sampler) to descriptor binding 1. */
void sehle_vk_post_process_bind_texture (SehleVkPostProcess *pp, VkImageView view, VkSampler sampler);

/* Record bind pipeline + descriptor set + viewport/scissor + draw into the
 * current command buffer. `extent` is the swap-chain image size. */
void sehle_vk_post_process_record (SehleVkPostProcess *pp, VkCommandBuffer cmd, VkExtent2D extent);

#ifdef __cplusplus
};
#endif

#endif