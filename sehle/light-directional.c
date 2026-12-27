#define __SEHLE_LIGHT_DIRECTIONAL_C__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2015
//

#include "GL/glew.h"

#include <math.h>
#include <string.h>

#include "engine.h"
#include "index-buffer.h"
#include "program.h"
#include <sehle/render-context.h>
#include "render-target.h"
#include <sehle/render-target-texture.h>
#include "shader.h"
#include <sehle/texture-2d.h>
#include <sehle/vertex-array.h>
#include <sehle/vertex-buffer.h>

#include <sehle/light-directional.h>

#ifdef SEHLE_VULKAN
#include <sehle/vk/vulkan-material.h>
#endif

static void directional_light_implementation_init (SehleDirectionalLightImplementation *impl);
static void directional_light_instance_init (SehleDirectionalLightImplementation *impl, SehleDirectionalLightInstance *dlight);

/* Material implementation */
static void directional_light_bind (SehleMaterialImplementation *impl, SehleMaterialInstance *inst, SehleRenderContext *ctx, unsigned int render_type);
static void directional_light_render (SehleRenderableImplementation *impl, SehleRenderableInstance *inst, SehleRenderContext *ctx, SehleProgram *prog, unsigned int render_type, void *data);
/* Light implementation */
static void dirl_setup_forward (SehleLightImplementation *impl, SehleLightInstance *inst, SehleRenderContext *ctx);
static void dirl_render_shadow (SehleLightImplementation *impl, SehleLightInstance *inst, SehleRenderContext *ctx);
static void dirl_set_shadow_lookup (SehleLightImplementation *impl, SehleLightInstance *inst, SehleRenderContext *ctx,
	SehleShadowPass *pass, unsigned int pass_index, const EleaAABox3f *caster_bbox);

enum Attributes {
	VERTEX, NUM_ATTRIBUTES
};

static const char *attribute_names[] = {
	"vertex"
};

unsigned int directional_light_type = 0;
SehleDirectionalLightClass *directional_light_class = NULL;

unsigned int
sehle_directional_light_get_type (void)
{
	if (!directional_light_type) {
		directional_light_class = (SehleDirectionalLightClass *) az_register_interface_type (&directional_light_type, (const unsigned char *) "SehleDirectionalLight", SEHLE_TYPE_LIGHT,
			sizeof (SehleDirectionalLightClass), sizeof (SehleDirectionalLightImplementation), sizeof (SehleDirectionalLightInstance), 0,
			0, 0,
			NULL,
			(void (*) (AZImplementation *)) directional_light_implementation_init,
			(void (*) (const AZImplementation *, void *)) directional_light_instance_init,
			NULL);
	}
	return directional_light_type;
}

static void
directional_light_implementation_init (SehleDirectionalLightImplementation *impl)
{
	impl->light_impl.setup_forward = dirl_setup_forward;
	impl->light_impl.render_shadow = dirl_render_shadow;
	impl->light_impl.set_shadow_lookup = dirl_set_shadow_lookup;
	/* Material implementation */
	impl->light_impl.material_impl.bind = directional_light_bind;
	impl->light_impl.renderable_impl.render = directional_light_render;
}

static void
directional_light_instance_init (SehleDirectionalLightImplementation *impl, SehleDirectionalLightInstance *dlight)
{
	unsigned int i;
	for (i = 0; i < 4; i++) {
		dlight->shadow.proj[i] = EleaMat4x4fIdentity;
		dlight->shadow.viewport[i] = elea_vec4f_from_xyzw (0, 0, 1, 1);
		dlight->shadow.splits[i] = -INFINITY;
		dlight->receiver_bbox[i] = EleaAABox3fEmpty;
	}
	dlight->shadow.l2w = EleaMat3x4fIdentity;
	dlight->shadow_view = EleaMat3x4fIdentity;
	dlight->shadow_projection = EleaMat4x4fIdentity;
}

static void
dirl_setup_forward (SehleLightImplementation *impl, SehleLightInstance *inst, SehleRenderContext *ctx)
{
	SehleDirectionalLightImplementation *dirl_impl = (SehleDirectionalLightImplementation *) impl;
	SehleDirectionalLightInstance *dirl_inst = (SehleDirectionalLightInstance *) inst;
	/* Use negative Z with W = 0 as light position */
	EleaVec3f z_world, z_eye;
	elea_mat3x4f_get_col_vec(&z_world, &inst->l2w, 2);
	elea_mat3x4f_transform_vec3(&z_eye, &ctx->w2v, &z_world);
	inst->info.pos = elea_vec4f_from_xyzw(z_eye.x, z_eye.y, z_eye.z, 0);
	inst->info.dir = EleaVec3fX;
}

