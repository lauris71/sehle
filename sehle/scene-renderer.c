#define __SEHLE_SCENE_RENDERER_CPP__

/*
* Libsehle
*
* Copyright (C) Lauris Kaplinski 2016
*
*/

#include "GL/glew.h"

#include <arikkei/arikkei-iolib.h>
#include <arikkei/arikkei-utils.h>

#include <az/extend.h>

#include <sehle/render-target.h>
#include <sehle/render-target-deferred.h>
#include <sehle/render-target-texture.h>
#include <sehle/texture-2d.h>
#include <sehle/material-reflecting.h>
#include <sehle/scene-renderer.h>

/* AZType implementation */
static void scene_renderer_class_init (SehleSceneRendererClass *klass);
/* ArikkeiObject implementation */
static void scene_renderer_shutdown (AZObject *object);
static void scene_renderer_render_colors_internal (SehleSceneRenderer *rend, SehleRenderContext *ctx,
	SehleRenderTarget *output_target, unsigned int level,
	const float area[], const EleaMat3x4f *v2w, const EleaMat4x4f *proj, const EleaPlane3f *clip_plane,
	SehleRenderableImplementation *impl, SehleRenderableInstance *inst);

static unsigned int scene_renderer_type = 0;
static SehleSceneRendererClass *scene_renderer_class = NULL;

unsigned int
sehle_scene_renderer_get_type (void)
{
	if (!scene_renderer_type) {
		az_register_type (&scene_renderer_type, (const unsigned char *) "SehleSceneRenderer", AZ_TYPE_OBJECT, sizeof (SehleSceneRendererClass), sizeof (SehleSceneRenderer), 0,
			0, 0,
			(void (*) (AZClass *)) scene_renderer_class_init,
			NULL, NULL);
		scene_renderer_class = (SehleSceneRendererClass *) az_type_get_class (scene_renderer_type);
	}
	return scene_renderer_type;
}

static void
scene_renderer_class_init (SehleSceneRendererClass *klass)
{
	((AZObjectClass *) klass)->shutdown = scene_renderer_shutdown;
}

static void
scene_renderer_shutdown (AZObject *object)
{
	SehleSceneRenderer *rend = SEHLE_SCENE_RENDERER (object);
	for (unsigned int i = 0; i < SEHLE_SCENE_RENDERER_MAX_REFLECTIONS; i++) {
		if (rend->mirror[i]) {
			az_object_unref (AZ_OBJECT (rend->mirror[i]));
			rend->mirror[i] = NULL;
		}
		if (rend->mirror_target[i]) {
			az_object_shutdown (AZ_OBJECT (rend->mirror_target[i]));
			rend->mirror_target[i] = NULL;
		}
	}
	for (unsigned int i = 0; i < SEHLE_SCENE_RENDERER_MAX_REFLECTION_LEVEL; i++) {
		sehle_render_context_release (&rend->ctx_refl[i]);
	}
	for (unsigned int i = 0; i < SEHLE_SCENE_RENDERER_NUM_TARGETS; i++) {
		if (rend->targets[i]) {
			az_object_shutdown (AZ_OBJECT (rend->targets[i]));
			rend->targets[i] = NULL;
		}
	}
	for (unsigned int i = 0; i < SEHLE_SCENE_RENDERER_NUM_TEXTURES; i++) {
		if (rend->textures[i]) {
			az_object_unref (AZ_OBJECT (rend->textures[i]));
			rend->textures[i] = NULL;
		}
	}
	sehle_render_context_release (&rend->ctx_fb);
	rend->engine = NULL;
}

/* Create (if absent) or resize the per-reflection mirror targets to the full
 * viewport resolution. Each mirror target has a private RGBA16F color texture
 * and shares the gbuffer depth (read-only) exactly like the framebuffer, so the
 * deferred light pass depth-tests against the gbuffer depth. */
