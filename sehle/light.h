#ifndef __SEHLE_LIGHT_H__
#define __SEHLE_LIGHT_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2007-2016
//

/*
 * Directional, point and spot lights can produce shadow maps. A light
 * schedules a shadow request during ::display (STAGE_SHADOW, CPU-only) when
 * shadow_mask != 0; the depth passes are rendered by
 * sehle_render_context_render_shadows before the main/light pass.
 */

typedef struct _SehleLightInstance SehleLightInstance;
typedef struct _SehleLightImplementation SehleLightImplementation;
typedef struct _SehleLightClass SehleLightClass;
typedef struct _SehlePointAttenuation SehlePointAttenuation;
typedef struct _SehleSpotAttenuation SehleSpotAttenuation;
typedef struct _SehleLightInfo SehleLightInfo;

#define SEHLE_TYPE_LIGHT sehle_light_get_type ()

#define SEHLE_LIGHT_FROM_RENDERABLE_INSTANCE(i) (SehleLightInstance *) ARIKKEI_BASE_ADDRESS (SehleLightInstance, renderable_inst, i)
#define SEHLE_LIGHT_FROM_RENDERABLE_IMPLEMENTATION(i) (SehleLightImplementation *) ARIKKEI_BASE_ADDRESS (SehleLightImplementation, renderable_impl, i)
#define SEHLE_LIGHT_FROM_MATERIAL_INSTANCE(i) (SehleLightInstance *) ARIKKEI_BASE_ADDRESS (SehleLightInstance, material_inst, i)
#define SEHLE_LIGHT_FROM_MATERIAL_IMPLEMENTATION(i) (SehleLightImplementation *) ARIKKEI_BASE_ADDRESS (SehleLightImplementation, material_impl, i)

#include <elea/color.h>
#include <sehle/material.h>
#include <sehle/renderable.h>

/* Light program flags */

#define SEHLE_PROGRAM_LIGHT_HAS_SHADOW 1
#define SEHLE_PROGRAM_LIGHT_HAS_DENSITY 2
#define SEHLE_PROGRAM_LIGHT_DIRECTIONAL 4
#define SEHLE_PROGRAM_LIGHT_POINT 8
#define SEHLE_PROGRAM_LIGHT_SPOT 16

/* Light program uniforms */

enum SehleLightUniforms {
	SEHLE_LIGHT_L2W_W2V_PROJECTION,
	// From GBuffer to (denormalized) view
	SEHLE_LIGHT_G2D_RPROJECTION,
	// From window to gbuffer packed
	SEHLE_LIGHT_W2G,
	SEHLE_LIGHT_DEPTH_SAMPLER, SEHLE_LIGHT_NORMAL_SAMPLER, SEHLE_LIGHT_ALBEDO_SAMPLER, SEHLE_LIGHT_SPECULAR_SAMPLER,
	SEHLE_LIGHT_LIGHTPOS, SEHLE_LIGHT_LIGHTDIR,
	SEHLE_LIGHT_AMBIENT, SEHLE_LIGHT_DIFFUSE, SEHLE_LIGHT_DIRECT,
	/* Min distance, Max distance, delta, power*/
	SEHLE_LIGHT_POINT_ATTENUATION,
	/* Max cos, delta, power */
	SEHLE_LIGHT_SPOT_ATTENUATION,
	SEHLE_LIGHT_SPLITS, E2S, SEHLE_LIGHT_SHADOW_SAMPLER, SEHLE_LIGHT_DENSITY_SAMPLER,
	SEHLE_LIGHT_NUM_UNIFORMS
};

