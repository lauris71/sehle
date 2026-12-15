//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sehle/engine.h>
#include <sehle/program.h>
#include <sehle/render-target.h>
#include <sehle/vertex-array.h>
#include <sehle/vertex-buffer.h>
#include <sehle/index-buffer.h>
#include <sehle/buffer.h>
#include <sehle/render-state.h>

#include <sehle/vk/vulkan-record.h>
#include <sehle/vk/vulkan-render-target.h>
#include <sehle/vk/vulkan-pipeline.h>
#include <sehle/vk/vulkan-buffer.h>

void
sehle_vk_frame_begin (SehleVkEngine *vk, SehleRenderTarget *tgt,
	unsigned int clear_depth, unsigned int clear_color, const float *rgba)
{
	if (!vk || !tgt) return;

	/* Ensure the target (render pass + framebuffer) is built. */
	if (!sehle_resource_is_ready (&tgt->resource)) {
		sehle_resource_build (&tgt->resource);
	}
	if (tgt->vk == NULL) return;

	VkRenderPass render_pass = sehle_vk_render_target_pass (tgt->vk);
	VkFramebuffer framebuffer = sehle_vk_render_target_framebuffer (tgt->vk);
	if (render_pass == VK_NULL_HANDLE || framebuffer == VK_NULL_HANDLE) return;

	VkCommandBuffer cmd = vk->command_buffers[0];

	VkCommandBufferBeginInfo begin;
	memset (&begin, 0, sizeof (begin));
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkResetCommandBuffer (cmd, 0);
	vkBeginCommandBuffer (cmd, &begin);

	/* Color attachments (always CLEAR-loaded) plus an optional depth clear. The
	 * clear-value array is indexed by attachment index: colors first, then
	 * depth. */
	VkClearValue clears[SEHLE_VK_MAX_COLOR_ATTACHMENTS + 1];
	uint32_t n_clears = 0;
	unsigned int n_colors = sehle_vk_render_target_n_colors (tgt->vk);
	for (unsigned int i = 0; i < n_colors; i++) {
		if (clear_color) {
			clears[n_clears].color.float32[0] = rgba[0];
			clears[n_clears].color.float32[1] = rgba[1];
			clears[n_clears].color.float32[2] = rgba[2];
			clears[n_clears].color.float32[3] = rgba[3];
		}
		n_clears += 1;
	}
	if (clear_depth && sehle_vk_render_target_has_depth (tgt->vk)) {
		clears[n_clears].depthStencil.depth = 1.0f;
		clears[n_clears].depthStencil.stencil = 0;
		n_clears += 1;
	}

	VkRenderPassBeginInfo rpbegin;
	memset (&rpbegin, 0, sizeof (rpbegin));
	rpbegin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	rpbegin.renderPass = render_pass;
	rpbegin.framebuffer = framebuffer;
	rpbegin.renderArea.offset.x = 0;
	rpbegin.renderArea.offset.y = 0;
	rpbegin.renderArea.extent.width = tgt->width;
	rpbegin.renderArea.extent.height = tgt->height;
	rpbegin.clearValueCount = n_clears;
	rpbegin.pClearValues = clears;

	vkCmdBeginRenderPass (cmd, &rpbegin, VK_SUBPASS_CONTENTS_INLINE);

	vk->command = cmd;
	vk->current_render_pass = render_pass;
	vk->current_framebuffer = framebuffer;
	vk->framebuffer_width = tgt->width;
	vk->framebuffer_height = tgt->height;
	vk->color_attachment_count = sehle_vk_render_target_n_colors (tgt->vk);
	vk->in_render_pass = 1;
	vk->push_size = 0;
	/* Non-material draws fall back to the engine global set. */
	vk->current_material_set = vk->global_set;
}

void
sehle_vk_frame_end (SehleVkEngine *vk)
{
	if (!vk || !vk->in_render_pass || vk->command == VK_NULL_HANDLE) return;
	VkCommandBuffer cmd = vk->command;

	vkCmdEndRenderPass (cmd);
	vkEndCommandBuffer (cmd);

	VkSubmitInfo submit;
	memset (&submit, 0, sizeof (submit));
	submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submit.commandBufferCount = 1;
	submit.pCommandBuffers = &cmd;

	VkFenceCreateInfo fence_info;
	memset (&fence_info, 0, sizeof (fence_info));
	fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	VkFence fence;
	vkCreateFence (vk->device, &fence_info, NULL, &fence);
	vkQueueSubmit (vk->graphics_queue, 1, &submit, fence);
	vkWaitForFences (vk->device, 1, &fence, VK_TRUE, UINT64_MAX);
	vkDestroyFence (vk->device, fence, NULL);

	vk->in_render_pass = 0;
	vk->command = VK_NULL_HANDLE;
	vk->current_render_pass = VK_NULL_HANDLE;
	vk->current_framebuffer = VK_NULL_HANDLE;
}

