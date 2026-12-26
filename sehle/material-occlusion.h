#ifndef __SEHLE_MATERIAL_OCCLUSION_H__
#define __SEHLE_MATERIAL_OCCLUSION_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

#include <sehle/material.h>

/*
 * Ambient-occlusion proxy material.
 *
 * Renders a unit-radius proxy mesh (scaled by `radius` in the vertex shader)
 * into the gbuffer albedo/ambient attachment (STAGE_AMBIENT / RENDER_AMBIENT).
 * The fragment reconstructs the receiver surface from the gbuffer depth and
 * darkens the albedo ambient factor (the .a channel of the albedo texture)
 * inside an ellipse centred at the mesh origin, tapering from 1.0 at
 * `inner_radius` to `1.0 - strength` at the proxy edge.
 *
 * No textures of its own: it samples the gbuffer depth bound by the render
 * context.
 */

#ifdef __cplusplus
extern "C" {
#endif

#define SEHLE_TYPE_MATERIAL_OCCLUSION sehle_material_occlusion_get_type ()

#define SEHLE_MATERIAL_OCCLUSION_FROM_MATERIAL_INSTANCE(i) (SehleMaterialOcclusion *) ARIKKEI_BASE_ADDRESS (SehleMaterialOcclusion, material_inst, i)
#define SEHLE_MATERIAL_OCCLUSION_MATERIAL_IMPLEMENTATION (&sehle_material_occlusion_class->material_impl)

typedef struct _SehleMaterialOcclusion SehleMaterialOcclusion;
typedef struct _SehleMaterialOcclusionClass SehleMaterialOcclusionClass;

/* Program indices */
enum {
	SEHLE_MATERIAL_OCCLUSION_PROGRAM,
	SEHLE_MATERIAL_OCCLUSION_NUM_PROGRAMS
};

struct _SehleMaterialOcclusion {
	SehleMaterialInstance material_inst;

	/* Proxy ellipse parameters (world units where applicable). */
	float radius;
	float inner_radius;
	float strength;
};

struct _SehleMaterialOcclusionClass {
	AZClass klass;
	SehleMaterialImplementation material_impl;
};

unsigned int sehle_material_occlusion_get_type (void);

#ifndef __SEHLE_MATERIAL_OCCLUSION_CPP__
extern unsigned int sehle_material_occlusion_type;
extern SehleMaterialOcclusionClass *sehle_material_occlusion_class;
#endif

SehleMaterialOcclusion *sehle_material_occlusion_new (SehleEngine *engine);
void sehle_material_occlusion_delete (SehleMaterialOcclusion *occ);

/* Update the proxy parameters (used on next bind). */
void sehle_material_occlusion_set_params (SehleMaterialOcclusion *occ, float radius, float inner_radius, float strength);

#ifdef __cplusplus
};
#endif

#endif