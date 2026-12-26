#define __SEHLE_MATERIAL_OCCLUSION_CPP__

/*
 * Libsehle
 *
 * Copyright (C) Lauris Kaplinski 2026
 */

#include <az/extend.h>

#include "GL/glew.h"

#include "engine.h"
#include <sehle/render-context.h>
#include "texture-2d.h"
#include "program.h"

#ifdef SEHLE_VULKAN
#include <sehle/vk/vulkan-material.h>
#endif

#include "program-occlusion.h"
#include "material-occlusion.h"

static void material_occlusion_class_init (SehleMaterialOcclusionClass *klass);
static void material_occlusion_init (SehleMaterialOcclusionClass *klass, SehleMaterialOcclusion *occ);

static void material_occlusion_bind (SehleMaterialImplementation *impl, SehleMaterialInstance *inst, SehleRenderContext *ctx, unsigned int render_type);
static void material_occlusion_update_programs (SehleMaterialInstance *inst, SehleEngine *engine);

unsigned int sehle_material_occlusion_type = 0;
SehleMaterialOcclusionClass *sehle_material_occlusion_class;

unsigned int
sehle_material_occlusion_get_type (void)
{
	if (!sehle_material_occlusion_type) {
		az_register_type (&sehle_material_occlusion_type, (const unsigned char *) "SehleMaterialOcclusion", AZ_TYPE_BLOCK,
			sizeof (SehleMaterialOcclusionClass), sizeof (SehleMaterialOcclusion), AZ_FLAG_ZERO_MEMORY,
			1, 0,
			(void (*) (AZClass *)) material_occlusion_class_init,
			(void (*) (const AZImplementation *, void *)) material_occlusion_init,
			NULL);
		sehle_material_occlusion_class = (SehleMaterialOcclusionClass *) az_type_get_class (sehle_material_occlusion_type);
	}
	return sehle_material_occlusion_type;
}

static void
material_occlusion_class_init (SehleMaterialOcclusionClass *klass)
{
	az_class_declare_interface ((AZClass *) klass, 0, SEHLE_TYPE_MATERIAL,
		ARIKKEI_OFFSET(SehleMaterialOcclusionClass, material_impl),
		ARIKKEI_OFFSET(SehleMaterialOcclusion, material_inst));
	klass->material_impl.bind = material_occlusion_bind;
}

static void
material_occlusion_init (SehleMaterialOcclusionClass *klass, SehleMaterialOcclusion *occ)
{
	sehle_material_setup (&occ->material_inst, SEHLE_MATERIAL_OCCLUSION_NUM_PROGRAMS, 0);
	occ->material_inst.render_stages = SEHLE_STAGE_AMBIENT;
	occ->material_inst.render_types = SEHLE_RENDER_AMBIENT;
	/* The proxy is rendered with DEPTH_GREATER, so only its *far* (behind-
	 * receiver) hemisphere contributes. That hemisphere is authored with
	 * reversed winding (elea_generate_sphere dir = -1) so it is front-facing
	 * under the default culling (SEHLE_CULL kept): the near hemisphere is
	 * back-facing and culled, the far hemisphere is front-facing and survives,
	 * and the multiplicative blend projects it onto the receiver. */
	occ->radius = 1.0f;
	occ->inner_radius = 0.5f;
	occ->strength = 1.0f;
}

static void
material_occlusion_bind (SehleMaterialImplementation *impl, SehleMaterialInstance *inst, SehleRenderContext *ctx, unsigned int render_type)
{
	SehleMaterialOcclusion *occ = SEHLE_MATERIAL_OCCLUSION_FROM_MATERIAL_INSTANCE (inst);
	if (!occ->material_inst.program_initialized) {
		material_occlusion_update_programs (&occ->material_inst, ctx->engine);
	}
	SehleProgram *prog = occ->material_inst.programs[SEHLE_MATERIAL_OCCLUSION_PROGRAM];
	sehle_render_context_set_program (ctx, prog);
	sehle_render_context_set_gbuffer_uniforms (ctx, prog, SEHLE_OCCLUSION_W2G, SEHLE_OCCLUSION_G2D_RPROJECTION);
	sehle_program_setUniform1f (prog, SEHLE_OCCLUSION_RADIUS, occ->radius);
	sehle_program_setUniform1f (prog, SEHLE_OCCLUSION_INNER_RADIUS, occ->inner_radius);
	sehle_program_setUniform1f (prog, SEHLE_OCCLUSION_STRENGTH, occ->strength);

	/* Sample the gbuffer depth for eye-space reconstruction of the receiver.
	 * GL: the depth is already bound to ctx->depthchannel; just set the sampler
	 * uniform. Vulkan: write it into the material descriptor set slot 0 (the
	 * sampler layout always matches the standard material layout). */
#ifdef SEHLE_VULKAN
	if (occ->material_inst.vk && ctx->gbuf_depth) {
		sehle_vk_material_set_sampler (occ->material_inst.vk, SEHLE_VK_SAMPLER_COLOR, &ctx->gbuf_depth->texture);
	}
#else
	if (ctx->depthchannel >= 0) sehle_program_setUniform1i (prog, SEHLE_OCCLUSION_DEPTH_SAMPLER, ctx->depthchannel);
#endif
}

static void
material_occlusion_update_programs (SehleMaterialInstance *inst, SehleEngine *engine)
{
	if (inst->programs[SEHLE_MATERIAL_OCCLUSION_PROGRAM]) az_object_unref (AZ_OBJECT (inst->programs[SEHLE_MATERIAL_OCCLUSION_PROGRAM]));
	inst->programs[SEHLE_MATERIAL_OCCLUSION_PROGRAM] = sehle_program_occlusion_get_reference (engine, 0, 1);
	inst->program_initialized = 1;
}

SehleMaterialOcclusion *
sehle_material_occlusion_new (SehleEngine *engine)
{
	return (SehleMaterialOcclusion *) az_instance_new (SEHLE_TYPE_MATERIAL_OCCLUSION);
}

void
sehle_material_occlusion_delete (SehleMaterialOcclusion *occ)
{
	az_instance_delete (SEHLE_TYPE_MATERIAL_OCCLUSION, occ);
}

void
sehle_material_occlusion_set_params (SehleMaterialOcclusion *occ, float radius, float inner_radius, float strength)
{
	occ->radius = radius;
	occ->inner_radius = inner_radius;
	occ->strength = strength;
}