static void
scene_renderer_update_mirror_targets (SehleSceneRenderer *rend)
{
	unsigned int mw = rend->viewport_width;
	unsigned int mh = rend->viewport_height;
	if (mw < 1) mw = 1;
	if (mh < 1) mh = 1;
	for (unsigned int i = 0; i < SEHLE_SCENE_RENDERER_MAX_REFLECTIONS; i++) {
		SehleRenderTargetTexture *ttex = (SehleRenderTargetTexture *) rend->mirror_target[i];
		if (!ttex) {
			uint8_t id[32];
			snprintf ((char *) id, sizeof(id), "scene-mirror-tgt-%u", i);
			ttex = sehle_render_target_texture_new (rend->engine, id, mw, mh, SEHLE_TEXTURE_RGBA, SEHLE_TEXTURE_F16, 0, 0);
			/* Share the gbuffer depth exactly like the framebuffer: the deferred
			 * light pass depth-tests (DEPTH_GREATER) against the gbuffer depth it
			 * just wrote, so the mirror's lighting must sample/test that same
			 * depth read-only, not a private (all-cleared) depth attachment. */
			sehle_render_target_texture_set_depth (ttex, 1, rend->textures[SEHLE_SCENE_RENDERER_GBUF_DEPTH]);
			rend->mirror_target[i] = (SehleRenderTarget *) ttex;
			rend->mirror[i] = sehle_render_target_texture_get_color (ttex);
		} else if ((ttex->render_target.width != mw) || (ttex->render_target.height != mh)) {
			sehle_render_target_resize ((SehleRenderTarget *) ttex, mw, mh);
		}
	}
}

SehleSceneRenderer *
sehle_scene_renderer_new (SehleEngine *engine, unsigned int width, unsigned int height)
{
	arikkei_return_val_if_fail (engine != NULL, NULL);
	SehleSceneRenderer *rend = (SehleSceneRenderer *) az_object_new (SEHLE_TYPE_SCENE_RENDERER);
	rend->engine = engine;
	rend->viewport_width = width;
	rend->viewport_height = height;
	rend->global_ambient = EleaColor4fBlack;
	rend->mirror_levels = SEHLE_SCENE_RENDERER_MAX_REFLECTION_LEVEL;

	sehle_render_context_setup (&rend->ctx_fb, engine);
	for (unsigned int i = 0; i < SEHLE_SCENE_RENDERER_MAX_REFLECTION_LEVEL; i++) {
		sehle_render_context_setup (&rend->ctx_refl[i], engine);
	}
	/* GBuffer */
	SEHLE_CHECK_ERRORS (0);
	rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER] = (SehleRenderTarget *) sehle_render_target_deferred_new (engine, (const uint8_t *) "scene-gbuffer", width, height);
	SEHLE_CHECK_ERRORS (0);
	rend->textures[SEHLE_SCENE_RENDERER_GBUF_ALBEDO_AMBIENT] = ((SehleRenderTargetDeferred *) rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER])->tex[SEHLE_RENDER_TARGET_TEXTURE_ALBEDO_AMBIENT];
	az_object_ref (AZ_OBJECT (rend->textures[SEHLE_SCENE_RENDERER_GBUF_ALBEDO_AMBIENT]));
	rend->textures[SEHLE_SCENE_RENDERER_GBUF_NORMAL] = ((SehleRenderTargetDeferred *) rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER])->tex[SEHLE_RENDER_TARGET_TEXTURE_NORMAL];
	az_object_ref (AZ_OBJECT (rend->textures[SEHLE_SCENE_RENDERER_GBUF_NORMAL]));
	rend->textures[SEHLE_SCENE_RENDERER_GBUF_SPECULAR_SHININESS] = ((SehleRenderTargetDeferred *) rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER])->tex[SEHLE_RENDER_TARGET_TEXTURE_SPECULAR_SHININESS];
	az_object_ref (AZ_OBJECT (rend->textures[SEHLE_SCENE_RENDERER_GBUF_SPECULAR_SHININESS]));
	rend->textures[SEHLE_SCENE_RENDERER_GBUF_DEPTH] = ((SehleRenderTargetDeferred *) rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER])->tex[SEHLE_RENDER_TARGET_TEXTURE_DEPTH];
	az_object_ref (AZ_OBJECT (rend->textures[SEHLE_SCENE_RENDERER_GBUF_DEPTH]));
	//rend->textures[SEHLE_SCENE_RENDERER_GBUF_AMBIENT] = ((SehleRenderTargetDeferred *) rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER])->tex[SehleRenderTargetDeferred::AMBIENT];
	//az_object_ref (AZ_OBJECT (rend->textures[SEHLE_SCENE_RENDERER_GBUF_AMBIENT]));

	/* Framebuffer */
	SEHLE_CHECK_ERRORS (0);
	rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER] = (SehleRenderTarget *) sehle_render_target_texture_new (engine, (const uint8_t *) "scene-framebuffer", width, height, SEHLE_TEXTURE_RGBA, SEHLE_TEXTURE_F16, 1, 1);
	SEHLE_CHECK_ERRORS (0);
	/* Share single depth texture between framebuffer and gbuffer */
	sehle_render_target_texture_set_depth ((SehleRenderTargetTexture *) rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER], 1, rend->textures[SEHLE_SCENE_RENDERER_GBUF_DEPTH]);
	SEHLE_CHECK_ERRORS (0);
	rend->textures[SEHLE_SCENE_RENDERER_FBUF_COLOR] = sehle_render_target_texture_get_color ((SehleRenderTargetTexture *) rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER]);
	SEHLE_CHECK_ERRORS (0);
	rend->textures[SEHLE_SCENE_RENDERER_FBUF_DEPTH] = sehle_render_target_texture_get_depth ((SehleRenderTargetTexture *) rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER]);
	SEHLE_CHECK_ERRORS (0);

	/* Shadow maps are owned per-light (created lazily by each light's
	 * render_shadow describe step) and rendered via the render-context shadow
	 * prepass inside render_colors, so no shared shadow pool is needed here. */

	/* Reflection targets (created lazily however viewport size is set; the
	 * mirrors stay dormant until a reflecting material requests them). */
	scene_renderer_update_mirror_targets (rend);

	return rend;
}

