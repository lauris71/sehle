/*
 * Per-object push-constant transforms (vertex stage).
 *
 * o2v_projection (mat4)      @ byte 0
 * o2v            (mat4x3)    @ byte 64
 *
 * Material data follows at byte 128 and is declared per-shader with explicit
 * `layout(offset = 128)` (see SEHLE_VK_PUSH_OFFSET_MATERIAL).
 */
layout(push_constant) uniform ObjectPush {
	mat4 o2v_projection;
	mat4x3 o2v;
};