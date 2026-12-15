#define __SEHLE_PROGRAM_C__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2007-2011
//

#ifdef DEBUG_OPENGL
static const int debug = 1;
#else
static const int debug = 0;
#endif

#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>

#include "GL/glew.h"

#include <az/extend.h>

#include "engine.h"
#include <sehle/material.h>
#include "shader.h"
#include <sehle/vertex-buffer.h>

#include "program.h"

#ifdef SEHLE_VULKAN
#include <sehle/vk/vulkan-internal.h>
#include <sehle/vk/vulkan-shader.h>
#endif

const char *sehle_attribute_names[] = {
	"vertex", "normal", "texcoord", "texcoord1", "color", "properties", "bones", "weights"
};

const char *sehle_uniforms[] = {
	"o2v", "projection", "o2v_projection", "clip_plane", "as2s"
};

struct _SehleProgramVariable {
	const unsigned char *name;
	int location;
};

static void program_class_init (SehleProgramClass *klass);
static void program_init (SehleProgramClass *klass, SehleProgram *prog);
static void program_finalize (SehleProgramClass *klass, SehleProgram *prog);

static void program_shutdown (AZObject *obj);
static void program_build (SehleResource *res);

#ifdef SEHLE_VULKAN
static void program_build_vk (SehleProgram *prog);
#endif

static void detach_all (SehleProgram *prog);
static void link (SehleProgram *prog);

static unsigned int program_type = 0;
static SehleProgramClass *program_class = NULL;
static SehleResourceClass *parent_class = NULL;

unsigned int
sehle_program_get_type (void)
{
	if (!program_type) {
		program_class = (SehleProgramClass *) az_register_type (&program_type, (const unsigned char *) "SehleProgram", SEHLE_TYPE_RESOURCE, sizeof (SehleProgramClass), sizeof (SehleProgram), 0,
			0, 0,
			(void (*) (AZClass *)) program_class_init,
			(void (*) (const AZImplementation *, void *)) program_init,
			(void (*) (const AZImplementation *, void *)) program_finalize);
		parent_class = (SehleResourceClass *) az_class_parent((AZClass *) program_class);
	}
	return program_type;
}

static void
program_class_init (SehleProgramClass *klass)
{
	klass->resource_class.active_object_class.object_class.shutdown = program_shutdown;
	klass->resource_class.build = program_build;
}

static void
program_init (SehleProgramClass *klass, SehleProgram *prog)
{
	az_object_list_setup (&prog->shaders, SEHLE_TYPE_SHADER);
}

static void
program_finalize (SehleProgramClass *klass, SehleProgram *prog)
{
	az_object_list_release (&prog->shaders);
}

static void
program_shutdown (AZObject *obj)
{
	SehleProgram *prog = (SehleProgram *) obj;
	detach_all (prog);
	az_object_list_clear (&prog->shaders);
	if (prog->uniforms) {
		free (prog->uniforms);
		prog->uniforms = NULL;
	}
	parent_class->active_object_class.object_class.shutdown (obj);
}

static void
program_build (SehleResource *res)
{
	SehleProgram *prog = (SehleProgram *) res;
#ifdef SEHLE_VULKAN
	program_build_vk (prog);
#else
	if (prog->resource.gl_handle) detach_all (prog);
	link (prog);
#endif
}

#ifdef SEHLE_VULKAN
static void
program_build_vk (SehleProgram *prog)
{
	SehleResource *res = &prog->resource;
	unsigned int n_vertex = 0;
	unsigned int n_fragment = 0;

	for (unsigned int i = 0; i < prog->shaders.size; i++) {
		SehleShader *shader = (SehleShader *) prog->shaders.objects[i];
		if (sehle_resource_is_modified (&shader->resource)) {
			sehle_resource_build (&shader->resource);
		}
		if (sehle_resource_is_invalid (&shader->resource) || !shader->vk) {
			fprintf (stderr, "SehleVulkan: program %s has an invalid shader\n", prog->resource.id);
			sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_INVALID);
			return;
		}
		if (shader->shader_type == SEHLE_SHADER_VERTEX) n_vertex += 1;
		else if (shader->shader_type == SEHLE_SHADER_FRAGMENT) n_fragment += 1;
		else {
			fprintf (stderr, "SehleVulkan: program %s has unsupported shader type %u\n", prog->resource.id, shader->shader_type);
			sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_INVALID);
			return;
		}
	}

	if ((n_vertex != 1) || (n_fragment != 1)) {
		fprintf (stderr, "SehleVulkan: program %s needs exactly 1 vertex + 1 fragment shader (got %u/%u)\n",
			prog->resource.id, n_vertex, n_fragment);
		sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_INVALID);
		return;
	}

	sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_READY);
}
#endif

