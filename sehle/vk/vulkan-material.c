//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sehle/resource.h>
#include <sehle/texture.h>

#include <sehle/vk/vulkan-material.h>
#include <sehle/vk/vulkan-texture.h>

unsigned int
sehle_vk_material_init (SehleVkEngine *vk)
{
	if (vk->default_texture) return 1;

	/* 1x1 white RGBA/BGRA fallback (order-independent white). */
	SehleVkTexture *tex = sehle_vk_texture_new_2d (vk, (const uint8_t *) "1x1_white", 1, 1, 1, vk->color_format,
		VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 0);
	if (!tex) {
		fprintf (stderr, "SehleVulkan: cannot create default white texture\n");
		return 0;
	}
	sehle_vk_texture_set_sampler (tex, SEHLE_TEXTURE_FILTER_NEAREST, SEHLE_TEXTURE_FILTER_NEAREST, 1);

	const unsigned char white[4] = { 255, 255, 255, 255 };
	const unsigned char *data = white;
	unsigned int w = 1, h = 1, rs = 4;
	sehle_vk_texture_upload (tex, 4, 1, SEHLE_TEXTURE_U8, &data, &w, &h, &rs, 1, 0);

	vk->default_texture = tex;
	return 1;
}

void
sehle_vk_material_shutdown (SehleVkEngine *vk)
{
	if (vk->default_texture) {
		sehle_vk_texture_delete (vk->default_texture);
		vk->default_texture = NULL;
	}
}

