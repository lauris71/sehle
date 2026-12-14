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
	vec4 vertex_transform;
#if HAS_TEXTURE
	vec4 tex_transform;
#endif
#if HAS_DEPTH
	float depth;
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
	gl_Position = vec4(v, depth, 1.0);
#if HAS_TEXTURE
	vec2 t = tex_transform.xy + tex_transform.zw * texcoord;
	interpolatedTexCoord = t;
#endif
#if HAS_COLORS
	interpolatedColor = color;
#endif
}