static void
dirl_render_shadow (SehleLightImplementation *impl, SehleLightInstance *inst, SehleRenderContext *ctx)
{
	SehleDirectionalLightInstance *dirl = (SehleDirectionalLightInstance *) inst;

	unsigned int n = inst->num_splits ? inst->num_splits : 1;

	/* Resolve shadow storage: a pool/atlas provider (get_shadow_texture) or a
	 * private per-light depth target. A NULL result skips shadowing this frame. */
	SehleRenderTarget *target = NULL;
	SehleTexture2D *depth = sehle_light_get_shadow_texture (impl, inst, ctx, &target);
	if (!depth || !target) return;
	sehle_light_instance_set_shadow_texture (inst, (SehleTexture *) depth, NULL);

	/* Camera frustum corners in view space. */
	EleaVec3f corners[8];
	elea_mat4x4f_get_corners_of_rev_projection (corners, &ctx->rproj);

	/* Shadow-space view, positioned at the camera and looking along the light
	 * direction (standard tight-frustum CSM framing). This is a *dedicated*
	 * view matrix, not the light's l2w: a directional light has no intrinsic
	 * position, so the shadow camera is centered on the main camera to keep the
	 * whole frustum in a well-defined depth range. */
	EleaVec3f p1;
	elea_mat3x4f_get_translation (&p1, &ctx->v2w);        // camera position
	EleaVec3f dir;
	elea_mat3x4f_get_col_vec (&dir, &inst->l2w, 2);       // light -z (toward light)
	EleaVec3f p0 = elea_vec3f_add (p1, dir);              // eye = camera + dir
	EleaVec3f up;
	elea_mat3x4f_get_col_vec (&up, &ctx->v2w, 2);         // camera up
	EleaMat3x4f l2w_shadow;
	elea_mat3x4f_set_look_at (&l2w_shadow, &p0, &p1, &up);

	EleaMat3x4f w2l;
	elea_mat3x4f_invert_normalized (&w2l, &l2w_shadow);
	EleaMat3x4f v2l;
	elea_mat3x4f_multiply (&v2l, &w2l, &ctx->v2w);

	/* Logarithmic cascade split factors. */
	float near = -corners[0].z;
	float far = -corners[4].z;
	float rsplits[5];
	for (int i = 0; i < 5; i++) {
		float factor = i / 4.0f;
		float s0 = factor;
		float s1 = factor;
		if (near > 0.0f && far > near) {
			s1 = near * (expf (factor * (logf (far) - logf (near))) - 1.0f) / (far - near);
		}
		rsplits[i] = 0.002f * s0 + (1.0f - 0.002f) * s1;
	}

	EleaMat4x4f shadow_proj[4];
	float split_z[3];
	for (unsigned int i = 0; i < n; i++) {
		EleaVec3f c[8];
		if (n == 1) {
			/* Single split: cover the whole view frustum (the log-split factors
			 * divide it into 4 cascade slabs, so a 1-split shadow must use the
			 * full near..far range instead of the first 2% slab). */
			memcpy (c, corners, sizeof (c));
		} else {
			for (int j = 0; j < 4; j++) {
				EleaVec3f d = elea_vec3f_sub (corners[4 + j], corners[j]);
				EleaVec3f s = elea_vec3f_mul (d, rsplits[i]);
				c[j] = elea_vec3f_add (corners[j], s);
				s = elea_vec3f_mul (d, rsplits[i + 1]);
				c[4 + j] = elea_vec3f_add (corners[j], s);
			}
		}
		if (i < 3) split_z[i] = c[4].z;
		EleaAABox3f bbox = EleaAABox3fEmpty;
		for (unsigned int j = 0; j < 8; j++) {
			elea_aabox3f_grow_p_mat (&bbox, &bbox, &c[j], &v2l);
		}
		/* Keep the receiver-only bbox for the later near-plane refit; the loose
		 * projection used for scheduling/culling extends the near side by a
		 * generous margin so close casters are not culled out during collection. */
		dirl->receiver_bbox[i] = bbox;
		float lightdistance = 10.0f;
		elea_mat4x4f_set_ortho (&shadow_proj[i], bbox.c[0], bbox.c[3], bbox.c[1], bbox.c[4], -bbox.c[5] - lightdistance, -bbox.c[2]);
	}
	/* Cascade split depths drive the lookup; they are fit-independent (computed
	 * from the camera near/far + log split factors) so they are written once at
	 * schedule time. The view->shadow lookup matrices themselves are composed at
	 * light time (see directional_light_render) from the fitted projections once
	 * each pass's near plane has been refit by set_shadow_lookup. */
	if (n == 1) {
		dirl->shadow.splits[0] = split_z[0];
		dirl->shadow.splits[1] = dirl->shadow.splits[2] = dirl->shadow.splits[3] = -INFINITY;
	} else {
		for (int i = 0; i < 3; i++) dirl->shadow.splits[i] = split_z[i];
		dirl->shadow.splits[3] = -INFINITY;
	}

	/* Describe + schedule the shadow request: one pass per cascade, split across
	 * the map quadrants (1x1 grid for a single split, 2x2 for four). */
	SehleShadowRequest req;
	memset (&req, 0, sizeof (req));
	req.light = inst;
	req.light_impl = impl;
	req.target = target;
	req.depth = depth;
	req.caster_mask = inst->shadow_mask;
	req.caster_stages = inst->shadow_stages;
	req.n_passes = n;

	unsigned int grid = (n == 4) ? 2 : 1;
	float q = 1.0f / (float) grid;
	for (unsigned int i = 0; i < n; i++) {
		SehleShadowPass *p = &req.passes[i];
		p->l2w = l2w_shadow;
		p->proj = shadow_proj[i];
		unsigned int ix = i % grid;
		unsigned int iy = i / grid;
		elea_vec4fp_set_xyzw (&p->viewport, ix * q, iy * q, (ix + 1) * q, (iy + 1) * q);
		p->face = 0;
		p->density = 0;
		/* Persist the camera-independent shadow settings: the fitted projection
		 * (loose near until set_shadow_lookup refits it) and its viewport. */
		dirl->shadow.l2w = l2w_shadow;
		dirl->shadow.proj[i] = shadow_proj[i];
		dirl->shadow.viewport[i] = p->viewport;
	}
	sehle_render_context_schedule_shadow (ctx, &req);

	/* Keep the shadow camera view + projection for debug ("see as the light
	 * sees": the shadow map is rendered from this view, not the light's l2w). */
	dirl->shadow_projection = shadow_proj[0];
	dirl->shadow_view = l2w_shadow;

	/* The light instance now owns its own reference (via set_shadow_texture). */
	az_object_unref ((AZObject *) depth);
}