static void
link (SehleProgram *prog)
{
	unsigned int i;
	if (sehle_resource_is_invalid (&prog->resource)) return;
	if (prog->resource.gl_handle) return;
	if (debug > 1) fprintf (stderr, "Program::link: Program %s...\n", prog->resource.id);
	prog->resource.gl_handle = glCreateProgram ();
	if (!prog->resource.gl_handle) {
		sehle_resource_set_sate (&prog->resource, SEHLE_RESOURCE_STATE_INVALID);
		return;
	}
	/* fixme: Manage attachment programs from material side */
	glBindFragDataLocation (prog->resource.gl_handle, 0, "color_fragment");
	glBindFragDataLocation (prog->resource.gl_handle, 0, "normal_fragment");
	glBindFragDataLocation (prog->resource.gl_handle, 1, "albedo_fragment");
	glBindFragDataLocation (prog->resource.gl_handle, 2, "specular_shininess_fragment");

	for (i = 0; i < SEHLE_NUM_ATTRIBUTE_NAMES; i++) {
		glBindAttribLocation (prog->resource.gl_handle, i, sehle_attribute_names[i]);
	}

	//glBindFragDataLocation (prog->gl_handle, 3, "occlusion_fragment");
	for (unsigned int i = 0; i < prog->shaders.size; i++) {
		glAttachShader (prog->resource.gl_handle, sehle_resource_get_handle ((SehleResource *) prog->shaders.objects[i]));
	}
	glLinkProgram (prog->resource.gl_handle);
	int result = 0;
	glGetProgramiv (prog->resource.gl_handle, GL_LINK_STATUS, &result);
	int len = 0;
	glGetProgramiv (prog->resource.gl_handle, GL_INFO_LOG_LENGTH, &len);
	// Debug
	if (len > 1) {
		char *log = (char *) malloc (len);
		int written;
		glGetProgramInfoLog (prog->resource.gl_handle, len, &written, log);
		for (int i = 0; i < written; i++) {
			if (isalnum (log[i])) {
				fprintf (stderr, "Program::link: %s\n", prog->resource.id);
				fprintf (stderr, "%s\n", log);
				break;
			}
		}
		free (log);
	}
	if (result != GL_TRUE) {
		detach_all (prog);
		sehle_resource_set_sate (&prog->resource, SEHLE_RESOURCE_STATE_INVALID);
		return;
	}
	/* Initialize variable locations */
	for (unsigned int i = 0; i < prog->n_uniforms; i++) {
		prog->uniforms[i].location = glGetUniformLocation (prog->resource.gl_handle, (const char *) prog->uniforms[i].name);;
	}
	if (debug > 1) fprintf (stderr, "Program::link: finished\n");
	sehle_resource_set_sate (&prog->resource, SEHLE_RESOURCE_STATE_READY);
}

SehleProgram *
sehle_program_new (SehleEngine *engine, const unsigned char *id, unsigned int n_vertex_shaders, unsigned int n_fragment_shaders, unsigned int n_uniforms)
{
	unsigned int i;
	SehleProgram *prog = (SehleProgram *) az_object_new (SEHLE_TYPE_PROGRAM);
	sehle_resource_setup (SEHLE_RESOURCE(prog), engine, id);
	prog->n_vertex_shaders = n_vertex_shaders;
	prog->n_fragment_shaders = n_fragment_shaders;
	prog->n_uniforms = n_uniforms;
	prog->uniforms = (SehleProgramVariable *) malloc (n_uniforms * sizeof (SehleProgramVariable));
	for (i = 0; i < n_uniforms; i++) {
		prog->uniforms[i].name = NULL;
		prog->uniforms[i].location = -1;
	}
	return prog;
}

void
sehle_program_add_shader (SehleProgram *prog, SehleShader *shader)
{
	az_object_list_append_object (&prog->shaders, &shader->resource.active_object.object);
	sehle_resource_set_sate (&prog->resource, SEHLE_RESOURCE_STATE_MODIFIED);
}

void
sehle_program_set_uniform_names (SehleProgram *prog, unsigned int first, unsigned int n_uniforms, const unsigned char *names[])
{
	unsigned int i;
	arikkei_return_if_fail (first + n_uniforms <= prog->n_uniforms);
	detach_all (prog);
	for (i = 0; i < n_uniforms; i++) {
		prog->uniforms[first + i].name = names[i];
		prog->uniforms[first + i].location = -1;
	}
	sehle_resource_set_sate (&prog->resource, SEHLE_RESOURCE_STATE_MODIFIED);
}