void
sehle_vk_material_write_defaults (SehleVkEngine *vk, VkDescriptorSet set)
{
	if (set == VK_NULL_HANDLE) return;

	/* Persistent UBO descriptors (buffers never change, so entries stay valid). */
	VkDescriptorBufferInfo frame_info = { vk->frame_buffer, 0, sizeof (SehleVkFrameParams) };
	VkDescriptorBufferInfo light_info = { vk->light_buffer, 0, sizeof (SehleVkLightParams) };
	VkDescriptorBufferInfo object_info = { vk->object_buffer, 0, sizeof (SehleVkObjectParams) };

	VkWriteDescriptorSet writes[3];
	memset (writes, 0, sizeof (writes));
	writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	writes[0].dstSet = set;
	writes[0].dstBinding = SEHLE_VK_BINDING_FRAME;
	writes[0].descriptorCount = 1;
	writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	writes[0].pBufferInfo = &frame_info;
	writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	writes[1].dstSet = set;
	writes[1].dstBinding = SEHLE_VK_BINDING_LIGHT;
	writes[1].descriptorCount = 1;
	writes[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	writes[1].pBufferInfo = &light_info;
	writes[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	writes[2].dstSet = set;
	writes[2].dstBinding = SEHLE_VK_BINDING_OBJECT;
	writes[2].descriptorCount = 1;
	writes[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	writes[2].pBufferInfo = &object_info;
	vkUpdateDescriptorSets (vk->device, 3, writes, 0, NULL);

	/* Fill sampler bindings with the white fallback. */
	VkImageView view = VK_NULL_HANDLE;
	VkSampler sampler = VK_NULL_HANDLE;
	if (vk->default_texture) {
		view = sehle_vk_texture_view (vk->default_texture);
		sampler = sehle_vk_texture_sampler (vk->default_texture);
	}
	if (view == VK_NULL_HANDLE || sampler == VK_NULL_HANDLE) return;

	VkDescriptorImageInfo image_infos[SEHLE_VK_NUM_SAMPLER_BINDINGS];
	VkWriteDescriptorSet sampler_writes[SEHLE_VK_NUM_SAMPLER_BINDINGS];
	for (uint32_t i = 0; i < SEHLE_VK_NUM_SAMPLER_BINDINGS; i++) {
		VkDescriptorImageInfo *ii = &image_infos[i];
		memset (ii, 0, sizeof (*ii));
		ii->sampler = sampler;
		ii->imageView = view;
		ii->imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

		VkWriteDescriptorSet *w = &sampler_writes[i];
		memset (w, 0, sizeof (*w));
		w->sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
		w->dstSet = set;
		w->dstBinding = SEHLE_VK_BINDING_SAMPLER_BASE + i;
		w->descriptorCount = 1;
		w->descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		w->pImageInfo = ii;
	}
	vkUpdateDescriptorSets (vk->device, SEHLE_VK_NUM_SAMPLER_BINDINGS, sampler_writes, 0, NULL);
}

SehleVkMaterial *
sehle_vk_material_new (SehleVkEngine *vk)
{
	SehleVkMaterial *m = (SehleVkMaterial *) calloc (1, sizeof (SehleVkMaterial));
	if (!m) return NULL;
	m->vk = vk;
	m->set = VK_NULL_HANDLE;

	VkDescriptorSetAllocateInfo alloc;
	memset (&alloc, 0, sizeof (alloc));
	alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	alloc.descriptorPool = vk->descriptor_pool;
	alloc.descriptorSetCount = 1;
	alloc.pSetLayouts = &vk->descriptor_set_layout;
	if (vkAllocateDescriptorSets (vk->device, &alloc, &m->set) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: material vkAllocateDescriptorSets failed\n");
		free (m);
		return NULL;
	}

	sehle_vk_material_write_defaults (vk, m->set);
	return m;
}

void
sehle_vk_material_delete (SehleVkMaterial *m)
{
	if (!m) return;
	SehleVkEngine *vk = m->vk;
	if (m->set != VK_NULL_HANDLE && vk) {
		vkFreeDescriptorSets (vk->device, vk->descriptor_pool, 1, &m->set);
		m->set = VK_NULL_HANDLE;
	}
	free (m);
}

VkDescriptorSet
sehle_vk_material_set (SehleVkMaterial *m)
{
	return m ? m->set : VK_NULL_HANDLE;
}

void
sehle_vk_material_set_sampler (SehleVkMaterial *m, unsigned int sampler_index, SehleTexture *tex)
{
	if (!m || sampler_index >= SEHLE_VK_NUM_SAMPLER_BINDINGS) return;
	SehleVkEngine *vk = m->vk;

	VkImageView view = VK_NULL_HANDLE;
	VkSampler sampler = VK_NULL_HANDLE;
	VkImageLayout layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

	if (tex) {
		/* Build the texture if it has pending pixel data and is not yet ready. */
		if (sehle_resource_is_modified (&tex->resource) && tex->resource.engine &&
			tex->resource.engine->running) {
			sehle_resource_build (&tex->resource);
		}
		if (sehle_resource_is_ready (&tex->resource) && tex->vk) {
			view = sehle_vk_texture_view (tex->vk);
			sampler = sehle_vk_texture_sampler (tex->vk);
			/* A depth(-stencil) texture sampled in the deferred-light pass is
			 * simultaneously a (write-disabled) depth-test attachment, so it
			 * must be declared in the read-only depth layout to match the
			 * render pass's depth attachment reference. */
			if (sehle_vk_texture_is_depth (tex->vk)) {
				layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
			}
		}
	}

	if ((view == VK_NULL_HANDLE || sampler == VK_NULL_HANDLE) && vk->default_texture) {
		view = sehle_vk_texture_view (vk->default_texture);
		sampler = sehle_vk_texture_sampler (vk->default_texture);
		layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	}
	if (view == VK_NULL_HANDLE || sampler == VK_NULL_HANDLE) return;

	/* Dedup: the descriptor already targets this view + sampler + layout. */
	if (m->bound_view[sampler_index] == view && m->bound_sampler[sampler_index] == sampler &&
		m->bound_layout[sampler_index] == layout) return;

	VkDescriptorImageInfo image_info;
	memset (&image_info, 0, sizeof (image_info));
	image_info.sampler = sampler;
	image_info.imageView = view;
	image_info.imageLayout = layout;

	VkWriteDescriptorSet write;
	memset (&write, 0, sizeof (write));
	write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	write.dstSet = m->set;
	write.dstBinding = SEHLE_VK_BINDING_SAMPLER_BASE + sampler_index;
	write.dstArrayElement = 0;
	write.descriptorCount = 1;
	write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	write.pImageInfo = &image_info;

	vkUpdateDescriptorSets (vk->device, 1, &write, 0, NULL);

	m->bound_view[sampler_index] = view;
	m->bound_sampler[sampler_index] = sampler;
	m->bound_layout[sampler_index] = layout;
}

void
sehle_vk_light_set_sampler (SehleVkEngine *vk, unsigned int binding, SehleTexture *tex)
{
	if (!vk || vk->light_descriptor_set == VK_NULL_HANDLE) return;

	VkImageView view = VK_NULL_HANDLE;
	VkSampler sampler = VK_NULL_HANDLE;
	VkImageLayout layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

	if (tex) {
		if (sehle_resource_is_modified (&tex->resource) && tex->resource.engine &&
			tex->resource.engine->running) {
			sehle_resource_build (&tex->resource);
		}
		if (sehle_resource_is_ready (&tex->resource) && tex->vk) {
			view = sehle_vk_texture_view (tex->vk);
			if (binding == SEHLE_VK_LIGHT_BINDING_SHADOW) {
				/* Shadow map sampled as a plain sampler2D (manual depth comparison
				 * in the shader). MoltenVK has no mutable comparison samplers, so
				 * a compare sampler is not available. Depth texture in the
				 * read-only depth layout returns the raw depth in .r. */
				sampler = sehle_vk_texture_sampler (tex->vk);
				layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
			} else {
				sampler = sehle_vk_texture_sampler (tex->vk);
				if (sehle_vk_texture_is_depth (tex->vk)) {
					layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
				}
			}
		}
	}

	if (view == VK_NULL_HANDLE || sampler == VK_NULL_HANDLE) return;

	VkDescriptorImageInfo image_info;
	memset (&image_info, 0, sizeof (image_info));
	image_info.sampler = sampler;
	image_info.imageView = view;
	image_info.imageLayout = layout;

	VkWriteDescriptorSet write;
	memset (&write, 0, sizeof (write));
	write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	write.dstSet = vk->light_descriptor_set;
	write.dstBinding = binding;
	write.descriptorCount = 1;
	write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	write.pImageInfo = &image_info;

	vkUpdateDescriptorSets (vk->device, 1, &write, 0, NULL);
}