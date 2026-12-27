#define __SEHLE_MATERIAL_MIRROR_CPP__

/*
 * Libsehle
 *
 * Copyright (C) Lauris Kaplinski 2026
 */

#include <az/extend.h>

#include <stdio.h>

#include "GL/glew.h"

#include "engine.h"
#include <sehle/render-context.h>
#include <sehle/texture-2d.h>
#include "program.h"
#include "shader.h"

#ifdef SEHLE_VULKAN
#include <sehle/vk/vulkan-material.h>
#endif

#include "material-reflecting.h"
#include "material-mirror.h"

/*
 * Single transparent-pass program. The mirror surface is a flat quad rendered
 * with alpha blending; it samples the reflection map (if present) and multiplies
 * it onto the tint.
 */

enum SehleMirrorUniforms {
	SEHLE_MIRROR_O2V_PROJECTION_REFLECTION = SEHLE_NUM_UNIFORMS,
	SEHLE_MIRROR_COLOR,
	SEHLE_MIRROR_HAS_REFLECTION,
	SEHLE_MIRROR_REFLECTION_SAMPLER,
	SEHLE_MIRROR_NUM_UNIFORMS
};

static const char *uniform_names[] = {
	"o2v_projection_reflection", "mirror_color", "has_reflection", "reflection_sampler"
};

enum {
	MIRROR_PROGRAM_TRANSPARENT,
	MIRROR_NUM_PROGRAMS
};

/* The mirror supplies the reflection through the reflecting interface; only the
 * reflection texture is needed (slot 0). */
#define MIRROR_NUM_TEXTURES 1

static SehleShader *
mirror_get_shader (SehleEngine *engine, unsigned int shader_type)
{
	char c[256];
	snprintf (c, 256, "Sehle::Mirror::%s", (shader_type == SEHLE_SHADER_VERTEX) ? "Vertex" : "Fragment");
	SehleShader *shader = sehle_engine_get_shader (engine, c, shader_type);
	if (!sehle_resource_is_initialized (&shader->resource)) {
		const char *sources[1];
		snprintf (c, 256, "#version 140\n#define %s\n", (shader_type == SEHLE_SHADER_VERTEX) ? "VS" : "FS");
		sources[0] = (shader_type == SEHLE_SHADER_VERTEX) ? "mirror-vertex.txt" : "mirror-fragment.txt";
		sehle_shader_build_from_header_files (shader, (const unsigned char *) c, -1, (const unsigned char **) sources, 1);
	}
	return shader;
}

static SehleProgram *
mirror_get_program (SehleEngine *engine)
{
	SehleProgram *prog = sehle_engine_get_program (engine, (const unsigned char *) "Sehle::Mirror", 1, 1, SEHLE_MIRROR_NUM_UNIFORMS);
	if (!sehle_resource_is_initialized (&prog->resource)) {
		SehleShader *vs = mirror_get_shader (engine, SEHLE_SHADER_VERTEX);
		SehleShader *fs = mirror_get_shader (engine, SEHLE_SHADER_FRAGMENT);
		sehle_program_add_shader (prog, vs);
		sehle_program_add_shader (prog, fs);
		az_object_unref ((AZObject *) vs);
		az_object_unref ((AZObject *) fs);
		sehle_program_set_uniform_names (prog, 0, SEHLE_NUM_UNIFORMS, (const unsigned char **) sehle_uniforms);
		sehle_program_set_uniform_names (prog, SEHLE_NUM_UNIFORMS, SEHLE_MIRROR_NUM_UNIFORMS - SEHLE_NUM_UNIFORMS, (const unsigned char **) uniform_names);
	}
	return prog;
}

static void material_mirror_class_init (SehleMaterialMirrorClass *klass);
static void material_mirror_init (SehleMaterialMirrorClass *klass, SehleMaterialMirror *mirror);
static void material_mirror_bind (SehleMaterialImplementation *impl, SehleMaterialInstance *inst, SehleRenderContext *ctx, unsigned int render_type);

unsigned int sehle_material_mirror_type = 0;
SehleMaterialMirrorClass *sehle_material_mirror_class;

unsigned int
sehle_material_mirror_get_type (void)
{
	if (!sehle_material_mirror_type) {
		az_register_type (&sehle_material_mirror_type, (const unsigned char *) "SehleMaterialMirror", AZ_TYPE_BLOCK,
			sizeof (SehleMaterialMirrorClass), sizeof (SehleMaterialMirror), AZ_FLAG_ZERO_MEMORY,
			1, 0,
			(void (*) (AZClass *)) material_mirror_class_init,
			(void (*) (const AZImplementation *, void *)) material_mirror_init,
			NULL);
		sehle_material_mirror_class = (SehleMaterialMirrorClass *) az_type_get_class (sehle_material_mirror_type);
	}
	return sehle_material_mirror_type;
}