int
sehle_program_get_uniform_location (SehleProgram *prog, unsigned int uniform)
{
	arikkei_return_val_if_fail (!sehle_resource_is_invalid (&prog->resource), -1);
	arikkei_return_val_if_fail ((uniform >= 0) && (uniform < prog->n_uniforms), -1);
	if (sehle_resource_is_modified (&prog->resource)) link (prog);
	return prog->uniforms[uniform].location;
}

#ifdef SEHLE_VULKAN
#include <sehle/vk/vulkan-internal.h>
#include <sehle/vk/vulkan-shader.h>
#include <sehle/vk/vulkan-pipeline.h>

/*
 * Vulkan uniform write (frequency-tiered). Resolves the uniform name to
 * (tier, byte offset, components, stride) and writes into the frame/light/
 * object UBO or the push-constant staging buffer. Samplers go to descriptors.
 */

/* True when `tier` stores into the shared push-constant buffer. */
static int
vk_tier_uses_push (unsigned int tier)
{
	unsigned int t = tier & 7;
	return (t == SEHLE_VK_UNIFORM_PUSH) || (t == SEHLE_VK_UNIFORM_LIGHT_APPLY);
}

static float *
vk_uniform_dest (SehleVkEngine *vk, unsigned int tier, unsigned int offset)
{
	switch (tier & 7) {
	case SEHLE_VK_UNIFORM_FRAME: return (float *) ((char *) vk->frame_mapped + offset);
	case SEHLE_VK_UNIFORM_LIGHT: return (float *) ((char *) vk->light_mapped + offset);
	case SEHLE_VK_UNIFORM_OBJECT: return (float *) ((char *) vk->object_mapped + offset);
	case SEHLE_VK_UNIFORM_PUSH: return (float *) ((char *) vk->push_constants + offset);
	/* Deferred light SehleParams also live in the shared push-constant buffer. */
	case SEHLE_VK_UNIFORM_LIGHT_APPLY: return (float *) ((char *) vk->push_constants + offset);
	default: return NULL;
	}
}

/* Write `n_values` floats into an std140/std430 slot described by components/
 * stride (floats). 0 components/stride means "tight copy". */
static void
vk_uniform_write (SehleVkEngine *vk, unsigned int tier, unsigned int offset,
	unsigned int n_values, const float *values, unsigned int components, unsigned int stride)
{
	float *dst = vk_uniform_dest (vk, tier, offset);
	if (!dst || !values || !n_values) return;
	if (!components) { components = n_values; stride = n_values; }
	unsigned int n_elems = n_values / components;
	for (unsigned int e = 0; e < n_elems; e++) {
		memcpy (dst + e * stride, values + e * components, components * sizeof (float));
	}
}

static void
program_set_uniform_float_data_vk (SehleProgram *prog, unsigned int uniform, unsigned int n_values, const float *values)
{
	SehleEngine *engine = prog->resource.engine;
	if (!engine || !engine->vk) return;
	if (uniform >= prog->n_uniforms) return;
	const char *name = (const char *) prog->uniforms[uniform].name;
	if (!name) return;
	unsigned int tier, offset, components, stride;
	if (!sehle_vk_uniform_resolve (prog, name, &tier, &offset, &components, &stride)) return;
	vk_uniform_write (engine->vk, tier, offset, n_values, values, components, stride);
	if (vk_tier_uses_push (tier)) {
		unsigned int end = offset + (n_values / (components ? components : 1)) * (stride ? stride : (components ? components : n_values)) * sizeof (float);
		if (end > engine->vk->push_size) engine->vk->push_size = end;
	}
}

/*
 * Convert a GL clip-space mat4 (column-major, 16 floats) into a Vulkan clip
 * matrix: C = diag(1, -1, 0.5, 0.5 offset). This is the Y-flip plus the Z remap.
 */
static void
clip_correct_mat4 (float out[16], const float in[16])
{
	for (int j = 0; j < 4; j++) {
		out[4*j + 0] =  in[4*j + 0];
		out[4*j + 1] = -in[4*j + 1];
		out[4*j + 2] =  0.5f * in[4*j + 2] + 0.5f * in[4*j + 3];
		out[4*j + 3] =  in[4*j + 3];
	}
}

/* Inverse clip correction: r_proj_vk = r_proj_gl * C^-1 (post-multiply).
 * C^-1 columns: (1,0,0,0), (0,-1,0,0), (0,0,2,0), (0,0,-1,1). */