SehleSceneRenderer *
sehle_scene_renderer_new_from_textures (SehleEngine *engine, unsigned int width, unsigned int height, SehleTexture2D *textures[], SehleTexture2D *shadows[], SehleTexture2D *density)
{
	SehleSceneRenderer *rend = sehle_scene_renderer_new (engine, width, height);
	return rend;
}

void
sehle_scene_renderer_resize (SehleSceneRenderer *rend, unsigned int width, unsigned int height)
{
	sehle_scene_renderer_resize_viewport (rend, width, height);
	sehle_scene_renderer_resize_targets (rend, width, height);
}

void
sehle_scene_renderer_resize_viewport (SehleSceneRenderer *rend, unsigned int width, unsigned int height)
{
	if ((width != rend->viewport_width) || (height != rend->viewport_height)) {
		rend->viewport_width = width;
		rend->viewport_height = height;
	}
}

void
sehle_scene_renderer_resize_targets (SehleSceneRenderer *rend, unsigned int width, unsigned int height)
{
	if ((width != rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER]->width) || (height != rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER]->height)) {
		sehle_render_target_resize (rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER], width, height);
	}
	if ((width != rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER]->width) || (height != rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER]->height)) {
		sehle_render_target_resize (rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER], width, height);
	}
	/* Mirror targets track the viewport at half resolution. */
	scene_renderer_update_mirror_targets (rend);
}

void
sehle_scene_renderer_resize_viewport_and_grow_targets (SehleSceneRenderer *rend, unsigned int width, unsigned int height)
{
	sehle_scene_renderer_resize_viewport (rend, width, height);
	unsigned int twidth = width;
	unsigned int theight = height;
	if (twidth < rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER]->width) twidth = rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER]->width;
	if (theight < rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER]->height) theight = rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER]->height;
	sehle_render_target_resize (rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER], twidth, theight);
	if (twidth < rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER]->width) twidth = rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER]->width;
	if (theight < rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER]->height) theight = rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER]->height;
	sehle_render_target_resize (rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER], twidth, theight);
}

