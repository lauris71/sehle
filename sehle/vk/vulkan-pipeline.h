#ifndef __SEHLE_VULKAN_PIPELINE_H__
#define __SEHLE_VULKAN_PIPELINE_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

/*
 * Vulkan pipeline + uniform-model backend (Phase 3).
 *
 * Uniform model (finalized here):
 *  - One shared per-frame UBO at set=0 binding=0 (struct SehleVkPerFrame).
 *  - Material/instance data travels via push constants (128 bytes).
 *  - Samplers occupy set=0 bindings 1..SEHLE_VK_NUM_SAMPLER_BINDINGS.
 *
 * The engine owns the (single) descriptor set layout, pipeline layout and the
 * per-frame UBO, which every program shares. Graphics pipelines are created on
 * demand and cached, keyed by (vertex+ fragment module, render pass, render
 * state flags, vertex input layout).
 */

#include <sehle/vk/vulkan-internal.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SehleProgram SehleProgram;
typedef struct _SehleVertexArray SehleVertexArray;

/* Number of texture/sampler descriptor bindings (bindings 1..N, binding 0 is
 * the per-frame UBO). Matches SEHLE_RENDER_STATE_NUM_TEXTURES. */
#define SEHLE_VK_NUM_SAMPLER_BINDINGS 16
#define SEHLE_VK_NUM_BONES 32
#define SEHLE_VK_MAX_INSTANCES 128

/* Push constant range reserved for material/instance data. The actual range is
 * clamped to the device's maxPushConstantsSize at pipeline-layout creation.
 * (Upper-bound constant lives in vulkan-internal.h.) */
#ifndef SEHLE_VK_PUSH_CONSTANT_SIZE
#define SEHLE_VK_PUSH_CONSTANT_SIZE 512
#endif

/*
 * std140 layout of the per-frame UBO (set=0 binding=0). Offsets must match the
 * `PerFrame` block in per-frame.glsl exactly.
 *   o2v_projection (mat4)     @ 0
 *   o2v            (mat4x3)   @ 64
 *   projection     (mat4)     @ 128
 *   clip_plane     (vec4)     @ 192
 *   as2s           (mat4x3[32])    @ 208
 *   o2v_array      (mat4x3[128])   @ 2256
 */
typedef struct _SehleVkPerFrame {
	float o2v_projection[16];
	float o2v[16];
	float projection[16];
	float clip_plane[4];
	float as2s[SEHLE_VK_NUM_BONES][16];
	float o2v_array[SEHLE_VK_MAX_INSTANCES][16];
} SehleVkPerFrame;

/* Create the shared descriptor set layout, pipeline layout and per-frame UBO
 * (buffer + memory + persistently mapped pointer + descriptor set). */
unsigned int sehle_vk_pipeline_layouts_create (SehleVkEngine *vk);
void sehle_vk_pipeline_layouts_destroy (SehleVkEngine *vk);

/* Mapped host pointer of the per-frame UBO (write then flush before submit). */
float *sehle_vk_per_frame_mapped (SehleVkEngine *vk);
const SehleVkPerFrame *sehle_vk_per_frame_data (SehleVkEngine *vk);

/*
 * Return a cached VkPipeline for (program modules, render pass, flags, vertex
 * input layout of `va`). The pipeline is destroyed with the engine. Returns
 * VK_NULL_HANDLE on failure (e.g. program not built).
 */
VkPipeline sehle_vk_pipeline_get (SehleVkEngine *vk, SehleProgram *prog,
	SehleVertexArray *va, VkRenderPass render_pass, unsigned int flags);

/* ---------------------------------------------------------------------------
 * Uniform addressing
 */

/* Byte offsets (float offsets) into the per-frame UBO (PerFrame block in
 * per-frame.glsl). Keep in sync with the shader. */
#define SEHLE_VK_PF_OFFSET_O2V_PROJECTION 0
#define SEHLE_VK_PF_OFFSET_O2V 16
#define SEHLE_VK_PF_OFFSET_PROJECTION 32
#define SEHLE_VK_PF_OFFSET_CLIP_PLANE 48
#define SEHLE_VK_PF_OFFSET_AS2S 52
#define SEHLE_VK_PF_OFFSET_O2V_ARRAY 564

/* Uniform kinds (resolved from the uniform name at set-time). The CLIP_CORRECT
 * flag is OR'd into `kind` for matrices that carry GL clip-space Y/Z (must be
 * remapped to Vulkan at upload: Y negate + Z [0,1]). */
enum {
	SEHLE_VK_UNIFORM_PER_FRAME = 0,
	SEHLE_VK_UNIFORM_PUSH = 1,
	SEHLE_VK_UNIFORM_SAMPLER = 2,
	SEHLE_VK_UNIFORM_CLIP_CORRECT = 4
};

/*
 * Resolve a uniform name to (kind, byte-offset). `offset` is a float offset for
 * PER_FRAME and a byte offset for PUSH / binding for SAMPLER. Returns 1 when the
 * name is known, 0 otherwise.
 */
unsigned int sehle_vk_uniform_resolve (const char *name, unsigned int *kind, unsigned int *offset);

#ifdef __cplusplus
};
#endif

#endif