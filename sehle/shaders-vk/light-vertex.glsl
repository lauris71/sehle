layout(set=0, binding=0, std140) uniform SehleParams {
	mat4 l2w_w2v_projection;
};

layout(location=0) in vec3 vertex;

layout(location=4) in vec4 color;
layout(location=4) out vec4 interpolatedColor;

void main ()
{
	vec4 vClip4 = l2w_w2v_projection * vec4(vertex, 1.0);
	// Keep light volume inside view frustum
	vClip4.z = min (vClip4.z, vClip4.w);
	interpolatedColor = color;
	gl_Position = vClip4;
}