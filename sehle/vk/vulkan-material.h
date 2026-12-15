#ifndef __SEHLE_VULKAN_MATERIAL_H__
#define __SEHLE_VULKAN_MATERIAL_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

/*
 * Per-material Vulkan descriptor set (approach 1 from the migration plan).
 *
 * Each material owns a single VkDescriptorSet allocated from the engine's
 * descriptor pool using the shared descriptor set layout. The set carries:
 *   - bindings 0..2   : the persistent frame/light/object UBOs (shared buffers,
 *                       duplicated descriptor entries)
 *   - bindings 3..3+15: combined image samplers, defaulting to a shared 1x1
 *                       white texture and overridden per material slot
 *
 * Descriptor writes happen once when the material set is created and then only
 * when a texture slot changes; the steady-state draw path performs zero
 * vkUpdateDescriptorSets calls.
 */

#include <sehle/engine.h>
#include <sehle/texture.h>
#include <sehle/vk/vulkan-internal.h>
#include <sehle/vk/vulkan-pipeline.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SehleVkMaterial SehleVkMaterial;

/* Relative sampler indices; absolute bindings are SEHLE_VK_BINDING_SAMPLER_BASE + index. */
enum {
	SEHLE_VK_SAMPLER_COLOR    = 0,
	SEHLE_VK_SAMPLER_NORMAL   = 1,
	SEHLE_VK_SAMPLER_SPECULAR = 2,
	SEHLE_VK_SAMPLER_AMBIENT  = 3
};

struct _SehleVkMaterial {
	SehleVkEngine *vk;
	VkDescriptorSet set;
	/* Last bound view/sampler/layout per sampler slot, for change dedup. */
	VkImageView bound_view[SEHLE_VK_NUM_SAMPLER_BINDINGS];
	VkSampler bound_sampler[SEHLE_VK_NUM_SAMPLER_BINDINGS];
	VkImageLayout bound_layout[SEHLE_VK_NUM_SAMPLER_BINDINGS];
};

/*
 * Engine-wide init/shutdown of the shared 1x1 white fallback texture. Called
 * from sehle_vk_pipeline_layouts_create/_destroy.
 */
unsigned int sehle_vk_material_init (SehleVkEngine *vk);
void sehle_vk_material_shutdown (SehleVkEngine *vk);

/*
 * Write the three persistent UBO descriptors plus 16 white samplers into
 * `set`. Used for both the engine global set and every material set.
 */
void sehle_vk_material_write_defaults (SehleVkEngine *vk, VkDescriptorSet set);

/* Allocate + initialize a material descriptor set. */
SehleVkMaterial *sehle_vk_material_new (SehleVkEngine *vk);
void sehle_vk_material_delete (SehleVkMaterial *m);

/* The VkDescriptorSet to bind at draw time (never NULL). */
VkDescriptorSet sehle_vk_material_set (SehleVkMaterial *m);

/*
 * Write the combined image sampler at `sampler_index` (0..15) to `tex`.
 * A NULL/unready texture falls back to the shared white texture. No-op when
 * the slot already points at the same view + sampler.
 */
void sehle_vk_material_set_sampler (SehleVkMaterial *m, unsigned int sampler_index, SehleTexture *tex);

/*
 * Write a combined image sampler into the engine's light descriptor set at
 * `binding` (SEHLE_VK_LIGHT_BINDING_*). Depth textures are declared in the
 * read-only depth layout so they can be both sampled and used as a write-disabled
 * depth-test attachment during the deferred light pass.
 */
void sehle_vk_light_set_sampler (SehleVkEngine *vk, unsigned int binding, SehleTexture *tex);

#ifdef __cplusplus
};
#endif

#endif