//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sehle/program.h>
#include <sehle/shader.h>
#include <sehle/vertex-array.h>
#include <sehle/vertex-buffer.h>
#include <sehle/render-state.h>
#include <sehle/render-context.h>
#include <sehle/light.h>

#include <sehle/vk/vulkan-pipeline.h>
#include <sehle/vk/vulkan-shader.h>
#include <sehle/vk/vulkan-material.h>
#include <sehle/vk/vulkan-render-target.h>

typedef struct _PipelineEntry {
	VkPipeline pipeline;
	VkShaderModule vs;
	VkShaderModule fs;
	VkRenderPass render_pass;
	uint32_t flags;
	uint32_t topology;
	uint32_t color_attachment_count;
	VkVertexInputBindingDescription bindings[SEHLE_NUM_VERTEX_BINDINGS];
	VkVertexInputAttributeDescription attributes[SEHLE_NUM_VERTEX_BINDINGS];
	uint32_t n_bindings;
	uint32_t n_attributes;
} PipelineEntry;

struct _SehleVkPipelineCache {
	PipelineEntry *entries;
	uint32_t n_entries;
	uint32_t allocated;
};

static uint32_t
find_memory_type (SehleVkEngine *vk, uint32_t type_filter, VkMemoryPropertyFlags properties)
{
	VkPhysicalDeviceMemoryProperties props;
	vkGetPhysicalDeviceMemoryProperties (vk->physical_device, &props);
	for (uint32_t i = 0; i < props.memoryTypeCount; i++) {
		if ((type_filter & (1u << i)) && (props.memoryTypes[i].propertyFlags & properties) == properties) {
			return i;
		}
	}
	return UINT32_MAX;
}

