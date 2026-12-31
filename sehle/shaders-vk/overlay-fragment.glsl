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
#ifndef HAS_ALPHA
#define HAS_ALPHA 0
#endif

layout(push_constant) uniform MaterialParams {
	layout(offset = 0) float _ui_pad; /* keep the block non-empty when all fragment members are #if'd out */
#if !HAS_COLORS
	layout(offset = 48) vec4 primary;
#endif
#if HAS_MASK
	layout(offset = 64) vec4 secondary[3];
#endif
#if HAS_EXPOSURE
	layout(offset = 112) float lwmax;
	layout(offset = 116) float gamma;
#endif
};

#if HAS_TEXTURE
layout(set=0, binding=3) uniform sampler2D tex;
layout(location=2) in vec2 interpolatedTexCoord;
#endif

#if HAS_COLORS
layout(location=4) in vec4 interpolatedColor;
#endif

layout(location=0) out vec4 color_fragment;

#if HAS_EXPOSURE
#include "exposure.txt"
#endif

void main()
{
#if HAS_TEXTURE
	vec4 mask = texture (tex, interpolatedTexCoord);
#else
	vec4 mask = vec4(1.0, 1.0, 1.0, 1.0);
#endif

#if HAS_COLORS
	vec4 primary = interpolatedColor;
#endif

#if HAS_MASK
	vec4 color = mask.r * primary + mask.g * secondary[0] + mask.b * secondary[1] + mask.a * secondary[2];
#else
	vec4 color = mask * primary;
#endif

#if HAS_ALPHA
	if (color.a < MIN_ALPHA) {
		discard;
	}
#endif

#if HAS_EXPOSURE
	color_fragment = vec4(pow (exposure (color.rgb, lwmax), vec3(gamma, gamma, gamma)), color.a);
#else
	color_fragment = color;
#endif
}