/* Compose one cascade's view->shadow lookup from a fitted projection and its
 * viewport: v2s = bias(viewport) * proj * v2l, where bias maps light-space NDC
 * [-1,1] into the cascade's viewport rectangle within the shadow map ([0..1]).
 * The bias depends only on the viewport, and the v2l term is the only
 * view-dependent factor, so this can be rebuilt per light pass from the current
 * (main or mirrored) view. */
static void
dirl_compute_lookup (EleaMat4x4f *v2s, const EleaMat4x4f *proj,
	const EleaVec4f *viewport, const EleaMat3x4f *v2l)
{
	float qx = viewport->c[2] - viewport->c[0];
	float qy = viewport->c[3] - viewport->c[1];
	EleaMat4x4f bias = {
		0.5f * qx, 0, 0, 0,
		0, 0.5f * qy, 0, 0,
		0, 0, 0.5f, 0,
		0.5f * qx + viewport->c[0], 0.5f * qy + viewport->c[1], 0.5f, 1
	};
	EleaMat4x4f b;
	elea_mat4x4f_multiply (&b, &bias, proj);
	elea_mat4x4f_multiply_mat3x4 (v2s, &b, v2l);
}

static void
dirl_set_shadow_lookup (SehleLightImplementation *impl, SehleLightInstance *inst, SehleRenderContext *ctx,
	SehleShadowPass *pass, unsigned int pass_index, const EleaAABox3f *caster_bbox)
{
	SehleDirectionalLightInstance *dirl = (SehleDirectionalLightInstance *) inst;
	(void) ctx;

	/* Transform the world-space caster bbox into this pass's light space. */
	EleaMat3x4f w2l;
	elea_mat3x4f_invert_normalized (&w2l, &pass->l2w);
	EleaAABox3f caster_light = EleaAABox3fEmpty;
	if (caster_bbox && !elea_aabox3f_is_empty ((EleaAABox3f *) caster_bbox)) {
		for (int j = 0; j < 8; j++) {
			EleaVec3f corner;
			corner.x = elea_aabox3f_corner_x (caster_bbox, j);
			corner.y = elea_aabox3f_corner_y (caster_bbox, j);
			corner.z = elea_aabox3f_corner_z (caster_bbox, j);
			elea_aabox3f_grow_p_mat (&caster_light, &caster_light, &corner, &w2l);
		}
	}

	/* Refit this pass's near plane to the closest caster: the union of the
	 * receiver slab bbox and the caster bbox gives the tight light-space extent,
	 * so the near side hugs the closest caster instead of a fixed margin. The
	 * resulting fitted projection is persisted; the actual view->shadow lookup
	 * is composed at light time from the current view (see directional_light_render). */
	EleaAABox3f fit = dirl->receiver_bbox[pass_index];
	if (!elea_aabox3f_is_empty (&caster_light)) {
		elea_aabox3f_union (&fit, &fit, &caster_light);
	}
	elea_mat4x4f_set_ortho (&pass->proj, fit.c[0], fit.c[3], fit.c[1], fit.c[4], -fit.c[5], -fit.c[2]);
	dirl->shadow.proj[pass_index] = pass->proj;

	if (pass_index == 0) dirl->shadow_projection = pass->proj;
}