/* Allocate a host-visible, persistently-mapped uniform buffer. */
static unsigned int
allocate_ubo (SehleVkEngine *vk, VkDeviceSize size, VkBuffer *buffer, VkDeviceMemory *memory, void **mapped)
{
	VkBufferCreateInfo buf_info;
	memset (&buf_info, 0, sizeof (buf_info));
	buf_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	buf_info.size = size;
	buf_info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
	buf_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	if (vkCreateBuffer (vk->device, &buf_info, NULL, buffer) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateBuffer (UBO) failed\n");
		return 0;
	}
	VkMemoryRequirements reqs;
	vkGetBufferMemoryRequirements (vk->device, *buffer, &reqs);
	uint32_t idx = find_memory_type (vk, reqs.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
	if (idx == UINT32_MAX) {
		fprintf (stderr, "SehleVulkan: no host-visible memory for UBO\n");
		vkDestroyBuffer (vk->device, *buffer, NULL);
		*buffer = VK_NULL_HANDLE;
		return 0;
	}
	VkMemoryAllocateInfo alloc;
	memset (&alloc, 0, sizeof (alloc));
	alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	alloc.allocationSize = reqs.size;
	alloc.memoryTypeIndex = idx;
	if (vkAllocateMemory (vk->device, &alloc, NULL, memory) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkAllocateMemory (UBO) failed\n");
		vkDestroyBuffer (vk->device, *buffer, NULL);
		*buffer = VK_NULL_HANDLE;
		return 0;
	}
	vkBindBufferMemory (vk->device, *buffer, *memory, 0);
	if (vkMapMemory (vk->device, *memory, 0, size, 0, mapped) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkMapMemory (UBO) failed\n");
		vkFreeMemory (vk->device, *memory, NULL);
		vkDestroyBuffer (vk->device, *buffer, NULL);
		*buffer = VK_NULL_HANDLE;
		*memory = VK_NULL_HANDLE;
		return 0;
	}
	return 1;
}

static void
destroy_ubo (SehleVkEngine *vk, VkBuffer *buffer, VkDeviceMemory *memory, void **mapped)
{
	if (*buffer != VK_NULL_HANDLE) vkDestroyBuffer (vk->device, *buffer, NULL);
	if (*memory != VK_NULL_HANDLE) vkFreeMemory (vk->device, *memory, NULL);
	*buffer = VK_NULL_HANDLE;
	*memory = VK_NULL_HANDLE;
	*mapped = NULL;
}

unsigned int
sehle_vk_pipeline_layouts_create (SehleVkEngine *vk)
{
	/* Descriptor set layout: bindings 0..2 = frame/light/object UBOs,
	 * bindings 3..(3+N-1) = samplers. */
	VkDescriptorSetLayoutBinding bindings[3 + SEHLE_VK_NUM_SAMPLER_BINDINGS];
	memset (bindings, 0, sizeof (bindings));

	bindings[0].binding = SEHLE_VK_BINDING_FRAME;
	bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	bindings[0].descriptorCount = 1;
	bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

	bindings[1].binding = SEHLE_VK_BINDING_LIGHT;
	bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	bindings[1].descriptorCount = 1;
	bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

	bindings[2].binding = SEHLE_VK_BINDING_OBJECT;
	bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	bindings[2].descriptorCount = 1;
	bindings[2].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

	for (uint32_t i = 0; i < SEHLE_VK_NUM_SAMPLER_BINDINGS; i++) {
		bindings[3 + i].binding = 3 + i;
		bindings[3 + i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		bindings[3 + i].descriptorCount = 1;
		bindings[3 + i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	}

	VkDescriptorSetLayoutCreateInfo set_info;
	memset (&set_info, 0, sizeof (set_info));
	set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	set_info.bindingCount = 3 + SEHLE_VK_NUM_SAMPLER_BINDINGS;
	set_info.pBindings = bindings;

	if (vkCreateDescriptorSetLayout (vk->device, &set_info, NULL, &vk->descriptor_set_layout) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateDescriptorSetLayout failed\n");
		return 0;
	}

	VkPushConstantRange push_range;
	push_range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	push_range.offset = 0;
	uint32_t max_push = vk->device_properties.limits.maxPushConstantsSize;
	if (max_push > SEHLE_VK_PUSH_CONSTANT_SIZE) max_push = SEHLE_VK_PUSH_CONSTANT_SIZE;
	/* Both the material (o2v + material data) and the deferred light (256-byte
	 * SehleParams) push blocks must fit in the declared range. */
	if (max_push < SEHLE_VK_PUSH_LIGHT_SIZE) max_push = SEHLE_VK_PUSH_LIGHT_SIZE;
	push_range.size = max_push;
	vk->push_constant_size = max_push;

	VkPipelineLayoutCreateInfo layout_info;
	memset (&layout_info, 0, sizeof (layout_info));
	layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	layout_info.setLayoutCount = 1;
	layout_info.pSetLayouts = &vk->descriptor_set_layout;
	layout_info.pushConstantRangeCount = 1;
	layout_info.pPushConstantRanges = &push_range;

	if (vkCreatePipelineLayout (vk->device, &layout_info, NULL, &vk->pipeline_layout) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreatePipelineLayout failed\n");
		return 0;
	}

	/* Three persistent UBO buffers. */
	if (!allocate_ubo (vk, sizeof (SehleVkFrameParams), &vk->frame_buffer, &vk->frame_memory, &vk->frame_mapped)) return 0;
	if (!allocate_ubo (vk, sizeof (SehleVkLightParams), &vk->light_buffer, &vk->light_memory, &vk->light_mapped)) return 0;
	if (!allocate_ubo (vk, sizeof (SehleVkObjectParams), &vk->object_buffer, &vk->object_memory, &vk->object_mapped)) return 0;

	/* Allocate a single shared descriptor set and bind the three UBOs. */
	VkDescriptorSetAllocateInfo set_alloc;
	memset (&set_alloc, 0, sizeof (set_alloc));
	set_alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	set_alloc.descriptorPool = vk->descriptor_pool;
	set_alloc.descriptorSetCount = 1;
	set_alloc.pSetLayouts = &vk->descriptor_set_layout;
	if (vkAllocateDescriptorSets (vk->device, &set_alloc, &vk->global_set) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkAllocateDescriptorSets (global) failed\n");
		return 0;
	}

	if (!sehle_vk_material_init (vk)) return 0;
	sehle_vk_material_write_defaults (vk, vk->global_set);
	vk->current_material_set = vk->global_set;

	/* Deferred light program: its own descriptor set (GBuffer samplers 0..3,
	 * shadow 5, density 6) and a matching pipeline layout with a push-constant
	 * range for the per-light SehleParams. */
	VkDescriptorSetLayoutBinding light_bindings[SEHLE_VK_LIGHT_NUM_SAMPLERS + 2];
	memset (light_bindings, 0, sizeof (light_bindings));
	uint32_t light_binding_count = 0;
	for (uint32_t i = 0; i < SEHLE_VK_LIGHT_NUM_SAMPLERS; i++) {
		light_bindings[light_binding_count].binding = SEHLE_VK_LIGHT_BINDING_DEPTH + i;
		light_bindings[light_binding_count].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		light_bindings[light_binding_count].descriptorCount = 1;
		light_bindings[light_binding_count].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
		light_binding_count++;
	}
	/* Shadow (comparison sampler, depth texture) and density (color texture).
	 * Declared unconditionally so every light program variant is layout
	 * compatible; variants that do not reference them simply ignore them. */
	light_bindings[light_binding_count].binding = SEHLE_VK_LIGHT_BINDING_SHADOW;
	light_bindings[light_binding_count].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	light_bindings[light_binding_count].descriptorCount = 1;
	light_bindings[light_binding_count].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	light_binding_count++;
	light_bindings[light_binding_count].binding = SEHLE_VK_LIGHT_BINDING_DENSITY;
	light_bindings[light_binding_count].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	light_bindings[light_binding_count].descriptorCount = 1;
	light_bindings[light_binding_count].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	light_binding_count++;

	memset (&set_info, 0, sizeof (set_info));
	set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	set_info.bindingCount = light_binding_count;
	set_info.pBindings = light_bindings;
	if (vkCreateDescriptorSetLayout (vk->device, &set_info, NULL, &vk->light_descriptor_set_layout) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateDescriptorSetLayout (light) failed\n");
		return 0;
	}

	memset (&layout_info, 0, sizeof (layout_info));
	layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	layout_info.setLayoutCount = 1;
	layout_info.pSetLayouts = &vk->light_descriptor_set_layout;
	layout_info.pushConstantRangeCount = 1;
	layout_info.pPushConstantRanges = &push_range;
	if (vkCreatePipelineLayout (vk->device, &layout_info, NULL, &vk->light_pipeline_layout) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreatePipelineLayout (light) failed\n");
		return 0;
	}

	memset (&set_alloc, 0, sizeof (set_alloc));
	set_alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	set_alloc.descriptorPool = vk->descriptor_pool;
	set_alloc.descriptorSetCount = 1;
	set_alloc.pSetLayouts = &vk->light_descriptor_set_layout;
	if (vkAllocateDescriptorSets (vk->device, &set_alloc, &vk->light_descriptor_set) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkAllocateDescriptorSets (light) failed\n");
		return 0;
	}

	vk->pipeline_cache = (SehleVkPipelineCache *) calloc (1, sizeof (SehleVkPipelineCache));
	return 1;
}

void
sehle_vk_pipeline_layouts_destroy (SehleVkEngine *vk)
{
	if (vk->pipeline_cache) {
		for (uint32_t i = 0; i < vk->pipeline_cache->n_entries; i++) {
			vkDestroyPipeline (vk->device, vk->pipeline_cache->entries[i].pipeline, NULL);
		}
		free (vk->pipeline_cache->entries);
		free (vk->pipeline_cache);
		vk->pipeline_cache = NULL;
	}
	if (vk->global_set != VK_NULL_HANDLE) {
		vkFreeDescriptorSets (vk->device, vk->descriptor_pool, 1, &vk->global_set);
		vk->global_set = VK_NULL_HANDLE;
	}
	if (vk->light_descriptor_set != VK_NULL_HANDLE) {
		vkFreeDescriptorSets (vk->device, vk->descriptor_pool, 1, &vk->light_descriptor_set);
		vk->light_descriptor_set = VK_NULL_HANDLE;
	}
	destroy_ubo (vk, &vk->object_buffer, &vk->object_memory, &vk->object_mapped);
	destroy_ubo (vk, &vk->light_buffer, &vk->light_memory, &vk->light_mapped);
	destroy_ubo (vk, &vk->frame_buffer, &vk->frame_memory, &vk->frame_mapped);
	if (vk->light_pipeline_layout != VK_NULL_HANDLE) {
		vkDestroyPipelineLayout (vk->device, vk->light_pipeline_layout, NULL);
		vk->light_pipeline_layout = VK_NULL_HANDLE;
	}
	if (vk->light_descriptor_set_layout != VK_NULL_HANDLE) {
		vkDestroyDescriptorSetLayout (vk->device, vk->light_descriptor_set_layout, NULL);
		vk->light_descriptor_set_layout = VK_NULL_HANDLE;
	}
	if (vk->pipeline_layout != VK_NULL_HANDLE) {
		vkDestroyPipelineLayout (vk->device, vk->pipeline_layout, NULL);
		vk->pipeline_layout = VK_NULL_HANDLE;
	}
	if (vk->descriptor_set_layout != VK_NULL_HANDLE) {
		vkDestroyDescriptorSetLayout (vk->device, vk->descriptor_set_layout, NULL);
		vk->descriptor_set_layout = VK_NULL_HANDLE;
	}
	sehle_vk_material_shutdown (vk);
}

float *
sehle_vk_frame_mapped (SehleVkEngine *vk)
{
	return (float *) vk->frame_mapped;
}

float *
sehle_vk_light_mapped (SehleVkEngine *vk)
{
	return (float *) vk->light_mapped;
}

float *
sehle_vk_object_mapped (SehleVkEngine *vk)
{
	return (float *) vk->object_mapped;
}

/* Local clip-correction helpers (shared with the panic-free frame writer). */
static void
clip_correct_mat4_f (float out[16], const float in[16])
{
	for (int j = 0; j < 4; j++) {
		out[4*j + 0] =  in[4*j + 0];
		out[4*j + 1] = -in[4*j + 1];
		out[4*j + 2] =  0.5f * in[4*j + 2] + 0.5f * in[4*j + 3];
		out[4*j + 3] =  in[4*j + 3];
	}
}

static void
inv_clip_correct_mat4_f (float out[16], const float in[16])
{
	out[0] = in[0];
	out[1] = in[1];
	out[2] = in[2];
	out[3] = in[3];
	out[4] = -in[4];
	out[5] = -in[5];
	out[6] = -in[6];
	out[7] = -in[7];
	out[8] = 2.0f * in[8];
	out[9] = 2.0f * in[9];
	out[10] = 2.0f * in[10];
	out[11] = 2.0f * in[11];
	out[12] = in[12] - in[8];
	out[13] = in[13] - in[9];
	out[14] = in[14] - in[10];
	out[15] = in[15] - in[11];
}

void
sehle_vk_frame_write (SehleVkEngine *vk, const float *projection,
	const float *r_projection, const float *clip_plane)
{
	if (!vk || !vk->frame_mapped) return;
	SehleVkFrameParams *params = (SehleVkFrameParams *) vk->frame_mapped;
	clip_correct_mat4_f (params->projection, projection);
	inv_clip_correct_mat4_f (params->r_projection, r_projection);
	memcpy (params->clip_plane, clip_plane, 4 * sizeof (float));
}

void
sehle_vk_light_write (SehleVkEngine *vk, SehleRenderContext *ctx)
{
	if (!vk || !vk->light_mapped || !ctx) return;
	SehleVkLightParams *params = (SehleVkLightParams *) vk->light_mapped;
	memset (params, 0, sizeof (SehleVkLightParams));

	params->global_ambient[0] = ctx->global_ambient.r;
	params->global_ambient[1] = ctx->global_ambient.g;
	params->global_ambient[2] = ctx->global_ambient.b;

	unsigned int n = ctx->numlights;
	if (n > SEHLE_VK_MAX_LIGHTS) n = SEHLE_VK_MAX_LIGHTS;
	for (unsigned int i = 0; i < n; i++) {
		SehleLightInstance *light = ctx->lights[i];
		float *ambient = params->light_ambient[i];
		float *diffuse = params->light_diffuse[i];
		float *direct = params->light_direct[i];
		float *pos = params->light_pos[i];
		float *dir = params->light_dir[i];
		float *pattn = params->point_attn[i];
		float *sattn = params->spot_attn[i];

		ambient[0] = light->ambient.r; ambient[1] = light->ambient.g; ambient[2] = light->ambient.b;
		diffuse[0] = light->diffuse.r; diffuse[1] = light->diffuse.g; diffuse[2] = light->diffuse.b;
		direct[0] = light->direct.r; direct[1] = light->direct.g; direct[2] = light->direct.b;
		pos[0] = light->info.pos.x; pos[1] = light->info.pos.y; pos[2] = light->info.pos.z; pos[3] = light->info.pos.w;
		/* Light direction: l2w Z column -> eye space, negated. */
		EleaVec3f t, ld;
		elea_mat3x4f_get_col_vec (&t, &light->l2w, 2);
		elea_mat3x4f_transform_vec3 (&ld, &ctx->w2v, &t);
		ld = elea_vec3f_inv (ld);
		dir[0] = ld.x; dir[1] = ld.y; dir[2] = ld.z;
		pattn[0] = light->info.point_attn[0]; pattn[1] = light->info.point_attn[1];
		sattn[0] = light->info.spot_attn[0]; sattn[1] = light->info.spot_attn[1]; sattn[2] = light->info.spot_attn[2];
	}
	params->n_lights = (int) n;
}

/* ---------------------------------------------------------------------------
 * Flag -> Vulkan state translation
 */

static const VkCompareOp depth_ops[] = {
	VK_COMPARE_OP_LESS, VK_COMPARE_OP_LESS_OR_EQUAL, VK_COMPARE_OP_EQUAL,
	VK_COMPARE_OP_GREATER_OR_EQUAL, VK_COMPARE_OP_GREATER, VK_COMPARE_OP_NEVER,
	VK_COMPARE_OP_ALWAYS
};

static const VkBlendOp blend_ops[] = {
	VK_BLEND_OP_ADD, VK_BLEND_OP_SUBTRACT, VK_BLEND_OP_REVERSE_SUBTRACT,
	VK_BLEND_OP_MIN, VK_BLEND_OP_MAX
};

static const VkBlendFactor blend_factors[] = {
	VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_COLOR,
	VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR, VK_BLEND_FACTOR_DST_COLOR,
	VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR, VK_BLEND_FACTOR_SRC_ALPHA,
	VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_ALPHA,
	VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA
};

static VkFormat
attribute_format (unsigned int n_components)
{
	switch (n_components) {
	case 1: return VK_FORMAT_R32_SFLOAT;
	case 2: return VK_FORMAT_R32G32_SFLOAT;
	case 3: return VK_FORMAT_R32G32B32_SFLOAT;
	case 4: return VK_FORMAT_R32G32B32A32_SFLOAT;
	default: return VK_FORMAT_UNDEFINED;
	}
}

static void
fill_vertex_input (SehleVertexArray *va, VkVertexInputBindingDescription *bindings,
	VkVertexInputAttributeDescription *attributes, uint32_t *n_bindings, uint32_t *n_attributes)
{
	*n_bindings = 0;
	*n_attributes = 0;

	/* Sehle uses a single interleaved vertex buffer; all attributes share
	 * binding 0 (stride = the buffer stride in bytes), differing only in their
	 * per-attribute byte offset. */
	SehleVertexBuffer *vb = NULL;
	uint32_t stride = 0;
	for (unsigned int i = 0; i < SEHLE_NUM_VERTEX_BINDINGS; i++) {
		if (va->vbufs[i] && va->vbufs[i]->sizes[i]) {
			vb = va->vbufs[i];
			stride = va->vbufs[i]->buffer.stride * 4;
			break;
		}
	}
	if (!vb) return;

	bindings[0].binding = 0;
	bindings[0].stride = stride;
	bindings[0].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
	*n_bindings = 1;

	for (unsigned int i = 0; i < SEHLE_NUM_VERTEX_BINDINGS; i++) {
		if (!va->vbufs[i] || !va->vbufs[i]->sizes[i]) continue;
		attributes[*n_attributes].location = i;
		attributes[*n_attributes].binding = 0;
		attributes[*n_attributes].format = attribute_format (va->vbufs[i]->sizes[i]);
		attributes[*n_attributes].offset = va->vbufs[i]->offsets[i] * 4;
		(*n_attributes) += 1;
	}
}

static VkPipeline
create_graphics_pipeline (SehleVkEngine *vk, VkShaderModule vs, VkShaderModule fs,
	VkRenderPass render_pass, unsigned int flags, uint32_t topology,
	uint32_t color_attachment_count, VkPipelineLayout layout,
	VkVertexInputBindingDescription *bindings, uint32_t n_bindings,
	VkVertexInputAttributeDescription *attributes, uint32_t n_attributes)
{
	VkPipelineShaderStageCreateInfo stages[2];
	memset (stages, 0, sizeof (stages));
	stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
	stages[0].module = vs;
	stages[0].pName = "main";
	stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
	stages[1].module = fs;
	stages[1].pName = "main";

	VkPipelineVertexInputStateCreateInfo vertex_input;
	memset (&vertex_input, 0, sizeof (vertex_input));
	vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vertex_input.vertexBindingDescriptionCount = n_bindings;
	vertex_input.pVertexBindingDescriptions = bindings;
	vertex_input.vertexAttributeDescriptionCount = n_attributes;
	vertex_input.pVertexAttributeDescriptions = attributes;

	VkPipelineInputAssemblyStateCreateInfo input_assembly;
	memset (&input_assembly, 0, sizeof (input_assembly));
	input_assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	input_assembly.topology = topology;
	input_assembly.primitiveRestartEnable = VK_FALSE;

	VkPipelineViewportStateCreateInfo viewport_state;
	memset (&viewport_state, 0, sizeof (viewport_state));
	viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewport_state.viewportCount = 1;
	viewport_state.scissorCount = 1;

	VkPipelineRasterizationStateCreateInfo rasterizer;
	memset (&rasterizer, 0, sizeof (rasterizer));
	rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	rasterizer.depthClampEnable = VK_FALSE;
	rasterizer.rasterizerDiscardEnable = VK_FALSE;
	rasterizer.polygonMode = (flags & SEHLE_FILL) ? VK_POLYGON_MODE_FILL : VK_POLYGON_MODE_LINE;
	rasterizer.cullMode = (flags & SEHLE_CULL) ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
	rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
	/* Depth bias (shadow acne). Matches GL glPolygonOffset(1, 4): the slope
	 * factor mirrors GL's factor, the constant factor mirrors GL's units. */
	if (flags & SEHLE_DEPTH_BIAS) {
		rasterizer.depthBiasEnable = VK_TRUE;
		rasterizer.depthBiasConstantFactor = 4.0f;
		rasterizer.depthBiasSlopeFactor = 1.0f;
		rasterizer.depthBiasClamp = 0.0f;
	}
	rasterizer.lineWidth = 1.0f;

	VkPipelineMultisampleStateCreateInfo multisample;
	memset (&multisample, 0, sizeof (multisample));
	multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	VkPipelineDepthStencilStateCreateInfo depth_state;
	memset (&depth_state, 0, sizeof (depth_state));
	depth_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
	depth_state.depthTestEnable = (flags & SEHLE_DEPTH_TEST) ? VK_TRUE : VK_FALSE;
	depth_state.depthWriteEnable = (flags & SEHLE_DEPTH_WRITE) ? VK_TRUE : VK_FALSE;
	depth_state.depthCompareOp = depth_ops[(flags & SEHLE_DEPTH_MASK) >> SEHLE_DEPTH_SHIFT];
	depth_state.stencilTestEnable = VK_FALSE;

	VkPipelineColorBlendAttachmentState blend_attachment;
	memset (&blend_attachment, 0, sizeof (blend_attachment));
	blend_attachment.blendEnable = (flags & SEHLE_BLEND) ? VK_TRUE : VK_FALSE;
	blend_attachment.srcColorBlendFactor = blend_factors[(flags & SEHLE_BLEND_SRC_MASK) >> SEHLE_BLEND_SRC_SHIFT];
	blend_attachment.dstColorBlendFactor = blend_factors[(flags & SEHLE_BLEND_DST_MASK) >> SEHLE_BLEND_DST_SHIFT];
	blend_attachment.colorBlendOp = blend_ops[(flags & SEHLE_BLEND_EQ_MASK) >> SEHLE_BLEND_EQ_SHIFT];
	blend_attachment.srcAlphaBlendFactor = blend_attachment.srcColorBlendFactor;
	blend_attachment.dstAlphaBlendFactor = blend_attachment.dstColorBlendFactor;
	blend_attachment.alphaBlendOp = blend_attachment.colorBlendOp;
	VkColorComponentFlags color_mask = (flags & SEHLE_COLOR_WRITE)
		? (VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT)
		: 0;
	blend_attachment.colorWriteMask = color_mask;

	/* One identical blend state per color attachment of the render pass (an
	 * MRT target such as the deferred GBuffer has 3). A depth-only render pass
	 * (shadow map) has 0 color attachments, so attachmentCount must be 0 to
	 * match the subpass (VUID-VkPipelineColorBlendStateCreateInfo-
	 * attachmentCount-01346); the depth fragment keeps only its alpha-discard
	 * and no color output there. */
	uint32_t n_attachments = color_attachment_count;
	if (n_attachments > SEHLE_VK_MAX_COLOR_ATTACHMENTS) n_attachments = SEHLE_VK_MAX_COLOR_ATTACHMENTS;
	VkPipelineColorBlendAttachmentState blend_attachments[SEHLE_VK_MAX_COLOR_ATTACHMENTS];
	for (uint32_t i = 0; i < n_attachments; i++) blend_attachments[i] = blend_attachment;

	VkPipelineColorBlendStateCreateInfo blend_state;
	memset (&blend_state, 0, sizeof (blend_state));
	blend_state.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	blend_state.attachmentCount = n_attachments;
	blend_state.pAttachments = n_attachments ? blend_attachments : NULL;

	VkDynamicState dynamic_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo dynamic_state;
	memset (&dynamic_state, 0, sizeof (dynamic_state));
	dynamic_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dynamic_state.dynamicStateCount = 2;
	dynamic_state.pDynamicStates = dynamic_states;

	VkGraphicsPipelineCreateInfo info;
	memset (&info, 0, sizeof (info));
	info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	info.stageCount = 2;
	info.pStages = stages;
	info.pVertexInputState = &vertex_input;
	info.pInputAssemblyState = &input_assembly;
	info.pViewportState = &viewport_state;
	info.pRasterizationState = &rasterizer;
	info.pMultisampleState = &multisample;
	info.pDepthStencilState = &depth_state;
	info.pColorBlendState = &blend_state;
	info.pDynamicState = &dynamic_state;
	info.layout = layout;
	info.renderPass = render_pass;
	info.subpass = 0;

	VkPipeline pipeline;
	VkResult result = vkCreateGraphicsPipelines (vk->device, VK_NULL_HANDLE, 1, &info, NULL, &pipeline);
	if (result != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateGraphicsPipelines failed: %d\n", (int) result);
		return VK_NULL_HANDLE;
	}
	return pipeline;
}

static unsigned int
vertex_input_equal (const PipelineEntry *e,
	const VkVertexInputBindingDescription *bindings, uint32_t n_bindings,
	const VkVertexInputAttributeDescription *attributes, uint32_t n_attributes)
{
	if (e->n_bindings != n_bindings || e->n_attributes != n_attributes) return 0;
	for (uint32_t i = 0; i < n_bindings; i++) {
		if (e->bindings[i].binding != bindings[i].binding ||
			e->bindings[i].stride != bindings[i].stride ||
			e->bindings[i].inputRate != bindings[i].inputRate) return 0;
	}
	for (uint32_t i = 0; i < n_attributes; i++) {
		if (e->attributes[i].location != attributes[i].location ||
			e->attributes[i].binding != attributes[i].binding ||
			e->attributes[i].format != attributes[i].format ||
			e->attributes[i].offset != attributes[i].offset) return 0;
	}
	return 1;
}

VkPipeline
sehle_vk_pipeline_get (SehleVkEngine *vk, SehleProgram *prog,
	SehleVertexArray *va, VkRenderPass render_pass, unsigned int flags,
	uint32_t color_attachment_count)
{
	/* Ensure the program (and therefore its shader modules) is built. */
	if (prog && !sehle_resource_is_ready (&prog->resource)) {
		sehle_resource_build (&prog->resource);
	}

	/* Resolve the shader modules from the program's single vs + fs. */
	VkShaderModule vs = VK_NULL_HANDLE;
	VkShaderModule fs = VK_NULL_HANDLE;
	for (unsigned int i = 0; i < prog->shaders.size; i++) {
		SehleShader *shader = (SehleShader *) prog->shaders.objects[i];
		if (!shader->vk) return VK_NULL_HANDLE;
		if (shader->shader_type == SEHLE_SHADER_VERTEX) vs = sehle_vk_shader_module (shader->vk);
		else if (shader->shader_type == SEHLE_SHADER_FRAGMENT) fs = sehle_vk_shader_module (shader->vk);
	}
	if (vs == VK_NULL_HANDLE || fs == VK_NULL_HANDLE) return VK_NULL_HANDLE;

	uint32_t topology = (flags & SEHLE_FILL) ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST : VK_PRIMITIVE_TOPOLOGY_LINE_LIST;

	VkVertexInputBindingDescription bindings[SEHLE_NUM_VERTEX_BINDINGS];
	VkVertexInputAttributeDescription attributes[SEHLE_NUM_VERTEX_BINDINGS];
	uint32_t n_bindings = 0, n_attributes = 0;
	fill_vertex_input (va, bindings, attributes, &n_bindings, &n_attributes);

	/* Look up an existing pipeline. */
	SehleVkPipelineCache *cache = (SehleVkPipelineCache *) vk->pipeline_cache;
	for (uint32_t i = 0; i < cache->n_entries; i++) {
		PipelineEntry *e = &cache->entries[i];
		if (e->vs == vs && e->fs == fs && e->render_pass == render_pass &&
			e->flags == flags && e->topology == topology &&
			e->color_attachment_count == color_attachment_count &&
			vertex_input_equal (e, bindings, n_bindings, attributes, n_attributes)) {
			return e->pipeline;
		}
	}

	VkPipelineLayout layout = sehle_vk_program_is_light (prog) ? vk->light_pipeline_layout : vk->pipeline_layout;
	VkPipeline pipeline = create_graphics_pipeline (vk, vs, fs, render_pass, flags, topology,
		color_attachment_count, layout, bindings, n_bindings, attributes, n_attributes);
	if (pipeline == VK_NULL_HANDLE) return VK_NULL_HANDLE;

	if (cache->n_entries >= cache->allocated) {
		cache->allocated = cache->allocated ? cache->allocated * 2 : 8;
		cache->entries = (PipelineEntry *) realloc (cache->entries, cache->allocated * sizeof (PipelineEntry));
	}
	PipelineEntry *e = &cache->entries[cache->n_entries++];
	e->pipeline = pipeline;
	e->vs = vs;
	e->fs = fs;
	e->render_pass = render_pass;
	e->flags = flags;
	e->topology = topology;
	e->color_attachment_count = color_attachment_count;
	e->n_bindings = n_bindings;
	e->n_attributes = n_attributes;
	memcpy (e->bindings, bindings, n_bindings * sizeof (VkVertexInputBindingDescription));
	memcpy (e->attributes, attributes, n_attributes * sizeof (VkVertexInputAttributeDescription));
	return pipeline;
}
static unsigned int
program_family (SehleProgram *prog)
{
	const char *id = prog->resource.id ? (const char *) prog->resource.id : "";
	if (strstr (id, "Sehle::DNSProgram")) return 1;
	if (strstr (id, "Sehle::ControlProgram")) return 2;
	if (strstr (id, "Sehle::DepthProgram")) return 3;
	if (strstr (id, "Sehle::LightVolume")) return 5;
	if (strstr (id, "Sehle::Light_")) return 4;
	if (strstr (id, "Sehle::Occlusion")) return 6;
	if (strstr (id, "Sehle::Mirror")) return 7;
	if (strstr (id, "Sehle::OverlayProgram")) return 8;
	return 0;
}

unsigned int
sehle_vk_program_is_light (SehleProgram *prog)
{
	return program_family (prog) == 4;
}

unsigned int
sehle_vk_uniform_resolve (SehleProgram *prog, const char *name, unsigned int *tier,
	unsigned int *offset, unsigned int *components, unsigned int *stride)
{
	unsigned int family = program_family (prog);
	if (components) *components = 0;
	if (stride) *stride = 0;

	if (!name) return 0;

	/* Deferred light program: per-light SehleParams push constants. The light
	 * program shares uniform *names* with the DNS material (light_pos/ambient/
	 * diffuse/point_attn/spot_attn) but they live in a different (push-constant)
	 * block, so resolve them before the material mappings below. */
	if (family == 4) {
		if (!strcmp (name, "l2w_w2v_projection")) {
			*tier = SEHLE_VK_UNIFORM_LIGHT_APPLY | SEHLE_VK_UNIFORM_CLIP_CORRECT;
			*offset = SEHLE_VK_LIGHT_APPLY_OFFSET_L2W_W2V_PROJECTION; return 1;
		}
		if (!strcmp (name, "map_rprojection")) {
			/* NOTE: no INV_CLIP here. map_rprojection = rproj * map already
			 * maps window/texture coords + [0,1] depth to GL NDC, so it must
			 * not be clip-corrected again (the map does the 2*depth-1 and the
			 * y-convention handling). */
			*tier = SEHLE_VK_UNIFORM_LIGHT_APPLY;
			*offset = SEHLE_VK_LIGHT_APPLY_OFFSET_MAP_RPROJECTION; return 1;
		}
		if (!strcmp (name, "viewportinv")) {
			*tier = SEHLE_VK_UNIFORM_LIGHT_APPLY; *offset = SEHLE_VK_LIGHT_APPLY_OFFSET_VIEWPORTINV;
			*components = 4; *stride = 4; return 1;
		}
		if (!strcmp (name, "light_pos")) {
			*tier = SEHLE_VK_UNIFORM_LIGHT_APPLY; *offset = SEHLE_VK_LIGHT_APPLY_OFFSET_LIGHT_POS;
			*components = 4; *stride = 4; return 1;
		}
		if (!strcmp (name, "lightdir")) {
			*tier = SEHLE_VK_UNIFORM_LIGHT_APPLY; *offset = SEHLE_VK_LIGHT_APPLY_OFFSET_LIGHT_DIR;
			*components = 3; *stride = 4; return 1;
		}
		if (!strcmp (name, "ambient")) {
			*tier = SEHLE_VK_UNIFORM_LIGHT_APPLY; *offset = SEHLE_VK_LIGHT_APPLY_OFFSET_AMBIENT;
			*components = 3; *stride = 4; return 1;
		}
		if (!strcmp (name, "diffuse")) {
			*tier = SEHLE_VK_UNIFORM_LIGHT_APPLY; *offset = SEHLE_VK_LIGHT_APPLY_OFFSET_DIFFUSE;
			*components = 3; *stride = 4; return 1;
		}
		if (!strcmp (name, "direct")) {
			*tier = SEHLE_VK_UNIFORM_LIGHT_APPLY; *offset = SEHLE_VK_LIGHT_APPLY_OFFSET_DIRECT;
			*components = 3; *stride = 4; return 1;
		}
		if (!strcmp (name, "point_attn")) {
			*tier = SEHLE_VK_UNIFORM_LIGHT_APPLY; *offset = SEHLE_VK_LIGHT_APPLY_OFFSET_POINT_ATTN;
			*components = 3; *stride = 4; return 1;
		}
		if (!strcmp (name, "spot_attn")) {
			*tier = SEHLE_VK_UNIFORM_LIGHT_APPLY; *offset = SEHLE_VK_LIGHT_APPLY_OFFSET_SPOT_ATTN;
			*components = 3; *stride = 4; return 1;
		}
		if (!strcmp (name, "eye2shadow")) {
			/* Per-light shadow lookup matrices (already in shadow clip space, no
			 * clip correction). Written as a mat4 array via setUniformMatrix4fv. */
			*tier = SEHLE_VK_UNIFORM_LIGHT_APPLY; *offset = SEHLE_VK_LIGHT_APPLY_OFFSET_EYE2SHADOW; return 1;
		}
		if (!strcmp (name, "splits")) {
			/* Cascade split depths: contiguous floats (std430 scalar array) in the
			 * push block. stride 1 = one float per element. */
			*tier = SEHLE_VK_UNIFORM_LIGHT_APPLY; *offset = SEHLE_VK_LIGHT_APPLY_OFFSET_SPLITS;
			*components = 1; *stride = 1; return 1;
		}
		/* shadowSampler/densitySampler are written into the light descriptor set
		 * directly (see sehle_vk_light_set_sampler); the setUniform1i call is a
		 * no-op under Vulkan. */
		return 0;
	}

	/* Ambien-occlusion program: reads the gbuffer depth (sampled from the
	 * material descriptor set) and reconstructs eye space; its ellipse params
	 * live in the occlusion material push block. o2v_projection/o2v are handled
	 * by the generic per-object mappings below. */
	if (family == 6) {
		if (!strcmp (name, "viewportinv")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_OCCLUSION_OFFSET_VIEWPORTINV;
			*components = 4; *stride = 4; return 1;
		}
		if (!strcmp (name, "map_rprojection")) {
			/* Same note as the light pass: rproj * map already maps window +
			 * [0,1] depth to GL NDC, so no clip correction. */
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_OCCLUSION_OFFSET_MAP_RPROJECTION; return 1;
		}
		if (!strcmp (name, "radius")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_OCCLUSION_OFFSET_RADIUS;
			*components = 1; *stride = 1; return 1;
		}
		if (!strcmp (name, "inner_radius")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_OCCLUSION_OFFSET_INNER_RADIUS;
			*components = 1; *stride = 1; return 1;
		}
		if (!strcmp (name, "strength")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_OCCLUSION_OFFSET_STRENGTH;
			*components = 1; *stride = 1; return 1;
		}
		if (!strcmp (name, "depthSampler")) {
			*tier = SEHLE_VK_UNIFORM_SAMPLER; *offset = SEHLE_VK_BINDING_SAMPLER_BASE; return 1;
		}
		/* Fall through for o2v / o2v_projection: the occlusion program shares
		 * the standard per-object transform prefix, resolved by the generic
		 * mappings below (PUSH @0 / @64). */
	}

	/* Mirror program (family 7): reads the reflected scene from the material
	 * descriptor set and multiplies it onto the surface tint; the reflection UV
	 * transform and tint live in the mirror material push block. o2v_projection
	 * is handled by the generic per-object mapping below. */
	if (family == 7) {
		if (!strcmp (name, "o2v_projection_reflection")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_MIRROR_OFFSET_O2V_PROJECTION_REFLECTION; return 1;
		}
		if (!strcmp (name, "mirror_color")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_MIRROR_OFFSET_COLOR;
			*components = 4; *stride = 4; return 1;
		}
		if (!strcmp (name, "has_reflection")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_MIRROR_OFFSET_HAS_REFLECTION;
			*components = 1; *stride = 1; return 1;
		}
		if (!strcmp (name, "reflection_sampler")) {
			*tier = SEHLE_VK_UNIFORM_SAMPLER; *offset = SEHLE_VK_BINDING_SAMPLER_BASE; return 1;
		}
		/* Fall through for o2v / o2v_projection (generic per-object mappings). */
	}

	/* Overlay/UI program (family 8): no projection, no material set; the vertex
	 * stage transforms NDC positions (vertex_transform/tex_transform/depth) and
	 * the fragment stage tints (primary/secondary/lwmax/gamma) from the shared
	 * push buffer. `tex` samples binding 3 (the color sampler slot). */
	if (family == 8) {
		if (!strcmp (name, "vertex_transform")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_OVERLAY_OFFSET_VERTEX_TRANSFORM;
			*components = 4; *stride = 4; return 1;
		}
		if (!strcmp (name, "tex_transform")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_OVERLAY_OFFSET_TEX_TRANSFORM;
			*components = 4; *stride = 4; return 1;
		}
		if (!strcmp (name, "depth")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_OVERLAY_OFFSET_DEPTH;
			*components = 1; *stride = 1; return 1;
		}
		if (!strcmp (name, "primary")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_OVERLAY_OFFSET_PRIMARY;
			*components = 4; *stride = 4; return 1;
		}
		if (!strcmp (name, "secondary")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_OVERLAY_OFFSET_SECONDARY;
			*components = 4; *stride = 4; return 1;
		}
		if (!strcmp (name, "lwmax")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_OVERLAY_OFFSET_LWMAX;
			*components = 1; *stride = 1; return 1;
		}
		if (!strcmp (name, "gamma")) {
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_OVERLAY_OFFSET_GAMMA;
			*components = 1; *stride = 1; return 1;
		}
		if (!strcmp (name, "tex")) {
			*tier = SEHLE_VK_UNIFORM_SAMPLER; *offset = SEHLE_VK_BINDING_SAMPLER_BASE; return 1;
		}
		return 0;
	}

	/* Samplers. */
	if (!strcmp (name, "colorSampler") || !strcmp (name, "color_sampler")) {
		*tier = SEHLE_VK_UNIFORM_SAMPLER; *offset = SEHLE_VK_BINDING_SAMPLER_BASE; return 1;
	}
	if (!strcmp (name, "normalSampler")) { *tier = SEHLE_VK_UNIFORM_SAMPLER; *offset = SEHLE_VK_BINDING_SAMPLER_BASE + 1; return 1; }
	if (!strcmp (name, "specularSampler")) { *tier = SEHLE_VK_UNIFORM_SAMPLER; *offset = SEHLE_VK_BINDING_SAMPLER_BASE + 2; return 1; }
	if (!strcmp (name, "ambientSampler")) { *tier = SEHLE_VK_UNIFORM_SAMPLER; *offset = SEHLE_VK_BINDING_SAMPLER_BASE + 3; return 1; }

	/* Per-object push transforms. */
	if (!strcmp (name, "o2v_projection")) { *tier = SEHLE_VK_UNIFORM_PUSH | SEHLE_VK_UNIFORM_CLIP_CORRECT; *offset = SEHLE_VK_PUSH_OFFSET_O2V_PROJECTION; return 1; }
	if (!strcmp (name, "o2v")) { *tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_PUSH_OFFSET_O2V; return 1; }

	/* Per-frame UBO. */
	if (!strcmp (name, "projection")) { *tier = SEHLE_VK_UNIFORM_FRAME | SEHLE_VK_UNIFORM_CLIP_CORRECT; *offset = SEHLE_VK_FRAME_OFFSET_PROJECTION; return 1; }
	if (!strcmp (name, "r_projection")) { *tier = SEHLE_VK_UNIFORM_FRAME | SEHLE_VK_UNIFORM_INV_CLIP; *offset = SEHLE_VK_FRAME_OFFSET_R_PROJECTION; return 1; }
	if (!strcmp (name, "clip_plane")) { *tier = SEHLE_VK_UNIFORM_FRAME; *offset = SEHLE_VK_FRAME_OFFSET_CLIP_PLANE; return 1; }

	/* Per-object dynamic UBO (reserved; not written by the writer yet). */
	if (!strcmp (name, "as2s")) { *tier = SEHLE_VK_UNIFORM_OBJECT; *offset = 0; return 1; }
	if (!strcmp (name, "o2v_array")) { *tier = SEHLE_VK_UNIFORM_OBJECT; *offset = SEHLE_VK_NUM_BONES * 64; return 1; }

	/* Per-frame light UBO. */
	if (!strcmp (name, "global_ambient")) { *tier = SEHLE_VK_UNIFORM_LIGHT; *offset = SEHLE_VK_LIGHT_OFFSET_GLOBAL_AMBIENT; *components = 3; *stride = 4; return 1; }
	if (!strcmp (name, "light_ambient")) { *tier = SEHLE_VK_UNIFORM_LIGHT; *offset = SEHLE_VK_LIGHT_OFFSET_AMBIENT; *components = 3; *stride = 4; return 1; }
	if (!strcmp (name, "light_diffuse")) { *tier = SEHLE_VK_UNIFORM_LIGHT; *offset = SEHLE_VK_LIGHT_OFFSET_DIFFUSE; *components = 3; *stride = 4; return 1; }
	if (!strcmp (name, "light_direct")) { *tier = SEHLE_VK_UNIFORM_LIGHT; *offset = SEHLE_VK_LIGHT_OFFSET_DIRECT; *components = 3; *stride = 4; return 1; }
	if (!strcmp (name, "light_pos")) { *tier = SEHLE_VK_UNIFORM_LIGHT; *offset = SEHLE_VK_LIGHT_OFFSET_POS; *components = 4; *stride = 4; return 1; }
	if (!strcmp (name, "light_dir")) { *tier = SEHLE_VK_UNIFORM_LIGHT; *offset = SEHLE_VK_LIGHT_OFFSET_DIR; *components = 3; *stride = 4; return 1; }
	if (!strcmp (name, "point_attn")) { *tier = SEHLE_VK_UNIFORM_LIGHT; *offset = SEHLE_VK_LIGHT_OFFSET_POINT_ATTN; *components = 2; *stride = 4; return 1; }
	if (!strcmp (name, "spot_attn")) { *tier = SEHLE_VK_UNIFORM_LIGHT; *offset = SEHLE_VK_LIGHT_OFFSET_SPOT_ATTN; *components = 3; *stride = 4; return 1; }
	if (!strcmp (name, "n_lights")) { *tier = SEHLE_VK_UNIFORM_LIGHT; *offset = SEHLE_VK_LIGHT_OFFSET_N_LIGHTS; *components = 1; *stride = 1; return 1; }

	/* Material push constants. */
	if (!strcmp (name, "diffuse")) { *tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_PUSH_OFFSET_MATERIAL + 0; *components = 4; *stride = 4; return 1; }
	if (!strcmp (name, "opacity")) { *tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_PUSH_OFFSET_MATERIAL + 16; *components = 1; *stride = 1; return 1; }
	if (!strcmp (name, "specular")) { *tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_PUSH_OFFSET_MATERIAL + 32; *components = 4; *stride = 4; return 1; }
	if (!strcmp (name, "shininess")) { *tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_PUSH_OFFSET_MATERIAL + 16; *components = 1; *stride = 1; return 1; }
	if (!strcmp (name, "ambient")) {
		if (family == 2) { /* Control: vec4 ambient (simple lighting). */
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_PUSH_OFFSET_MATERIAL + 32; *components = 4; *stride = 4;
		} else { /* DNS: scalar ambient factor. */
			*tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_PUSH_OFFSET_MATERIAL + 48; *components = 1; *stride = 1;
		}
		return 1;
	}
	if (!strcmp (name, "light_direction")) { *tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_PUSH_OFFSET_MATERIAL + 48; *components = 3; *stride = 4; return 1; }
	if (!strcmp (name, "light_color")) { *tier = SEHLE_VK_UNIFORM_PUSH; *offset = SEHLE_VK_PUSH_OFFSET_MATERIAL + 112; *components = 4; *stride = 4; return 1; }

	return 0;
}