static void
material_mirror_class_init (SehleMaterialMirrorClass *klass)
{
	az_class_declare_interface ((AZClass *) klass, 0, SEHLE_TYPE_MATERIAL_REFLECTING,
		ARIKKEI_OFFSET(SehleMaterialMirrorClass, reflecting_impl),
		ARIKKEI_OFFSET(SehleMaterialMirror, reflecting_inst));
	klass->reflecting_impl.material_impl.bind = material_mirror_bind;
}

static void
material_mirror_init (SehleMaterialMirrorClass *klass, SehleMaterialMirror *mirror)
{
	sehle_material_setup (&mirror->reflecting_inst.material_inst, MIRROR_NUM_PROGRAMS, MIRROR_NUM_TEXTURES);
	/* Mirrors are transparent-pass surfaces (alpha-blended reflection); they
	 * read the gbuffer depth (LESS) but must not write it. SEHLE_MATERIAL_REFLECTION
	 * is set by the reflecting interface init, so static_mesh_display collects
	 * the reflection request via STAGE_REFLECTIONS. */
	mirror->reflecting_inst.material_inst.render_stages = SEHLE_STAGE_TRANSPARENT | SEHLE_STAGE_REFLECTIONS;
	mirror->reflecting_inst.material_inst.render_types = SEHLE_RENDER_TRANSPARENT;
	sehle_render_flags_set (&mirror->reflecting_inst.material_inst.state_flags, SEHLE_BLEND);
	sehle_render_flags_clear (&mirror->reflecting_inst.material_inst.state_flags, SEHLE_DEPTH_WRITE);
	mirror->color = EleaColor4fWhite;
}

static void
material_mirror_bind (SehleMaterialImplementation *impl, SehleMaterialInstance *inst, SehleRenderContext *ctx, unsigned int render_type)
{
	SehleMaterialMirror *mirror = SEHLE_MATERIAL_MIRROR_FROM_MATERIAL_INSTANCE (inst);
	if (!mirror->reflecting_inst.material_inst.programs[MIRROR_PROGRAM_TRANSPARENT]) {
		mirror->reflecting_inst.material_inst.programs[MIRROR_PROGRAM_TRANSPARENT] = mirror_get_program (ctx->engine);
	}
	SehleProgram *prog = inst->programs[MIRROR_PROGRAM_TRANSPARENT];
	sehle_render_context_set_program (ctx, prog);

	/* Reflection transform (bias * proj * o2v_refl, already maps to [0..1] UV). */
	sehle_program_setUniformMatrix4fv (prog, SEHLE_MIRROR_O2V_PROJECTION_REFLECTION, 1, mirror->reflecting_inst.o2v_projection.c);

	/* Surface tint + opacity. */
	sehle_program_setUniform4fv (prog, SEHLE_MIRROR_COLOR, 1, mirror->color.c);

	/* No reflection texture when the recursion cut off; fall back to gray. */
	SehleTexture2D *reflection = (SehleTexture2D *) mirror->reflecting_inst.material_inst.textures[SEHLE_MATERIAL_REFLECTING_TEXTURE_REFLECTION];
	float has_reflection = reflection ? 1.0f : 0.0f;
	sehle_program_setUniform1f (prog, SEHLE_MIRROR_HAS_REFLECTION, has_reflection);

#ifdef SEHLE_VULKAN
	if (mirror->reflecting_inst.material_inst.vk) {
		sehle_vk_material_set_sampler (mirror->reflecting_inst.material_inst.vk, SEHLE_VK_SAMPLER_COLOR,
			(SehleTexture *) reflection);
	}
#else
	/* Vulkan: reflection_sampler is written into the material descriptor set
	 * above; GL binds the texture to a channel and sets the sampler uniform. */
	sehle_material_instance_bind_texture (&mirror->reflecting_inst.material_inst, ctx, MIRROR_PROGRAM_TRANSPARENT,
		SEHLE_MATERIAL_REFLECTING_TEXTURE_REFLECTION, SEHLE_MIRROR_REFLECTION_SAMPLER);
#endif
}

SehleMaterialMirror *
sehle_material_mirror_new (SehleEngine *engine)
{
	return (SehleMaterialMirror *) az_instance_new (SEHLE_TYPE_MATERIAL_MIRROR);
}

void
sehle_material_mirror_delete (SehleMaterialMirror *mirror)
{
	az_instance_delete (SEHLE_TYPE_MATERIAL_MIRROR, mirror);
}

void
sehle_material_mirror_set_color (SehleMaterialMirror *mirror, const EleaColor4f *color)
{
	arikkei_return_if_fail (mirror != NULL);
	mirror->color = *color;
}