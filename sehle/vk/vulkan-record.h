#ifndef __SEHLE_VULKAN_RECORD_H__
#define __SEHLE_VULKAN_RECORD_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

/*
 * Vulkan frame recorder (Phase 4).
 *
 * Records a single-frame, single-queue submission: begin a command buffer,
 * begin the offscreen render pass with clear values, allow material/renderable
 * code to record draws, then end the pass and submit (blocking). Presenting
 * the offscreen texture to the swap chain is a separate Phase-5 operation.
 */

#include <sehle/vk/vulkan-internal.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SehleEngine SehleEngine;
typedef struct _SehleRenderTarget SehleRenderTarget;
typedef struct _SehleVertexArray SehleVertexArray;

/* Begin a frame: begin the command buffer and the offscreen render pass with
 * the given clear values. `tgt` must be a built SehleRenderTargetTexture. */
void sehle_vk_frame_begin (SehleVkEngine *vk, SehleRenderTarget *tgt,
	unsigned int clear_depth, unsigned int clear_color, const float *rgba);

/* End the frame: end the render pass, end the command buffer, submit and wait. */
void sehle_vk_frame_end (SehleVkEngine *vk);

/*
 * Record one indexed draw inside the current render pass. Binds the cached
 * pipeline (from engine render state + va), the shared per-frame descriptor
 * set, the staged push constants, viewport/scissor and vertex/index buffers.
 */
void sehle_vk_draw_indexed (SehleEngine *engine, SehleVertexArray *va,
	unsigned int first_index, unsigned int n_indices);

#ifdef __cplusplus
};
#endif

#endif