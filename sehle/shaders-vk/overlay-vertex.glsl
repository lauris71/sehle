#ifndef HAS_TEXTURE
#define HAS_TEXTURE 0
#endif
#ifndef HAS_COLORS
#define HAS_COLORS 0
#endif
#ifndef HAS_MASK
#define HAS_MASK 0
#endif
#ifndef HAS_DEPTH
#define HAS_DEPTH 0
#endif
#ifndef HAS_EXPOSURE
#define HAS_EXPOSURE 0
#endif

layout(push_constant) uniform MaterialParams {
	layout(offset = 0) vec4 vertex_transform;
#if HAS_TEXTURE
	layout(offset = 16) vec4 tex_transform;
#endif
#if HAS_DEPTH
	layout(offset = 32) float depth;
#endif
};

#if !HAS_DEPTH
#define depth 0
#endif

layout(location=0) in vec2 vertex;

#if HAS_TEXTURE
layout(location=2) in vec2 texcoord;
layout(location=2) out vec2 interpolatedTexCoord;
#endif

#if HAS_COLORS
layout(location=4) in vec4 color;
layout(location=4) out vec4 interpolatedColor;
#endif

void main()
{
	vec2 v = vertex_transform.xy + vertex_transform.zw * vertex;
	// OpenGL NDC is Y-up; Vulkan is Y-down. The UI renderer writes the same
	// GL-clip NDC for both backends, so negate Y to match the GL image (the
	// counterpart of the clip-correction applied to projected geometry).
	gl_Position = vec4(v.x, -v.y, depth, 1.0);
#if HAS_TEXTURE
	vec2 t = tex_transform.xy + tex_transform.zw * texcoord;
	interpolatedTexCoord = t;
#endif
#if HAS_COLORS
	interpolatedColor = color;
#endif
}