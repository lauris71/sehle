#define __SEHLE_PROGRAM_OCCLUSION_CPP__

/*
 * Libsehle
 *
 * Copyright (C) Lauris Kaplinski 2007-2021
 */

#include <stdio.h>

#include "engine.h"
#include <sehle/render-context.h>
#include "shader.h"

#include "program-occlusion.h"

static SehleShader *
occlusion_get_shader (SehleEngine *engine, unsigned int shader_type, unsigned int max_instances)
{
	char c[256];
	snprintf (c, 256, "Sehle::OcclusionProgram::%s__I%u",
		(shader_type == SEHLE_SHADER_VERTEX) ? "Vertex" : "Fragment",
		max_instances);
	SehleShader *shader = sehle_engine_get_shader (engine, c, shader_type);
	if (!sehle_resource_is_initialized (&shader->resource)) {
		const char *sources[1];
		snprintf (c, 256, "#version 140\n#define %s\n",
			(shader_type == SEHLE_SHADER_VERTEX) ? "VS" : "FS");
		sources[0] = (shader_type == SEHLE_SHADER_VERTEX) ? "occlusion-vertex.txt" : "occlusion-fragment.txt";
		sehle_shader_build_from_header_files (shader, (const unsigned char *) c, -1, (const unsigned char **) sources, 1);
	}
	return shader;
}

/* Occlusion-only uniforms, following the standard material prefix. */
static const char *uniforms[] = {
	"map_rprojection", "viewportinv",
	"depthSampler",
	"radius", "inner_radius", "strength"
};

SehleProgram *
sehle_program_occlusion_get_reference (SehleEngine *engine, unsigned int flags, unsigned int max_instances)
{
	char c[256];
	snprintf (c, 256, "Sehle::OcclusionProgram__I%u",
		max_instances);
	SehleProgram *prog = sehle_engine_get_program (engine, c, 1, 2, SEHLE_OCCLUSION_NUM_UNIFORMS);
	if (!sehle_resource_is_initialized (&prog->resource)) {
		SehleShader *vs = occlusion_get_shader (engine, SEHLE_SHADER_VERTEX, max_instances);
		SehleShader *fs = occlusion_get_shader (engine, SEHLE_SHADER_FRAGMENT, max_instances);
		sehle_program_add_shader (prog, vs);
		sehle_program_add_shader (prog, fs);
		az_object_unref ((AZObject *) vs);
		az_object_unref ((AZObject *) fs);
		sehle_program_set_uniform_names (prog, 0, SEHLE_NUM_UNIFORMS, (const unsigned char **) sehle_uniforms);
		sehle_program_set_uniform_names (prog, SEHLE_NUM_UNIFORMS,
			SEHLE_OCCLUSION_NUM_UNIFORMS - SEHLE_NUM_UNIFORMS, (const unsigned char **) uniforms);
	}
	return prog;
}

void
sehle_program_occlusion_bind_instance (SehleProgram *prog, SehleRenderContext *ctx, float radius, float inner_radius, float strength)
{
	sehle_program_setUniform1f (prog, SEHLE_OCCLUSION_RADIUS, radius);
	sehle_program_setUniform1f (prog, SEHLE_OCCLUSION_INNER_RADIUS, inner_radius);
	sehle_program_setUniform1f (prog, SEHLE_OCCLUSION_STRENGTH, strength);
}