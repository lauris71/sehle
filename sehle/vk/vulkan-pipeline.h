#ifndef __SEHLE_VULKAN_PIPELINE_H__
#define __SEHLE_VULKAN_PIPELINE_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

/*
 * Vulkan pipeline + uniform-model backend (Phase 3/4).
 *
 * Uniform model (frequency-tiered):
 *  - set=0 binding 0: FrameParams UBO  (projection, r_projection, clip_plane)
 *  - set=0 binding 1: LightParams UBO  (forward light block)
 *  - set=0 binding 2: ObjectParams UBO (as2s skin, o2v_array instancing; dynamic)
 *  - push constants: per-object transforms (o2v_projection, o2v) + material data
 *  - samplers: set=0 bindings 3..18
 *
 * The engine owns the (single) descriptor set layout, pipeline layout, the four
 * persistent UBO buffers (frame/light/object) and the sampler descriptors, which
 * every program shares. Graphics pipelines are created on demand and cached,
 * keyed by (vertex+ fragment module, render pass, render state flags, vertex
 * input layout).
 */

#include <sehle/vk/vulkan-internal.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SehleProgram SehleProgram;
typedef struct _SehleVertexArray SehleVertexArray;
typedef struct _SehleRenderContext SehleRenderContext;

/* Number of texture/sampler descriptor bindings. Samplers occupy bindings
 * 3..(3+N-1); bindings 0..2 are the frame/light/object UBOs. */
#define SEHLE_VK_NUM_SAMPLER_BINDINGS 16
#define SEHLE_VK_NUM_BONES 32
#define SEHLE_VK_MAX_INSTANCES 128
#define SEHLE_VK_MAX_LIGHTS 4

#define SEHLE_VK_BINDING_FRAME 0
#define SEHLE_VK_BINDING_LIGHT 1
#define SEHLE_VK_BINDING_OBJECT 2
#define SEHLE_VK_BINDING_SAMPLER_BASE 3

/*
 * std140 layouts (byte offsets). Each must match the corresponding
 * `FrameParams`/`LightParams`/`ObjectParams` block in the shaders exactly.
 *
 * FrameParams (binding 0):
 *   projection    mat4           @ 0
 *   r_projection  mat4           @ 64
 *   clip_plane    vec4           @ 128
 * LightParams (binding 1): all members vec4 so offsets are trivial.
 *   global_ambient vec4          @ 0
 *   light_ambient  vec4[4]       @ 16
 *   light_diffuse  vec4[4]       @ 80
 *   light_direct   vec4[4]       @ 144
 *   light_pos      vec4[4]       @ 208
 *   light_dir      vec4[4]       @ 272
 *   point_attn     vec4[4]       @ 336
 *   spot_attn      vec4[4]       @ 400
 *   n_lights       int           @ 464
 * ObjectParams (binding 2):
 *   as2s          mat4x3[32]     @ 0      (64 B each)
 *   o2v_array     mat4x3[128]    @ 2048   (64 B each)
 */
typedef struct _SehleVkFrameParams {
	float projection[16];
	float r_projection[16];
	float clip_plane[4];
} SehleVkFrameParams;

typedef struct _SehleVkLightParams {
	float global_ambient[4];
	float light_ambient[SEHLE_VK_MAX_LIGHTS][4];
	float light_diffuse[SEHLE_VK_MAX_LIGHTS][4];
	float light_direct[SEHLE_VK_MAX_LIGHTS][4];
	float light_pos[SEHLE_VK_MAX_LIGHTS][4];
	float light_dir[SEHLE_VK_MAX_LIGHTS][4];
	float point_attn[SEHLE_VK_MAX_LIGHTS][4];
	float spot_attn[SEHLE_VK_MAX_LIGHTS][4];
	int n_lights;
} SehleVkLightParams;

typedef struct _SehleVkObjectParams {
	float as2s[SEHLE_VK_NUM_BONES][16];
	float o2v_array[SEHLE_VK_MAX_INSTANCES][16];
} SehleVkObjectParams;

/*
 * Deferred light-pass "SehleParams" data, written per draw into the push
 * constant range (parallel to the object/material push data in the shared
 * engine push buffer). All members are declared unconditionally so the layout
 * is stable across POINT/SPOT/DIRECTIONAL program variants; unused members are
 * simply not referenced. Total 256 bytes.
 */
/* Byte offsets into the light SehleParams push block. Keep in sync with the
 * push-constant block in light-vertex.glsl / light-fragment.glsl. Distinct
 * from the forward LightParams offsets below (SEHLE_VK_LIGHT_OFFSET_*) to avoid
 * macro redefinition. */
