/*
 * Shared per-frame uniform block (set=0, binding=0).
 *
 * std140 layout (byte offsets). Must match `struct SehleVkFrameParams` in
 * sehle/vk/vulkan-pipeline.h exactly.
 *
 *   projection    mat4   @ 0
 *   r_projection  mat4   @ 64
 *   clip_plane    vec4   @ 128
 *
 * Both `projection` and `r_projection` are GL clip-space matrices remapped to
 * Vulkan at upload (see SEHLE_VK_UNIFORM_CLIP_CORRECT / INV_CLIP).
 */
layout(set = 0, binding = 0, std140) uniform FrameParams {
	mat4 projection;
	mat4 r_projection;
	vec4 clip_plane;
};