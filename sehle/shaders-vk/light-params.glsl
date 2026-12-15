/*
 * Shared forward-light uniform block (set=0, binding=1).
 *
 * std140 layout (byte offsets, every member is vec4/vec4[]). Must match
 * `struct SehleVkLightParams` in sehle/vk/vulkan-pipeline.h exactly.
 *
 *   global_ambient  vec4     @ 0
 *   light_ambient   vec4[4]  @ 16
 *   light_diffuse   vec4[4]  @ 80
 *   light_direct    vec4[4]  @ 144
 *   light_pos       vec4[4]  @ 208
 *   light_dir       vec4[4]  @ 272
 *   point_attn      vec4[4]  @ 336
 *   spot_attn       vec4[4]  @ 400
 *   n_lights        int      @ 464
 */
#ifndef SEHLE_VK_MAX_LIGHTS
#define SEHLE_VK_MAX_LIGHTS 4
#endif

layout(set = 0, binding = 1, std140) uniform LightParams {
	vec4 global_ambient;
	vec4 light_ambient[SEHLE_VK_MAX_LIGHTS];
	vec4 light_diffuse[SEHLE_VK_MAX_LIGHTS];
	vec4 light_direct[SEHLE_VK_MAX_LIGHTS];
	vec4 light_pos[SEHLE_VK_MAX_LIGHTS];
	vec4 light_dir[SEHLE_VK_MAX_LIGHTS];
	vec4 point_attn[SEHLE_VK_MAX_LIGHTS];
	vec4 spot_attn[SEHLE_VK_MAX_LIGHTS];
	int n_lights;
};