static void
directional_light_bind (SehleMaterialImplementation *impl, SehleMaterialInstance *inst, SehleRenderContext *ctx, unsigned int render_type)
{
	SehleDirectionalLightInstance *dlight = SEHLE_DIRECTIONAL_LIGHT_FROM_MATERIAL_INSTANCE (inst);
	EleaVec3f l_dir;
	sehle_light_bind_common (&dlight->light_inst, ctx);

	/* Light position */
	EleaVec3f z_world, z_eye;
	elea_mat3x4f_get_col_vec(&z_world, &dlight->light_inst.l2w, 2);
	elea_mat3x4f_transform_vec3(&z_eye, &ctx->w2v, &z_world);
	EleaVec4f light_pos = {z_eye.x, z_eye.y, z_eye.z, 0};
	sehle_program_setUniform4fv (inst->programs[0], SEHLE_LIGHT_LIGHTPOS, 1, light_pos.c);

	elea_mat3x4f_get_col_vec (&l_dir, &dlight->light_inst.l2w, 2);
	l_dir = elea_vec3f_inv (l_dir);
	elea_mat3x4f_transform_vec3 (&l_dir, &ctx->w2v, &l_dir);
	sehle_program_setUniform3fv (inst->programs[0], SEHLE_LIGHT_LIGHTDIR, 1, l_dir.c);
}

