#ifndef __SEHLE_LIGHT_DIRECTIONAL_H__
#define __SEHLE_LIGHT_DIRECTIONAL_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2015
//

typedef struct _SehleDirectionalLightInstance SehleDirectionalLightInstance;
typedef struct _SehleDirectionalLightImplementation SehleDirectionalLightImplementation;
typedef struct _SehleDirectionalLightClass SehleDirectionalLightClass;

#define SEHLE_TYPE_DIRECTIONAL_LIGHT (sehle_directional_light_get_type ())

#define SEHLE_DIRECTIONAL_LIGHT_FROM_RENDERABLE_INSTANCE(i) (SehleDirectionalLightInstance *) ARIKKEI_BASE_ADDRESS (SehleLightInstance, renderable_inst, i)
#define SEHLE_DIRECTIONAL_LIGHT_FROM_RENDERABLE_IMPLEMENTATION(i) (SehleDirectionalLightImplementation *) ARIKKEI_BASE_ADDRESS (SehleLightImplementation, renderable_impl, i)
#define SEHLE_DIRECTIONAL_LIGHT_FROM_MATERIAL_INSTANCE(i) (SehleDirectionalLightInstance *) ARIKKEI_BASE_ADDRESS (SehleLightInstance, material_inst, i)
#define SEHLE_DIRECTIONAL_LIGHT_FROM_MATERIAL_IMPLEMENTATION(i) (SehleDirectionalLightImplementation *) ARIKKEI_BASE_ADDRESS (SehleLightImplementation, material_impl, i)

#include <sehle/light.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Fitted shadow-camera settings, filled once per frame by the shadow prepass
 * (schedule + refit). Everything here is camera-independent: the lookup matrix
 * v2s = bias(viewport) * proj * (w2l * v2w) is composed at light time from the
 * current (main or mirrored) view's v2w, so reflections sample the shared shadow
 * map correctly and nothing view-dependent is baked in here. */
typedef struct _SehleDirectionalLightShadow {
	/* Shadow-camera view (light-space), identical across cascades. */
	EleaMat3x4f l2w;
	/* Per-cascade fitted ortho projection (near plane refit to the closest caster). */
	EleaMat4x4f proj[4];
	/* Per-cascade viewport rectangle within the shadow map, normalized [0..1]. */
	EleaVec4f viewport[4];
	/* Cascade split depths (main view space, negative z). */
	float splits[4];
} SehleDirectionalLightShadow;

struct _SehleDirectionalLightInstance {
	SehleLightInstance light_inst;
	/* Fitted shadow settings, used at light time to build v2s lookup matrices. */
	SehleDirectionalLightShadow shadow;
	/* Per-cascade shadow-space receiver bbox, captured at schedule time and
	 * reused by set_shadow_lookup to refit each pass's near plane to the closest
	 * caster once casters have been collected. */
	EleaAABox3f receiver_bbox[4];
	/* Shadow camera (view + split-0 ortho projection), kept for debug ("see the
	 * scene as the shadow camera sees it"). */
	EleaMat3x4f shadow_view;
	EleaMat4x4f shadow_projection;
};

struct _SehleDirectionalLightImplementation {
	SehleLightImplementation light_impl;
};

struct _SehleDirectionalLightClass {
	SehleLightClass light_class;
};

unsigned int sehle_directional_light_get_type (void);

#ifndef __SEHLE_DIRECTIONAL_LIGHT_C__
extern unsigned int sehle_directional_light_type;
extern SehleDirectionalLightClass *sehle_directional_light_class;
#endif

void sehle_directional_light_setup (SehleDirectionalLightInstance *dlight, SehleEngine *engine, float priority, unsigned int num_splits);

#ifdef __cplusplus
};
#endif

#endif