static void
inv_clip_correct_mat4 (float out[16], const float in[16])
{
	for (int j = 0; j < 4; j++) {
		out[4*j + 0] = in[4*j + 0];
		out[4*j + 1] = in[4*j + 1];
		out[4*j + 2] = in[4*j + 2];
		out[4*j + 3] = in[4*j + 3];
	}
	/* Post-multiply by C^-1:
	 *   col0 = col0, col1 = -col1, col2 = 2*col2, col3 = col3 - col2 */
	out[0] = in[0];
	out[1] = in[1];
	out[2] = in[2];
	out[3] = in[3];
	out[4] = -in[4];
	out[5] = -in[5];
	out[6] = -in[6];
	out[7] = -in[7];
	out[8] = 2.0f * in[8];
	out[9] = 2.0f * in[9];
	out[10] = 2.0f * in[10];
	out[11] = 2.0f * in[11];
	out[12] = in[12] - in[8];
	out[13] = in[13] - in[9];
	out[14] = in[14] - in[10];
	out[15] = in[15] - in[11];
}

/* mat4 write: applies CLIP_CORRECT or INV_CLIP based on the resolved flags. */
static void
program_set_uniform_matrix4_vk (SehleProgram *prog, unsigned int uniform, unsigned int n_values, const float *values)
{
	SehleEngine *engine = prog->resource.engine;
	if (!engine || !engine->vk) return;
	if (uniform >= prog->n_uniforms) return;
	const char *name = (const char *) prog->uniforms[uniform].name;
	if (!name) return;
	unsigned int tier, offset, components, stride;
	if (!sehle_vk_uniform_resolve (prog, name, &tier, &offset, &components, &stride)) return;
	float *dst = vk_uniform_dest (engine->vk, tier, offset);
	if (!dst) return;

	for (unsigned int m = 0; m < n_values; m++) {
		float corrected[16];
		if (tier & SEHLE_VK_UNIFORM_INV_CLIP) inv_clip_correct_mat4 (corrected, values + 16 * m);
		else if (tier & SEHLE_VK_UNIFORM_CLIP_CORRECT) clip_correct_mat4 (corrected, values + 16 * m);
		else memcpy (corrected, values + 16 * m, 16 * sizeof (float));
		memcpy (dst + 16 * m, corrected, 16 * sizeof (float));
	}
	if (vk_tier_uses_push (tier)) {
		unsigned int end = offset + n_values * 64;
		if (end > engine->vk->push_size) engine->vk->push_size = end;
	}
}

/* mat4x3 write (o2v): elea 3x4 row-major c[12] -> GLSL mat4x3 column-major,
 * transposed and padded to 64 bytes. */
static void
write_mat4x3_transposed (float dst[16], const float src[12])
{
	for (int j = 0; j < 4; j++) {
		dst[4*j + 0] = src[j];
		dst[4*j + 1] = src[4 + j];
		dst[4*j + 2] = src[8 + j];
		dst[4*j + 3] = 0.0f;
	}
}

static void
program_set_uniform_matrix4x3_vk (SehleProgram *prog, unsigned int uniform, unsigned int n_values, const float *values)
{
	SehleEngine *engine = prog->resource.engine;
	if (!engine || !engine->vk) return;
	if (uniform >= prog->n_uniforms) return;
	const char *name = (const char *) prog->uniforms[uniform].name;
	if (!name) return;
	unsigned int tier, offset, components, stride;
	if (!sehle_vk_uniform_resolve (prog, name, &tier, &offset, &components, &stride)) return;
	float *dst = vk_uniform_dest (engine->vk, tier, offset);
	if (!dst) return;
	for (unsigned int m = 0; m < n_values; m++) {
		float packed[16];
		write_mat4x3_transposed (packed, values + 12 * m);
		memcpy (dst + 16 * m, packed, 16 * sizeof (float));
	}
	if ((tier & 7) == SEHLE_VK_UNIFORM_PUSH) {
		unsigned int end = offset + n_values * 64;
		if (end > engine->vk->push_size) engine->vk->push_size = end;
	}
}
#endif

unsigned int
sehle_program_setUniform1i (SehleProgram *prog, unsigned int uniform, int value)
{
#ifdef SEHLE_VULKAN
	/* Sampler channels are bound via descriptor sets; no-op here. */
	(void) value;
	return 1;
#else
	int loc = sehle_program_get_uniform_location (prog, uniform);
	if (loc >= 0) glUniform1i (loc, value);
	return loc >= 0;
#endif
}

unsigned int
sehle_program_setUniform1iv (SehleProgram *prog, unsigned int uniform, unsigned int nvalues, const int values[])
{
#ifdef SEHLE_VULKAN
	(void) nvalues; (void) values;
	return 1;
#else
	int loc = sehle_program_get_uniform_location (prog, uniform);
	if (loc >= 0) glUniform1iv (loc, nvalues, values);
	return loc >= 0;
#endif
}

