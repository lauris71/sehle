/*
 * Shared per-frame uniform block (set=0, binding=0).
 *
 * std140 layout (byte offsets). Must match `struct SehleVkPerFrame` in
 * sehle/vk/vulkan-pipeline.h exactly.
 *
 *   o2v_projection  (mat4)        @ 0
 *   o2v             (mat4x3)      @ 64
 *   projection      (mat4)        @ 128
 *   clip_plane      (vec4)        @ 192
 *   as2s            (mat4x3[32])  @ 208
 *   o2v_array       (mat4x3[128]) @ 2256   (instanced transforms)
 */
#ifndef SEHLE_VK_MAX_BONES
#define SEHLE_VK_MAX_BONES 32
#endif
#ifndef SEHLE_VK_MAX_INSTANCES
#define SEHLE_VK_MAX_INSTANCES 128
#endif

layout(set = 0, binding = 0, std140) uniform PerFrame {
	mat4 o2v_projection;
	mat4x3 o2v;
	mat4 projection;
	vec4 clip_plane;
	mat4x3 as2s[SEHLE_VK_MAX_BONES];
	mat4x3 o2v_array[SEHLE_VK_MAX_INSTANCES];
};