#define SEHLE_VK_LIGHT_APPLY_OFFSET_L2W_W2V_PROJECTION 0
#define SEHLE_VK_LIGHT_APPLY_OFFSET_MAP_RPROJECTION 64
#define SEHLE_VK_LIGHT_APPLY_OFFSET_VIEWPORTINV 128
#define SEHLE_VK_LIGHT_APPLY_OFFSET_LIGHT_POS 144
#define SEHLE_VK_LIGHT_APPLY_OFFSET_LIGHT_DIR 160
#define SEHLE_VK_LIGHT_APPLY_OFFSET_AMBIENT 176
#define SEHLE_VK_LIGHT_APPLY_OFFSET_DIFFUSE 192
#define SEHLE_VK_LIGHT_APPLY_OFFSET_DIRECT 208
#define SEHLE_VK_LIGHT_APPLY_OFFSET_POINT_ATTN 224
#define SEHLE_VK_LIGHT_APPLY_OFFSET_SPOT_ATTN 240
/* Shadow lookup data appended to the SehleParams push block (used when
 * HAS_SHADOW): eye2shadow[4] mat4 (std430 array stride 64) then splits[4]
 * float (std430 contiguous). Declared unconditionally so the layout is stable
 * across program variants. */
#define SEHLE_VK_LIGHT_APPLY_OFFSET_EYE2SHADOW 256
#define SEHLE_VK_LIGHT_APPLY_OFFSET_SPLITS 512
/* Total size of the light push-constant block (spot_attn end + 4*64 + 4*4*4). */
#define SEHLE_VK_PUSH_LIGHT_SIZE 528

/* ---------------------------------------------------------------------------
 * Occlusion material push block (family 6).
 *
 * Reuses the shared ObjectPush prefix (o2v_projection mat4 @ 0, o2v mat4x3 @ 64)
 * from push-object.glsl, so the occlusion-specific members start at the material
 * base 128 exactly like DNS. The vertex stage reads only `radius` (the same
 * @ 208 slot); the fragment reads all five. Total extent 220 bytes.
 * Keep in sync with occlusion-vertex.txt / occlusion-fragment.txt (Vulkan).
 */
#define SEHLE_VK_OCCLUSION_OFFSET_VIEWPORTINV      128  /* vec4 */
#define SEHLE_VK_OCCLUSION_OFFSET_MAP_RPROJECTION  144  /* mat4 (64 bytes) */
#define SEHLE_VK_OCCLUSION_OFFSET_RADIUS           208  /* float */
#define SEHLE_VK_OCCLUSION_OFFSET_INNER_RADIUS     212  /* float */
#define SEHLE_VK_OCCLUSION_OFFSET_STRENGTH         216  /* float */

/* ---------------------------------------------------------------------------
 * Mirror material push block (family 7).
 *
 * Reuses the shared ObjectPush prefix (o2v_projection mat4 @ 0, o2v mat4x3 @ 64)
 * from push-object.glsl; the mirror-specific members start at the material base
 * 128 exactly like DNS/occlusion. Total extent 216 bytes.
 *
 * o2v_projection_reflection is bias * proj * o2v_refl, which already maps
 * object-space directly to the reflection texture's [0..1] UVs (the bias is
 * baked in by sehle_material_reflecting_set_o2v_reflection), so it is written
 * raw (no clip correction).
 *
 * Keep in sync with mirror-fragment.txt (Vulkan).
 */
#define SEHLE_VK_MIRROR_OFFSET_O2V_PROJECTION_REFLECTION 128  /* mat4 (64 bytes) */
#define SEHLE_VK_MIRROR_OFFSET_COLOR                    192  /* vec4 */
#define SEHLE_VK_MIRROR_OFFSET_HAS_REFLECTION           208  /* float */

/* ---------------------------------------------------------------------------
 * Overlay (UI) push block (family 8).
 *
 * The UI renderer writes GL-clip NDC directly, so this program has no
 * projection. The vertex and fragment stages share one push buffer, so their
 * members are placed at non-overlapping offsets: the vertex stage reads
 * vertex_transform/tex_transform/depth (0..36) and the fragment stage reads
 * primary/secondary/lwmax/gamma (48..120). Keep in sync with
 * shaders-vk/overlay-vertex.glsl and shaders-vk/overlay-fragment.glsl.
 */
#define SEHLE_VK_OVERLAY_OFFSET_VERTEX_TRANSFORM 0    /* vec4 */
#define SEHLE_VK_OVERLAY_OFFSET_TEX_TRANSFORM    16   /* vec4 */
#define SEHLE_VK_OVERLAY_OFFSET_DEPTH            32   /* float */
#define SEHLE_VK_OVERLAY_OFFSET_PRIMARY          48   /* vec4 */
#define SEHLE_VK_OVERLAY_OFFSET_SECONDARY        64   /* vec4[3] */
#define SEHLE_VK_OVERLAY_OFFSET_LWMAX            112  /* float */
#define SEHLE_VK_OVERLAY_OFFSET_GAMMA            116  /* float */

/* Descriptor bindings for the light program's descriptor set (GBuffer samplers
 * 0..3, plus shadow/density 5/6; binding 4 is a reserved gap). */
#define SEHLE_VK_LIGHT_BINDING_DEPTH 0
#define SEHLE_VK_LIGHT_BINDING_NORMAL 1
#define SEHLE_VK_LIGHT_BINDING_ALBEDO 2
#define SEHLE_VK_LIGHT_BINDING_SPECULAR 3
#define SEHLE_VK_LIGHT_BINDING_SHADOW 5
#define SEHLE_VK_LIGHT_BINDING_DENSITY 6
#define SEHLE_VK_LIGHT_NUM_SAMPLERS 4