void
sehle_vk_draw_indexed (SehleEngine *engine, SehleVertexArray *va,
	unsigned int first_index, unsigned int n_indices)
{
	SehleVkEngine *vk = engine->vk;
	if (!vk || !vk->in_render_pass || vk->command == VK_NULL_HANDLE) return;
	if (!va || !n_indices) return;

	if (!sehle_resource_is_ready (&va->resource)) {
		sehle_resource_build (&va->resource);
	}

	SehleProgram *prog = engine->render_state.program;
	if (!prog) return;

	VkPipeline pipeline = sehle_vk_pipeline_get (vk, prog, va, vk->current_render_pass,
		engine->render_state.flags, vk->color_attachment_count);
	if (pipeline == VK_NULL_HANDLE) return;

	VkCommandBuffer cmd = vk->command;

	vkCmdBindPipeline (cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);

	/* Deferred light programs use the light descriptor set + light pipeline
	 * layout; every other draw uses the material set (or global fallback). */
	unsigned int is_light = sehle_vk_program_is_light (prog);
	VkPipelineLayout layout = is_light ? vk->light_pipeline_layout : vk->pipeline_layout;
	VkDescriptorSet descriptor_set = is_light ? vk->light_descriptor_set
		: ((vk->current_material_set != VK_NULL_HANDLE) ? vk->current_material_set : vk->global_set);
	vkCmdBindDescriptorSets (cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout,
		0, 1, &descriptor_set, 0, NULL);

	if (vk->push_size > 0) {
		vkCmdPushConstants (cmd, layout,
			VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
			0, vk->push_size, vk->push_constants);
	}

	/* Viewport/scissor from the render state. The projection is already
	 * clip-corrected (Y flip + Z remap) at uniform upload, so the viewport is a
	 * straight pass-through in Vulkan's top-left-origin / Y-down space. */
	const NRRectl *v = &engine->render_state.viewport;
	vk->viewport.x = (float) v->x0;
	vk->viewport.y = (float) v->y0;
	vk->viewport.width = (float) (v->x1 - v->x0);
	vk->viewport.height = (float) (v->y1 - v->y0);
	vk->viewport.minDepth = 0.0f;
	vk->viewport.maxDepth = 1.0f;
	vkCmdSetViewport (cmd, 0, 1, &vk->viewport);

	vk->scissor.offset.x = (int32_t) v->x0;
	vk->scissor.offset.y = (int32_t) v->y0;
	vk->scissor.extent.width = (uint32_t) (v->x1 - v->x0);
	vk->scissor.extent.height = (uint32_t) (v->y1 - v->y0);
	vkCmdSetScissor (cmd, 0, 1, &vk->scissor);

	/* Vertex/index buffers (single interleaved vertex buffer on binding 0). */
	SehleVertexBuffer *vb = NULL;
	for (unsigned int i = 0; i < SEHLE_NUM_VERTEX_BINDINGS; i++) {
		if (va->vbufs[i] && va->vbufs[i]->sizes[i]) { vb = va->vbufs[i]; break; }
	}
	if (vb && vb->buffer.vk) {
		VkBuffer vbuf = sehle_vk_buffer_handle (vb->buffer.vk);
		VkDeviceSize off = 0;
		vkCmdBindVertexBuffers (cmd, 0, 1, &vbuf, &off);
	}

	if (va->ibuf && va->ibuf->buffer.vk) {
		VkBuffer ib = sehle_vk_buffer_handle (va->ibuf->buffer.vk);
		vkCmdBindIndexBuffer (cmd, ib, 0, VK_INDEX_TYPE_UINT32);
		vkCmdDrawIndexed (cmd, n_indices, 1, first_index, 0, 0);
	} else {
		vkCmdDraw (cmd, n_indices, 1, first_index, 0);
	}
}