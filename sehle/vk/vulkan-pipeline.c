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

#include <sehle/vk/vulkan-pipeline.h>
#include <sehle/vk/vulkan-shader.h>

typedef struct _PipelineEntry {
	VkPipeline pipeline;
	VkShaderModule vs;
	VkShaderModule fs;
	VkRenderPass render_pass;
	uint32_t flags;
	uint32_t topology;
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

static void
per_frame_buffer_destroy (SehleVkEngine *vk)
{
	if (vk->per_frame_buffer != VK_NULL_HANDLE) vkDestroyBuffer (vk->device, vk->per_frame_buffer, NULL);
	if (vk->per_frame_memory != VK_NULL_HANDLE) vkFreeMemory (vk->device, vk->per_frame_memory, NULL);
	vk->per_frame_buffer = VK_NULL_HANDLE;
	vk->per_frame_memory = VK_NULL_HANDLE;
	vk->per_frame_mapped = NULL;
}

unsigned int
sehle_vk_pipeline_layouts_create (SehleVkEngine *vk)
{
	/* Descriptor set layout: binding 0 = per-frame UBO, bindings 1..N = samplers. */
	VkDescriptorSetLayoutBinding bindings[1 + SEHLE_VK_NUM_SAMPLER_BINDINGS];
	memset (bindings, 0, sizeof (bindings));

	bindings[0].binding = 0;
	bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	bindings[0].descriptorCount = 1;
	bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

	for (uint32_t i = 1; i <= SEHLE_VK_NUM_SAMPLER_BINDINGS; i++) {
		bindings[i].binding = i;
		bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		bindings[i].descriptorCount = 1;
		bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	}

	VkDescriptorSetLayoutCreateInfo set_info;
	memset (&set_info, 0, sizeof (set_info));
	set_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	set_info.bindingCount = 1 + SEHLE_VK_NUM_SAMPLER_BINDINGS;
	set_info.pBindings = bindings;

	if (vkCreateDescriptorSetLayout (vk->device, &set_info, NULL, &vk->descriptor_set_layout) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateDescriptorSetLayout failed\n");
		return 0;
	}

	VkPushConstantRange push_range;
	push_range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	push_range.offset = 0;
	/* Use the device's max push-constant size (128 bytes guaranteed min).
	 * Material data that needs more (the deferred FORWARD light block) is
	 * deferred to Phase 6. */
	uint32_t max_push = vk->device_properties.limits.maxPushConstantsSize;
	if (max_push > SEHLE_VK_PUSH_CONSTANT_SIZE) max_push = SEHLE_VK_PUSH_CONSTANT_SIZE;
	if (max_push < 128) max_push = 128;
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

	/* Per-frame UBO (host-visible, persistent). */
	VkBufferCreateInfo buf_info;
	memset (&buf_info, 0, sizeof (buf_info));
	buf_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	buf_info.size = sizeof (SehleVkPerFrame);
	buf_info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
	buf_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

	if (vkCreateBuffer (vk->device, &buf_info, NULL, &vk->per_frame_buffer) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkCreateBuffer (per-frame) failed\n");
		return 0;
	}

	VkMemoryRequirements reqs;
	vkGetBufferMemoryRequirements (vk->device, vk->per_frame_buffer, &reqs);
	uint32_t idx = find_memory_type (vk, reqs.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
	if (idx == UINT32_MAX) {
		fprintf (stderr, "SehleVulkan: no host-visible memory for per-frame UBO\n");
		per_frame_buffer_destroy (vk);
		return 0;
	}

	VkMemoryAllocateInfo alloc_info;
	memset (&alloc_info, 0, sizeof (alloc_info));
	alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	alloc_info.allocationSize = reqs.size;
	alloc_info.memoryTypeIndex = idx;
	if (vkAllocateMemory (vk->device, &alloc_info, NULL, &vk->per_frame_memory) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkAllocateMemory (per-frame) failed\n");
		per_frame_buffer_destroy (vk);
		return 0;
	}
	vkBindBufferMemory (vk->device, vk->per_frame_buffer, vk->per_frame_memory, 0);
	if (vkMapMemory (vk->device, vk->per_frame_memory, 0, sizeof (SehleVkPerFrame), 0, &vk->per_frame_mapped) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkMapMemory (per-frame) failed\n");
		per_frame_buffer_destroy (vk);
		return 0;
	}

	/* Allocate the shared descriptor set and bind the UBO. */
	VkDescriptorSetAllocateInfo set_alloc;
	memset (&set_alloc, 0, sizeof (set_alloc));
	set_alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	set_alloc.descriptorPool = vk->descriptor_pool;
	set_alloc.descriptorSetCount = 1;
	set_alloc.pSetLayouts = &vk->descriptor_set_layout;
	if (vkAllocateDescriptorSets (vk->device, &set_alloc, &vk->per_frame_set) != VK_SUCCESS) {
		fprintf (stderr, "SehleVulkan: vkAllocateDescriptorSets (per-frame) failed\n");
		per_frame_buffer_destroy (vk);
		return 0;
	}

	VkDescriptorBufferInfo buf_binding;
	buf_binding.buffer = vk->per_frame_buffer;
	buf_binding.offset = 0;
	buf_binding.range = sizeof (SehleVkPerFrame);

	VkWriteDescriptorSet write;
	memset (&write, 0, sizeof (write));
	write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	write.dstSet = vk->per_frame_set;
	write.dstBinding = 0;
	write.dstArrayElement = 0;
	write.descriptorCount = 1;
	write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
	write.pBufferInfo = &buf_binding;
	vkUpdateDescriptorSets (vk->device, 1, &write, 0, NULL);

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
	if (vk->per_frame_set != VK_NULL_HANDLE) {
		vkFreeDescriptorSets (vk->device, vk->descriptor_pool, 1, &vk->per_frame_set);
		vk->per_frame_set = VK_NULL_HANDLE;
	}
	per_frame_buffer_destroy (vk);
	if (vk->pipeline_layout != VK_NULL_HANDLE) {
		vkDestroyPipelineLayout (vk->device, vk->pipeline_layout, NULL);
		vk->pipeline_layout = VK_NULL_HANDLE;
	}
	if (vk->descriptor_set_layout != VK_NULL_HANDLE) {
		vkDestroyDescriptorSetLayout (vk->device, vk->descriptor_set_layout, NULL);
		vk->descriptor_set_layout = VK_NULL_HANDLE;
	}
}

float *
sehle_vk_per_frame_mapped (SehleVkEngine *vk)
{
	return (float *) vk->per_frame_mapped;
}

const SehleVkPerFrame *
sehle_vk_per_frame_data (SehleVkEngine *vk)
{
	return (const SehleVkPerFrame *) vk->per_frame_mapped;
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

	VkPipelineColorBlendStateCreateInfo blend_state;
	memset (&blend_state, 0, sizeof (blend_state));
	blend_state.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	blend_state.attachmentCount = 1;
	blend_state.pAttachments = &blend_attachment;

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
	info.layout = vk->pipeline_layout;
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
	SehleVertexArray *va, VkRenderPass render_pass, unsigned int flags)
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
			vertex_input_equal (e, bindings, n_bindings, attributes, n_attributes)) {
			return e->pipeline;
		}
	}

	VkPipeline pipeline = create_graphics_pipeline (vk, vs, fs, render_pass, flags, topology,
		bindings, n_bindings, attributes, n_attributes);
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
	e->n_bindings = n_bindings;
	e->n_attributes = n_attributes;
	memcpy (e->bindings, bindings, n_bindings * sizeof (VkVertexInputBindingDescription));
	memcpy (e->attributes, attributes, n_attributes * sizeof (VkVertexInputAttributeDescription));
	return pipeline;
}
unsigned int
sehle_vk_uniform_resolve (const char *name, unsigned int *kind, unsigned int *offset)
{
	static const struct {
		const char *name;
		unsigned int kind;
		unsigned int offset;
	} table[] = {
		/* Per-frame UBO (float offsets). o2v_projection and projection carry GL
		 * clip-space Y/Z and must be remapped to Vulkan at upload. */
		{ "o2v_projection", SEHLE_VK_UNIFORM_PER_FRAME | SEHLE_VK_UNIFORM_CLIP_CORRECT, SEHLE_VK_PF_OFFSET_O2V_PROJECTION },
		{ "o2v",            SEHLE_VK_UNIFORM_PER_FRAME, SEHLE_VK_PF_OFFSET_O2V },
		{ "projection",     SEHLE_VK_UNIFORM_PER_FRAME | SEHLE_VK_UNIFORM_CLIP_CORRECT, SEHLE_VK_PF_OFFSET_PROJECTION },
		{ "clip_plane",     SEHLE_VK_UNIFORM_PER_FRAME, SEHLE_VK_PF_OFFSET_CLIP_PLANE },
		{ "as2s",           SEHLE_VK_UNIFORM_PER_FRAME, SEHLE_VK_PF_OFFSET_AS2S },
		/* Material push constants (byte offsets; control variant, std430). */
		{ "diffuse",        SEHLE_VK_UNIFORM_PUSH, 0 },
		{ "opacity",        SEHLE_VK_UNIFORM_PUSH, 16 },
		{ "ambient",        SEHLE_VK_UNIFORM_PUSH, 32 },
		{ "light_direction", SEHLE_VK_UNIFORM_PUSH, 48 },
		{ "light_color",    SEHLE_VK_UNIFORM_PUSH, 112 },
		/* Samplers (binding indices). */
		{ "colorSampler",   SEHLE_VK_UNIFORM_SAMPLER, 1 },
		{ "normalSampler",  SEHLE_VK_UNIFORM_SAMPLER, 2 },
		{ "specularSampler", SEHLE_VK_UNIFORM_SAMPLER, 3 },
		{ "ambientSampler", SEHLE_VK_UNIFORM_SAMPLER, 4 },
	};

	for (unsigned int i = 0; i < sizeof (table) / sizeof (table[0]); i++) {
		if (name && strcmp (name, table[i].name) == 0) {
			*kind = table[i].kind;
			*offset = table[i].offset;
			return 1;
		}
	}
	return 0;
}