/* Create the shared descriptor set layout, pipeline layout and the frame/light/
 * object UBOs (buffers + memory + persistent mappings + descriptor set). */
unsigned int sehle_vk_pipeline_layouts_create (SehleVkEngine *vk);
void sehle_vk_pipeline_layouts_destroy (SehleVkEngine *vk);

/* Mapped host pointers (write then flush before submit). */
float *sehle_vk_frame_mapped (SehleVkEngine *vk);
float *sehle_vk_light_mapped (SehleVkEngine *vk);
float *sehle_vk_object_mapped (SehleVkEngine *vk);

/*
 * Write the FrameParams UBO (binding 0) once per frame: clip-corrected
 * projection, inverse-clip-corrected r_projection, and the view-space
 * clip_plane.
 */
void sehle_vk_frame_write (SehleVkEngine *vk, const float *projection,
	const float *r_projection, const float *clip_plane);

/*
 * Write the LightParams UBO (binding 1) from the render context's collected
 * forward lights (global_ambient + up to SEHLE_VK_MAX_LIGHTS lights). Called
 * once per frame from sehle_render_context_render.
 */
void sehle_vk_light_write (SehleVkEngine *vk, SehleRenderContext *ctx);

/*
 * Return a cached VkPipeline for (program modules, render pass, flags, vertex
 * input layout of `va`). The pipeline is destroyed with the engine. Returns
 * VK_NULL_HANDLE on failure (e.g. program not built).
 */
VkPipeline sehle_vk_pipeline_get (SehleVkEngine *vk, SehleProgram *prog,
	SehleVertexArray *va, VkRenderPass render_pass, unsigned int flags,
	uint32_t color_attachment_count);

/* ---------------------------------------------------------------------------
 * Uniform addressing
 */

/* Byte offsets into FrameParams (binding 0). Keep in sync with frame-params.glsl. */
#define SEHLE_VK_FRAME_OFFSET_PROJECTION 0
#define SEHLE_VK_FRAME_OFFSET_R_PROJECTION 64
#define SEHLE_VK_FRAME_OFFSET_CLIP_PLANE 128

/* Byte offsets into LightParams (binding 1). Keep in sync with light-params.glsl. */
#define SEHLE_VK_LIGHT_OFFSET_GLOBAL_AMBIENT 0
#define SEHLE_VK_LIGHT_OFFSET_AMBIENT 16
#define SEHLE_VK_LIGHT_OFFSET_DIFFUSE 80
#define SEHLE_VK_LIGHT_OFFSET_DIRECT 144
#define SEHLE_VK_LIGHT_OFFSET_POS 208
#define SEHLE_VK_LIGHT_OFFSET_DIR 272
#define SEHLE_VK_LIGHT_OFFSET_POINT_ATTN 336
#define SEHLE_VK_LIGHT_OFFSET_SPOT_ATTN 400
#define SEHLE_VK_LIGHT_OFFSET_N_LIGHTS 464

/* Byte offsets into the push-constant range. o2v_projection (mat4) @ 0,
 * o2v (mat4x3) @ 64; material data follows at @ 128. */
#define SEHLE_VK_PUSH_OFFSET_O2V_PROJECTION 0
#define SEHLE_VK_PUSH_OFFSET_O2V 64
#define SEHLE_VK_PUSH_OFFSET_MATERIAL 128

/*
 * Uniform storage tiers (resolved from the uniform name). Offsets are float
 * offsets for UBO tiers (FRAME/LIGHT/OBJECT) and byte offsets for PUSH; SAMPLER
 * stores the binding index.
 */
enum {
	SEHLE_VK_UNIFORM_FRAME   = 0,
	SEHLE_VK_UNIFORM_LIGHT   = 1,
	SEHLE_VK_UNIFORM_OBJECT  = 2,
	SEHLE_VK_UNIFORM_PUSH    = 3,
	SEHLE_VK_UNIFORM_SAMPLER = 4,
	SEHLE_VK_UNIFORM_LIGHT_APPLY = 5,
	/* Flags OR'd into the tier. */
	SEHLE_VK_UNIFORM_CLIP_CORRECT = 8,  /* mat4: pre-multiply GL->Vulkan C      */
	SEHLE_VK_UNIFORM_INV_CLIP     = 16  /* mat4: post-multiply inverse C^-1     */
};

/*
 * Resolve a uniform (by name, in the context of `prog`) to (tier, byte offset).
 * `components`/`stride` describe the std140 packing for array uniforms (e.g.
 * light vec3[] groups use 3 components into a 4-float stride); both are in
 * floats and default to (0,0) meaning "tight". Returns 1 when known.
 */
unsigned int sehle_vk_uniform_resolve (SehleProgram *prog, const char *name,
	unsigned int *tier, unsigned int *offset, unsigned int *components, unsigned int *stride);

/* Non-zero when `prog` is a deferred light program (uses the light descriptor
 * set layout + per-light SehleParams UBO rather than the material layout). */
unsigned int sehle_vk_program_is_light (SehleProgram *prog);

#ifdef __cplusplus
};
#endif

#endif