#ifndef __SEHLE_MATERIAL_MIRROR_H__
#define __SEHLE_MATERIAL_MIRROR_H__

/*
 * Libsehle
 *
 * Copyright (C) Lauris Kaplinski 2026
 */

typedef struct _SehleMaterialMirror SehleMaterialMirror;
typedef struct _SehleMaterialMirrorClass SehleMaterialMirrorClass;

#define SEHLE_TYPE_MATERIAL_MIRROR sehle_material_mirror_get_type ()

#define SEHLE_MATERIAL_MIRROR_FROM_MATERIAL_INSTANCE(i) (SehleMaterialMirror *) ARIKKEI_BASE_ADDRESS (SehleMaterialMirror, reflecting_inst, i)
#define SEHLE_MATERIAL_MIRROR_MATERIAL_IMPLEMENTATION (&sehle_material_mirror_class->reflecting_impl.material_impl)

#include <elea/color.h>
#include <sehle/material-reflecting.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Planar reflecting surface: a flat-quad opaque/transparent mirror.
 *
 * The material requests a reflection map (SEHLE_MATERIAL_REFLECTION +
 * STAGE_REFLECTIONS) from the scene renderer and multiplies it onto a solid
 * tint in the transparent pass. `color` is the surface tint (rgb) and opacity
 * (a); `a = 1` gives an opaque-looking mirror, lower alpha gives a glass pane.
 * When the reflection recursion cuts off (no reflection texture set) the
 * surface renders neutral gray * tint.
 */

struct _SehleMaterialMirror {
	SehleMaterialReflectingInstance reflecting_inst;

	/* Surface tint (rgb) and opacity (alpha). */
	EleaColor4f color;
};

struct _SehleMaterialMirrorClass {
	AZClass klass;
	SehleMaterialReflectingImplementation reflecting_impl;
};

#ifndef __SEHLE_MATERIAL_MIRROR_CPP__
extern unsigned int sehle_material_mirror_type;
extern SehleMaterialMirrorClass *sehle_material_mirror_class;
#endif

unsigned int sehle_material_mirror_get_type (void);

SehleMaterialMirror *sehle_material_mirror_new (SehleEngine *engine);
void sehle_material_mirror_delete (SehleMaterialMirror *mirror);

/* Set the surface tint and opacity. */
void sehle_material_mirror_set_color (SehleMaterialMirror *mirror, const EleaColor4f *color);

#ifdef __cplusplus
};
#endif

#endif