static void
directional_light_render (SehleRenderableImplementation *impl, SehleRenderableInstance *inst, SehleRenderContext *ctx, SehleProgram *prog, unsigned int render_type, void *data)
{
	SehleDirectionalLightInstance *dirl_inst = SEHLE_DIRECTIONAL_LIGHT_FROM_RENDERABLE_INSTANCE (inst);
	int shadow_channel = -1;
	int density_channel = -1;

	/* Shadow maps are rendered by sehle_render_context_render_shadows before the
	 * light pass (scheduled from ::display via shadow_mask). The light pass only
	 * samples the already-written shadow/density textures here. */

	/* fixme: Because we set shadow texture the program flags change and prog is not correct anymore */
	/* fixme: Think how to handle it */
	prog = dirl_inst->light_inst.material_inst.programs[0];

	//sehle_material_invoke_bind (impl, inst, ctx, render_type);
	if (dirl_inst->light_inst.shadow && (dirl_inst->light_inst.program_flags & SEHLE_PROGRAM_LIGHT_HAS_SHADOW)) {
		//shadow_channel = sehle_render_context_set_texture (ctx, NULL);
		shadow_channel = sehle_render_context_set_texture (ctx, dirl_inst->light_inst.shadow);
		if (shadow_channel >= 0) {
			sehle_texture_2d_bind_shadow ((SehleTexture2D *) dirl_inst->light_inst.shadow, shadow_channel);
			sehle_program_setUniform1i (prog, SEHLE_LIGHT_SHADOW_SAMPLER, shadow_channel);
		}
#ifdef SEHLE_VULKAN
		/* Write the shadow depth texture (comparison sampler + read-only depth
		 * layout) into the light descriptor set. Per-light shadow textures share
		 * the engine's light set; correct for a single shadow-casting light (a
		 * general per-light descriptor set is deferred). */
		if (ctx->engine->vk) {
			sehle_vk_light_set_sampler (ctx->engine->vk, SEHLE_VK_LIGHT_BINDING_SHADOW, dirl_inst->light_inst.shadow);
		}
#endif
	}
	if (dirl_inst->light_inst.density && (dirl_inst->light_inst.program_flags & SEHLE_PROGRAM_LIGHT_HAS_DENSITY)) {
		density_channel = sehle_render_context_set_texture (ctx, dirl_inst->light_inst.density);
		if (density_channel >= 0) {
			sehle_texture_bind (dirl_inst->light_inst.density, density_channel);
			sehle_program_setUniform1i (prog, SEHLE_LIGHT_DENSITY_SAMPLER, density_channel);
		}
#ifdef SEHLE_VULKAN
		if (ctx->engine->vk) {
			sehle_vk_light_set_sampler (ctx->engine->vk, SEHLE_VK_LIGHT_BINDING_DENSITY, dirl_inst->light_inst.density);
		}
#endif
	}

	// We have to set composite transformation for each light separately
	EleaMat4x4f l_proj;
	elea_mat4x4f_set_ortho_wh (&l_proj, 2, 2, -1, 1);
	sehle_program_setUniformMatrix4fv (prog, SEHLE_LIGHT_L2W_W2V_PROJECTION, 1, l_proj.c);
	// programs[programtype]->setUniformMatrix4fv (L2W_W2V_PROJECTION, 1, Elea::Matrix4x4fIdentity);
	// Same for shadow lookup
	// sehle_program_setUniformMatrix4fv (inst->programs[0], E2S, 1, e2s[light]);

	/* The shadow *map* is shared with the main frame, but the view->light map
	 * (v2l = w2l * v2w) is view-dependent. A reflected scene renders through a
	 * mirrored camera (ctx->v2w = mirror * v2w), so reusing the main camera's
	 * cached lookup would sample the shadow map at the mirrored object's position
	 * instead of the real object it reflects. Rebuild every cascade's lookup from
	 * the fitted settings + the current view so reflections test the correct
	 * light-space position. */
	unsigned int n_splits = dirl_inst->light_inst.num_splits ? dirl_inst->light_inst.num_splits : 1;
	EleaMat3x4f w2l;
	elea_mat3x4f_invert_normalized (&w2l, &dirl_inst->shadow.l2w);
	EleaMat3x4f v2l;
	elea_mat3x4f_multiply (&v2l, &w2l, &ctx->v2w);
	EleaMat4x4f v2s[4];
	for (unsigned int i = 0; i < n_splits; i++) {
		dirl_compute_lookup (&v2s[i], &dirl_inst->shadow.proj[i], &dirl_inst->shadow.viewport[i], &v2l);
	}
	sehle_program_setUniformMatrix4fv (prog, E2S, n_splits, v2s[0].c);
	sehle_program_setUniform1fv (prog, SEHLE_LIGHT_SPLITS, n_splits, dirl_inst->shadow.splits);

	sehle_vertex_array_render_triangles (dirl_inst->light_inst.va, 1, 0, dirl_inst->light_inst.va->ibuf->buffer.n_elements);
}

void
sehle_directional_light_setup (SehleDirectionalLightInstance *dlight, SehleEngine *engine, float priority, unsigned int num_splits)
{
	sehle_material_setup (&dlight->light_inst.material_inst, 1, 0);
	dlight->light_inst.renderable_inst.bbox = EleaAABox3fInfinite;
	dlight->light_inst.priority = priority;

	dlight->light_inst.program_flags = SEHLE_PROGRAM_LIGHT_DIRECTIONAL;
	dlight->light_inst.num_splits = num_splits;

	dlight->light_inst.va = sehle_engine_get_standard_geometry (engine, SEHLE_GEOMETRY_UNIT_CUBE_INSIDE);
}