void
sehle_scene_renderer_render_colors (SehleSceneRenderer *rend, const float area[], const EleaMat3x4f *v2w, const EleaMat4x4f *proj, const EleaPlane3f *clip_plane, SehleRenderableImplementation *impl, SehleRenderableInstance *inst)
{
	scene_renderer_render_colors_internal (rend, &rend->ctx_fb,
		rend->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER], 0,
		area, v2w, proj, clip_plane, impl, inst);
}

/* Recursive scene render.
 *
 * level 0 renders the main frame into `output_target` (the HDR framebuffer).
 * Levels 1..N render a mirrored scene into one of the per-reflection mirror
 * targets. The shared gbuffer is used as scratch by every level: a reflection
 * render overwrites it, and the parent overwrites it again afterwards, so only
 * one gbuffer pass is live at a time (each begin_frame/finish_frame pair
 * submits before the parent resumes). Only the private color target persists.
 *
 * Reflectors are collected once per level via STAGE_REFLECTIONS display and then
 * rendered (recursively, level+1) before this level's own gbuffer pass, so the
 * transparent pass can sample the finished reflection textures.
 */
static void
scene_renderer_render_colors_internal (SehleSceneRenderer *rend, SehleRenderContext *ctx,
	SehleRenderTarget *output_target, unsigned int level,
	const float area[], const EleaMat3x4f *v2w, const EleaMat4x4f *proj, const EleaPlane3f *clip_plane,
	SehleRenderableImplementation *impl, SehleRenderableInstance *inst)
{
	double start_time;

	unsigned int gi[4];
	gi[0] = (unsigned int) (area[0] * rend->viewport_width);
	gi[1] = (unsigned int) (area[1] * rend->viewport_height);
	gi[2] = (unsigned int) (area[2] * rend->viewport_width);
	gi[3] = (unsigned int) (area[3] * rend->viewport_height);

	start_time = arikkei_get_time ();
	sehle_render_context_reset (ctx);
	/* Apply the renderer's own global ambient (reset defaults it to black).
	 * Mirrored scenes reuse the same ambient so reflections match. */
	ctx->global_ambient = rend->global_ambient;
	sehle_render_context_set_view (ctx, v2w, proj);
	if (clip_plane) ctx->clip_plane = *clip_plane;
	sehle_render_context_set_target (ctx, rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER]);
	sehle_render_context_set_viewport (ctx, gi[0], gi[1], gi[2], gi[3]);

	/* Shadow prepass: only for the main frame. Mirrored scenes share the main
	 * shadow maps and skip the prepass (the light pass falls back to unshadowed
	 * if a shadow texture was never written). */
	if (level == 0) {
		sehle_render_context_shadow_begin (ctx);
		sehle_render_context_display_frame (ctx, impl, inst, SEHLE_SCENE_RENDERER_OPAQUE | SEHLE_SCENE_RENDERER_TRANSPARENT, SEHLE_STAGE_SHADOW);
		sehle_render_context_render_shadows (ctx, impl, inst);
	}

	/* Collect reflectors and render their mirrored scenes. Reflectors are
	 * collected from the whole scene (STAGE_REFLECTIONS); each distinct plane is
	 * rendered once, into a half-resolution private target, and the resulting
	 * texture + transforms are recorded for the reflectors' material bind. */
	if (level < rend->mirror_levels) {
		sehle_render_context_display_frame (ctx, impl, inst, SEHLE_SCENE_RENDERER_ALL_LAYERS, SEHLE_STAGE_REFLECTIONS);
	}
	for (unsigned int i = 0; i < ctx->nreflections; i++) {
		SehleReflection *refl = &ctx->reflections[i];
		/* Mirrored camera + flipped projection.
		 *
		 * mirror(plane) * v2w is the physically correct planar reflection but is
		 * left-handed (det -1), which flips triangle winding (GL/Vulkan then
		 * cull the front faces and the mirrored scene shows hollow/empty). Restore
		 * right-handedness WITHOUT moving the camera by negating one column (X)
		 * of the projection: det(refl_proj * refl_v2w) becomes +1 again.
		 *
		 * Negating a projection column mirrors the rendered image horizontally,
		 * but the sampler is built from the same flipped projection
		 * (set_o2v_reflection below), so the mirror surfaces sample the texture
		 * with a matching horizontal mirror and the final result is the
		 * physically correct reflection. Only Vulkan's inherent clip-corrected-Y
		 * flip remains (handled in the mirror fragment, like the shadow lookup).
		 */
		EleaMat3x4f mirror;
		elea_mat3x4f_set_mirror (&mirror, &refl->plane);
		EleaMat3x4f refl_v2w;
		elea_mat3x4f_multiply (&refl_v2w, &mirror, v2w);

		EleaMat4x4f refl_proj = *proj;
		refl_proj.c[0] = -refl_proj.c[0];
		refl_proj.c[1] = -refl_proj.c[1];
		refl_proj.c[2] = -refl_proj.c[2];
		refl_proj.c[3] = -refl_proj.c[3];

		/* Clamp the mirrored scene to the mirror's front side: keep geometry on
		 * the mirror normal's positive side (the reflecting surface's visible
		 * side), clipping what lies behind the mirror. */
		EleaPlane3f refl_clip = refl->plane;

		/* Recurse: render this reflection's own reflectors first (mirror-in-
		 * mirror), using a dedicated context one level down. */
		if (i < SEHLE_SCENE_RENDERER_MAX_REFLECTIONS && level < SEHLE_SCENE_RENDERER_MAX_REFLECTION_LEVEL) {
			scene_renderer_render_colors_internal (rend, &rend->ctx_refl[level],
				rend->mirror_target[i], level + 1,
				area, &refl_v2w, &refl_proj, &refl_clip, impl, inst);
		}

		/* Record the finished texture + transforms on this reflection slot and
		 * hand it (and the surface-to-reflection transform) to each reflecting
		 * fragment that shares this plane, so its material can sample it in the
		 * transparent pass. */
		EleaMat3x4f refl_w2v;
		elea_mat3x4f_invert_normalized (&refl_w2v, &refl_v2w);
		sehle_render_context_set_reflection_texture (ctx, i, rend->mirror[i], &refl_w2v, &refl_proj);
		for (unsigned int f = 0; f < ctx->n_refl_frags; f++) {
			SehleReflectingFragment *frag = &ctx->refl_frags[f];
			if (frag->reflection != i) continue;
			EleaMat3x4f o2v_refl;
			elea_mat3x4f_multiply (&o2v_refl, &refl_w2v, &frag->r2w);
			sehle_material_reflecting_set_reflection (frag->mat_impl, frag->mat_inst, rend->mirror[i]);
			sehle_material_reflecting_set_o2v_reflection (frag->mat_impl, frag->mat_inst,
				&o2v_refl, &refl_proj, 0.0f, 0.0f, 1.0f, 1.0f);
		}
	}

	/* Clear everything */
	sehle_render_context_begin_frame (ctx, 1, 1, &EleaColor4fTransparent);
	/* Opaque layer objects to GBuffer */
	sehle_render_context_display_frame (ctx, impl, inst, SEHLE_SCENE_RENDERER_OPAQUE, SEHLE_STAGE_SOLID);
	sehle_render_context_render_gbuffer (ctx);
	sehle_render_context_finish_frame (ctx);
	if (rend->sync) glFinish ();
	rend->time_opaque = (float) (arikkei_get_time () - start_time);
	/* Ambient occlusion */
	float gf[4];
	gf[0] = (float) gi[0] / rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER]->width;
	gf[1] = (float) gi[1] / rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER]->height;
	gf[2] = (float) gi[2] / rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER]->width;
	gf[3] = (float) gi[3] / rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER]->height;
	// fixme: This a bit dangerous because we bind all textures and render to albedo (although do not read from it)
	start_time = arikkei_get_time ();
	sehle_render_context_bind_gbuf_textures (ctx, rend->textures[SEHLE_SCENE_RENDERER_GBUF_DEPTH],
		NULL, NULL, NULL, gf[0], gf[1], gf[2], gf[3]);
	/* Re-enter the GBuffer render pass to (multiply-blend) darkness into the
	 * albedo ambient factor. LOAD the color attachments (keep the geometry
	 * GBuffer) and test the shared depth read-only (Vulkan: read-only-depth
	 * layout; GL: depth write stays disabled so sampling the depth texture is
	 * not a write/read feedback loop). */
	sehle_render_target_deferred_set_load ((SehleRenderTargetDeferred *) rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER], 1, 1);
	sehle_render_context_begin_frame (ctx, 0, 0, &EleaColor4fBlack);
	sehle_render_context_display_frame (ctx, impl, inst, SEHLE_SCENE_RENDERER_OCCLUSION, SEHLE_STAGE_AMBIENT);
	sehle_render_context_render_occlusion (ctx);
	sehle_render_context_finish_frame (ctx);
	/* Restore clear-on-load for the next frame's geometry pass. */
	sehle_render_target_deferred_set_load ((SehleRenderTargetDeferred *) rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER], 0, 0);
	if (rend->sync) glFinish ();
	rend->time_occlusion = (float) (arikkei_get_time () - start_time);

	start_time = arikkei_get_time ();
	/* Light accumulation target (HDR framebuffer for the main frame, the private
	 * mirror color target for reflection levels). */
	sehle_render_context_set_target (ctx, output_target);
	sehle_render_context_set_viewport (ctx, gi[0], gi[1], gi[2], gi[3]);
	/* Clear colors, keep depth */
	sehle_render_context_begin_frame (ctx, 0, 1, &rend->fb_bg);

	//SehleRenderTargetDeferred *gtarget = (SehleRenderTargetDeferred *) rend->targets[SEHLE_SCENE_RENDERER_TARGET_GBUFFER];
	sehle_render_context_bind_gbuf_textures (ctx, rend->textures[SEHLE_SCENE_RENDERER_GBUF_DEPTH],
		rend->textures[SEHLE_SCENE_RENDERER_GBUF_NORMAL],
		rend->textures[SEHLE_SCENE_RENDERER_GBUF_ALBEDO_AMBIENT],
		rend->textures[SEHLE_SCENE_RENDERER_GBUF_SPECULAR_SHININESS], gf[0], gf[1], gf[2], gf[3]);

	// Lightmaps
	// The problem is, that UINT8 buffers do not support subtractive blend
	// Thus we better render lightmap here so we do not have to create FP16 SSAO buffers
	sehle_render_context_display_frame (ctx, impl, inst, SEHLE_SCENE_RENDERER_LIGHTS, SEHLE_STAGE_LIGHTS);
	// Lighting for opaque geometry
	sehle_render_context_render_lights (ctx);
	if (rend->sync) glFinish ();
	rend->time_lighting = (float) (arikkei_get_time () - start_time);

	/* Sky and transparent surfaces render into the same accumulation target
	 * (the framebuffer or a reflection target). They MUST stay inside the same
	 * render pass as the light accumulation: finish_frame ends the Vulkan render
	 * pass (and submits), so a separate begin/finish per stage would drop all
	 * draws after the lights pass on Vulkan. The render list accumulates across
	 * these three stages; render_context_render_list filters by material
	 * render_type, so the light-volume entries are not re-drawn. */
	// fixme: Sort out sky
	start_time = arikkei_get_time ();
	sehle_render_context_display_frame (ctx, impl, inst, SEHLE_SCENE_RENDERER_SKY, SEHLE_STAGE_TRANSPARENT);
	sehle_render_context_render_transparent (ctx);
	if (rend->sync) glFinish ();
	rend->time_sky = (float) (arikkei_get_time () - start_time);

	start_time = arikkei_get_time ();
	sehle_render_context_display_frame (ctx, impl, inst, SEHLE_SCENE_RENDERER_TRANSPARENT, SEHLE_STAGE_TRANSPARENT);
	sehle_render_context_render_transparent (ctx);
	if (rend->sync) glFinish ();
	rend->time_transparent = (float) (arikkei_get_time () - start_time);

	sehle_render_context_finish_frame (ctx);

	sehle_render_context_end (ctx);
}
