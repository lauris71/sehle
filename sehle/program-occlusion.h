#ifndef __SEHLE_PROGRAM_OCCLUSION_H__
#define __SEHLE_PROGRAM_OCCLUSION_H__

/*
 * Libsehle
 *
 * Copyright (C) Lauris Kaplinski 2007-2021
 */

#include <elea/matrix3x4.h>

#include <sehle/material.h>
#include <sehle/program.h>

/* Occlusion program uniforms
 *
 * The standard material prefix (o2v, projection, o2v_projection, clip_plane,
 * as2s) occupies indices 0..SEHLE_NUM_UNIFORMS-1 and is registered from
 * sehle_uniforms by sehle_program_occlusion_get_reference; the occlusion-only
 * uniforms follow. */
enum SehleOcclusionUniforms {
	// From GBuffer to (denormalized) view
	SEHLE_OCCLUSION_G2D_RPROJECTION = SEHLE_NUM_UNIFORMS,
	// From window to gbuffer packed
	SEHLE_OCCLUSION_W2G,
	SEHLE_OCCLUSION_DEPTH_SAMPLER,
	SEHLE_OCCLUSION_RADIUS, SEHLE_OCCLUSION_INNER_RADIUS, SEHLE_OCCLUSION_STRENGTH,
	SEHLE_OCCLUSION_NUM_UNIFORMS
};

enum SehleOcclusionAttributes {
	SEHLE_OCCLUSION_VERTEX,
	SEHLE_OCCLUSION_NUM_ATTRIBUTES
};

#ifdef __cplusplus
extern "C" {
#endif

SehleProgram *sehle_program_occlusion_get_reference (SehleEngine *engine, unsigned int flags, unsigned int max_instances);

void sehle_program_occlusion_bind_instance (SehleProgram *prog, SehleRenderContext *ctx, float radius, float inner_radius, float strength);

#ifdef __cplusplus
};
#endif

#endif