#ifdef __cplusplus
extern "C" {
#endif

SehleProgram *sehle_program_light_get_reference (SehleEngine *engine, unsigned int flags, unsigned int num_splits);

struct _SehlePointAttenuation {
	union {
		struct {
			float min_dist;
			float radius;
			float falloff;
		};
		float c[3];
	};
};

struct _SehleSpotAttenuation {
	union {
		struct {
			float inner_cos;
			float outer_cos;
			float falloff;
		};
		float c[3];
	};
};

struct _SehleLightInfo {
	EleaVec4f pos;
	EleaVec3f dir;
	/* Radius, falloff */
	float point_attn[2];
	/* Inner cos, outer cos, falloff */
	float spot_attn[3];
};

struct _SehleLightInstance {
	SehleRenderableInstance renderable_inst;
	SehleMaterialInstance material_inst;

	/* Current program configuration */
	unsigned int program_flags;
	unsigned int num_splits;

	/* Shadow-map request configuration. shadow_mask selects the caster
	 * renderables (0 = no shadow); shadow_stages defaults to
	 * SEHLE_STAGE_SOLID | SEHLE_STAGE_TRANSPARENT and is user-overridable. */
	unsigned int shadow_mask;
	unsigned int shadow_stages;
	/* Implementation-dependent priority if only some lights should be rendered */
	float priority;

	/* Private depth-only shadow target, used when the implementation does not
	 * provide get_shadow_texture (the generic fallback creates this lazily). */
	SehleRenderTarget *shadow_target;

	/* Common parameters for material implementation */
	/* Position and direction */
	EleaMat3x4f l2w;
	/* Colors (only RGB is used) */
	EleaColor4f ambient;
	EleaColor4f diffuse;
	EleaColor4f direct;
	/**
	 * @brief Point attenuation parameters
	 */
	SehlePointAttenuation point_attn;
	/**
	 * @brief Spot attenuation parameters
	 */
	SehleSpotAttenuation spot_attn;

	SehleLightInfo info;

	/* Geometry */
	SehleVertexArray* va;

	/* Shadow textures */
	SehleTexture *shadow;
	SehleTexture *density;
};

struct _SehleLightImplementation {
	SehleRenderableImplementation renderable_impl;
	SehleMaterialImplementation material_impl;
	/* Set up Lightinfo for forward passes */
	void (* setup_forward) (SehleLightImplementation *impl, SehleLightInstance *inst, SehleRenderContext *ctx);
	/* CPU-only "describe": fill the shadow request passes (matrices, splits,
	 * faces) when the light is scheduled at STAGE_SHADOW. Called from ::display,
	 * never from ::render. */
	void (*render_shadow) (SehleLightImplementation *impl, SehleLightInstance *inst, SehleRenderContext *ctx);
	/* Optional shadow storage provider (atlas/pool). Returns a new reference to
	 * the depth texture this light's shadow should be rendered into, plus (in
	 * *target_out, borrowed) the matching depth-only render target. Returning
	 * NULL requests no shadow this frame. When this vfunc is NULL, the generic
	 * sehle_light_get_shadow_texture lazily creates a private per-light depth
	 * target instead. */
	SehleTexture2D *(* get_shadow_texture) (SehleLightImplementation *impl, SehleLightInstance *inst, SehleRenderContext *ctx, SehleRenderTarget **target_out);
	/* Refit one shadow pass after its casters have been collected. Called by
	 * sehle_render_context_render_shadows once per pass, right after the caster
	 * display walk, with the world-space union of that pass's caster bboxes and
	 * before the pass is rasterized. The light tightens the pass projection's
	 * near plane to the closest caster (safe here: the render list was culled
	 * against the loose projection) and writes pass->proj in place. The
	 * view->shadow *lookup* matrices are composed later, at light time, from the
	 * fitted per-cascade settings plus the current (main or mirrored) view's
	 * v2w. NULL means "no refit" (point/spot lights keep their scheduled
	 * projections). */
	void (* set_shadow_lookup) (SehleLightImplementation *impl, SehleLightInstance *inst, SehleRenderContext *ctx,
		SehleShadowPass *pass, unsigned int pass_index, const EleaAABox3f *caster_bbox);
};

struct _SehleLightClass {
	SehleRenderableClass renderable_klass;
};

unsigned int sehle_light_get_type (void);

/* Frees programs and buffers */
void sehle_light_release (SehleLightInstance *inst);

/* Set shadow textures and resets program if needed */
void sehle_light_instance_set_shadow_texture (SehleLightInstance *inst, SehleTexture *shadow, SehleTexture *density);

/* For implementations */
void sehle_light_bind_common (SehleLightInstance *inst, SehleRenderContext *ctx);

/*
 * Resolve shadow storage: if impl->get_shadow_texture is set, delegate to it
 * (returning NULL means "no shadow this frame"); otherwise lazily create and
 * return a private per-light depth target's texture. Returns a new reference to
 * the depth texture (caller unrefs) and fills *target_out (borrowed) with the
 * matching depth-only render target, or returns NULL to skip.
 */
SehleTexture2D *sehle_light_get_shadow_texture (SehleLightImplementation *impl, SehleLightInstance *inst, SehleRenderContext *ctx, SehleRenderTarget **target_out);

#ifdef __cplusplus
};
#endif

#endif