unsigned int
sehle_program_setUniform1f (SehleProgram *prog, unsigned int uniform, float value)
{
#ifdef SEHLE_VULKAN
	program_set_uniform_float_data_vk (prog, uniform, 1, &value);
	return 1;
#else
	int loc = sehle_program_get_uniform_location (prog, uniform);
	if (loc >= 0) glUniform1f (loc, value);
	return loc >= 0;
#endif
}

unsigned int
sehle_program_setUniform1fv (SehleProgram *prog, unsigned int uniform, unsigned int nvalues, const float values[])
{
#ifdef SEHLE_VULKAN
	program_set_uniform_float_data_vk (prog, uniform, nvalues, values);
	return 1;
#else
	int loc = sehle_program_get_uniform_location (prog, uniform);
	if (loc >= 0) glUniform1fv (loc, nvalues, values);
	return loc >= 0;
#endif
}

unsigned int
sehle_program_setUniform2fv (SehleProgram *prog, unsigned int uniform, unsigned int nvalues, const float values[])
{
#ifdef SEHLE_VULKAN
	program_set_uniform_float_data_vk (prog, uniform, 2 * nvalues, values);
	return 1;
#else
	int loc = sehle_program_get_uniform_location (prog, uniform);
	if (loc >= 0) glUniform2fv (loc, nvalues, values);
	return loc >= 0;
#endif
}

unsigned int
sehle_program_setUniform3fv (SehleProgram *prog, unsigned int uniform, unsigned int nvalues, const float values[])
{
#ifdef SEHLE_VULKAN
	program_set_uniform_float_data_vk (prog, uniform, 3 * nvalues, values);
	return 1;
#else
	int loc = sehle_program_get_uniform_location (prog, uniform);
	if (loc >= 0) glUniform3fv (loc, nvalues, values);
	return loc >= 0;
#endif
}

unsigned int
sehle_program_setUniform4fv (SehleProgram *prog, unsigned int uniform, unsigned int nvalues, const float values[])
{
#ifdef SEHLE_VULKAN
	program_set_uniform_float_data_vk (prog, uniform, 4 * nvalues, values);
	return 1;
#else
	int loc = sehle_program_get_uniform_location (prog, uniform);
	if (loc >= 0) glUniform4fv (loc, nvalues, values);
	return loc >= 0;
#endif
}

unsigned int
sehle_program_setUniformMatrix3fv (SehleProgram *prog, unsigned int uniform, unsigned int nvalues, const float values[])
{
#ifdef SEHLE_VULKAN
	program_set_uniform_float_data_vk (prog, uniform, 9 * nvalues, values);
	return 1;
#else
	int loc = sehle_program_get_uniform_location (prog, uniform);
	if (loc >= 0) glUniformMatrix3fv (loc, nvalues, 0, values);
	return loc >= 0;
#endif
}

unsigned int
sehle_program_setUniformMatrix4fv (SehleProgram *prog, unsigned int uniform, unsigned int nvalues, const float values[])
{
#ifdef SEHLE_VULKAN
	program_set_uniform_matrix4_vk (prog, uniform, nvalues, values);
	return 1;
#else
	int loc = sehle_program_get_uniform_location (prog, uniform);
	if (loc >= 0) glUniformMatrix4fv (loc, nvalues, 0, values);
	return loc >= 0;
#endif
}

unsigned int
sehle_program_setUniformMatrix4x3fv (SehleProgram *prog, unsigned int uniform, unsigned int nvalues, unsigned int transpose, const float values[])
{
#ifdef SEHLE_VULKAN
	(void) transpose;
	program_set_uniform_matrix4x3_vk (prog, uniform, nvalues, values);
	return 1;
#else
	int loc = sehle_program_get_uniform_location (prog, uniform);
	if (loc >= 0) glUniformMatrix4x3fv (loc, nvalues, transpose, values);
	SEHLE_CHECK_ERRORS (0);
	return loc >= 0;
#endif
}

static void
detach_all (SehleProgram *prog)
{
	if (prog->resource.gl_handle) {
		for (unsigned int i = 0; i < prog->shaders.size; i++) {
			glDetachShader (prog->resource.gl_handle, ((SehleResource *) prog->shaders.objects[i])->gl_handle);
			SEHLE_CHECK_ERRORS (0);
		}
		glDeleteProgram (prog->resource.gl_handle);
		prog->resource.gl_handle = 0;
		SEHLE_CHECK_ERRORS (0);
	}
}

