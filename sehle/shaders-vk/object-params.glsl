/*
 * Per-object dynamic block (set=0, binding=2): skin bones or instanced
 * transforms. A single object is either animated (as2s) or instanced
 * (o2v_array), never both, so they share the binding (dynamic offsets later).
 *
 * std140 layout (byte offsets). Must match `struct SehleVkObjectParams` in
 * sehle/vk/vulkan-pipeline.h exactly.
 *
 *   as2s       mat4x3[32]   @ 0      (64 B each)
 *   o2v_array  mat4x3[128]  @ 2048   (64 B each)
 */
#ifndef SEHLE_VK_MAX_BONES
#define SEHLE_VK_MAX_BONES 32
#endif
#ifndef SEHLE_VK_MAX_INSTANCES
#define SEHLE_VK_MAX_INSTANCES 128
#endif

layout(set = 0, binding = 2, std140) uniform ObjectParams {
	mat4x3 as2s[SEHLE_VK_MAX_BONES];
	mat4x3 o2v_array[SEHLE_VK_MAX_INSTANCES];
};