// Per-light SehleParams live in push constants (parallel to the object/material
// push data), so each light draw gets its own values. The vertex stage only
// reads l2w_w2v_projection (mat4 @ byte 0); the fragment stage declares the
// full block starting at the same offset 0.
layout(push_constant) uniform SehleParams {
	mat4 l2w_w2v_projection;   // @ 0
	mat4 map_rprojection;      // @ 64
	vec4 viewportinv;          // @ 128
	vec4 light_pos;            // @ 144
	vec4 lightdir;             // @ 160
	vec4 ambient;              // @ 176
	vec4 diffuse;              // @ 192
	vec4 direct;               // @ 208
	vec4 point_attn;           // @ 224
	vec4 spot_attn;            // @ 240
	mat4 eye2shadow[4];        // @ 256 (fragment only)
	float splits[4];           // @ 512 (fragment only)
};

layout(location=0) in vec3 vertex;

void main ()
{
	vec4 vClip4 = l2w_w2v_projection * vec4(vertex, 1.0);
	// Keep light volume inside view frustum
	vClip4.z = min (vClip4.z, vClip4.w);
	gl_Position = vClip4;
}