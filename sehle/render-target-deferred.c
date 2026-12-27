#define __SEHLE_RENDER_TARGET_DEFERRED_C__

/*
 * Libsehle
 *
 * Copyright (C) Lauris Kaplinski 2007-2014
 *
 */

static const int debug = 0;

#include <stdio.h>

#include <arikkei/arikkei-utils.h>

#include "GL/glew.h"

#include <az/extend.h>

#include "engine.h"
#include "texture-2d.h"

#include "render-target-deferred.h"

#ifdef SEHLE_VULKAN
#include <sehle/vk/vulkan-internal.h>
#include <sehle/vk/vulkan-render-target.h>
#include <sehle/vk/vulkan-texture.h>

static void render_target_deferred_build_vk (SehleRenderTargetDeferred *deftgt);
#endif

static void render_target_deferred_class_init (SehleRenderTargetDeferredClass *klass);
static void render_target_deferred_finalize (SehleRenderTargetDeferredClass *klass, SehleRenderTargetDeferred *tgt);

/* SehleRenderTarget implementation */
static void render_target_deferred_build (SehleResource *res);

unsigned int
sehle_render_target_deferred_get_type (void)
{
	static unsigned int type = 0;
	if (!type) {
		az_register_type (&type, (const unsigned char *) "SehleRenderTargetDeferred", SEHLE_TYPE_RENDER_TARGET, sizeof (SehleRenderTargetDeferredClass), sizeof (SehleRenderTargetDeferred), 0,
				0, 0,
					(void (*) (AZClass *)) render_target_deferred_class_init,
						NULL,
						(void (*) (const AZImplementation *, void *)) render_target_deferred_finalize);
	}
	return type;
}

static void
render_target_deferred_class_init (SehleRenderTargetDeferredClass *klass)
{
	klass->render_target_klass.resource_klass.build = render_target_deferred_build;
}

static void
render_target_deferred_finalize (SehleRenderTargetDeferredClass *klass, SehleRenderTargetDeferred *tgt)
{
	for (int i = 0; i < SEHLE_RENDER_TARGET_NUM_TEXTURE_TYPES; i++) {
		if (tgt->tex[i]) {
			az_object_unref (AZ_OBJECT(tgt->tex[i]));
		}
	}
}

static void
render_target_deferred_build (SehleResource *res)
{
	SehleRenderTargetDeferred *deftgt = (SehleRenderTargetDeferred *) res;

#ifdef SEHLE_VULKAN
	render_target_deferred_build_vk (deftgt);
#else
	if (!res->gl_handle) glGenFramebuffers (1, &res->gl_handle);

	glBindFramebuffer (GL_FRAMEBUFFER, res->gl_handle);
	sehle_render_target_attach_depth_texture (&deftgt->render_target, deftgt->tex[SEHLE_RENDER_TARGET_TEXTURE_DEPTH]);
	sehle_render_target_attach_color_texture (&deftgt->render_target, deftgt->tex[SEHLE_RENDER_TARGET_TEXTURE_NORMAL], 0);
	sehle_render_target_attach_color_texture (&deftgt->render_target, deftgt->tex[SEHLE_RENDER_TARGET_TEXTURE_ALBEDO_AMBIENT], 1);
	sehle_render_target_attach_color_texture (&deftgt->render_target, deftgt->tex[SEHLE_RENDER_TARGET_TEXTURE_SPECULAR_SHININESS], 2);

	GLenum buffers[] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3 };
	glDrawBuffers (3, buffers);

	GLenum status = glCheckFramebufferStatus (GL_FRAMEBUFFER);
	if (status != GL_FRAMEBUFFER_COMPLETE) {
		fprintf (stderr, "Framebuffer error: %s\n", sehle_describe_framebuffer_status (status));
	}

	glBindFramebuffer (GL_FRAMEBUFFER, 0);
#endif
}

#ifdef SEHLE_VULKAN
static void
render_target_deferred_build_vk (SehleRenderTargetDeferred *deftgt)
{
	SehleResource *res = &deftgt->render_target.resource;
	SehleVkEngine *vk = res->engine->vk;

	/* Three color attachments, in fragment-output binding order:
	 * location 0 = normal, 1 = albedo/ambient, 2 = specular/shininess. */
	static const int color_slots[3] = {
		SEHLE_RENDER_TARGET_TEXTURE_NORMAL,
		SEHLE_RENDER_TARGET_TEXTURE_ALBEDO_AMBIENT,
		SEHLE_RENDER_TARGET_TEXTURE_SPECULAR_SHININESS
	};
	VkFormat color_formats[3];
	VkImageView color_views[3];

	for (int i = 0; i < 3; i++) {
		SehleTexture2D *tex = deftgt->tex[color_slots[i]];
		if (!tex) {
			sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_INVALID);
			return;
		}
		tex->texture.resource.state |= SEHLE_TEXTURE_RENDER_TARGET;
		if (sehle_resource_is_modified (&tex->texture.resource)) {
			sehle_resource_build (&tex->texture.resource);
		}
		if (sehle_resource_is_invalid (&tex->texture.resource) || !tex->texture.vk) {
			sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_INVALID);
			return;
		}
		color_views[i] = sehle_vk_texture_view_mip0 (tex->texture.vk);
		color_formats[i] = sehle_vk_texture_get_format (tex->texture.vk);
	}

	VkFormat depth_format = VK_FORMAT_UNDEFINED;
	VkImageView depth_view = VK_NULL_HANDLE;
	SehleTexture2D *texdepth = deftgt->tex[SEHLE_RENDER_TARGET_TEXTURE_DEPTH];
	if (texdepth) {
		texdepth->texture.resource.state |= SEHLE_TEXTURE_RENDER_TARGET;
		if (sehle_resource_is_modified (&texdepth->texture.resource)) {
			sehle_resource_build (&texdepth->texture.resource);
		}
		if (sehle_resource_is_invalid (&texdepth->texture.resource) || !texdepth->texture.vk) {
			sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_INVALID);
			return;
		}
		depth_view = sehle_vk_texture_view_mip0 (texdepth->texture.vk);
		depth_format = sehle_vk_texture_get_format (texdepth->texture.vk);
	}

	if (!deftgt->render_target.vk) {
		deftgt->render_target.vk = sehle_vk_render_target_new (vk);
	}
	sehle_vk_render_target_configure (deftgt->render_target.vk,
		deftgt->render_target.width, deftgt->render_target.height,
		3, color_formats, color_views,
		deftgt->load_colors ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR,
		depth_format, depth_view,
		deftgt->read_only_depth ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR,
		VK_ATTACHMENT_STORE_OP_STORE,
		deftgt->read_only_depth,
		/* The geometry pass writes the shared depth, but it is subsequently
		 * sampled/tested by the AO and light passes, so it must be left in the
		 * read-only depth layout (depth_sample). A read-only pass leaves it
		 * read-only anyway (depth_sample is then ignored). */
		deftgt->read_only_depth ? 0 : 1);

	sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_READY);
}
#endif

SehleRenderTargetDeferred *
sehle_render_target_deferred_new (SehleEngine *engine, const uint8_t *id, unsigned int width, unsigned int height)
{
	static unsigned int formats[] = { SEHLE_TEXTURE_DEPTH, SEHLE_TEXTURE_RGBA, SEHLE_TEXTURE_RGBA, SEHLE_TEXTURE_RGBA };
	static unsigned int channel_types[] = { SEHLE_TEXTURE_D24, SEHLE_TEXTURE_U8, SEHLE_TEXTURE_U8, SEHLE_TEXTURE_U8 };
	arikkei_return_val_if_fail (engine != NULL, NULL);

	SehleRenderTargetDeferred *tgt = (SehleRenderTargetDeferred *) az_object_new (SEHLE_TYPE_RENDER_TARGET_DEFERRED);
	sehle_render_target_setup (SEHLE_RENDER_TARGET(tgt), engine, id, width, height);

	for (int i = 0; i < SEHLE_RENDER_TARGET_NUM_TEXTURE_TYPES; i++) {
		uint8_t texid[32];
		snprintf ((char *) texid, sizeof(texid), "%s-t%d", id, i);
		tgt->tex[i] = sehle_texture_2d_new (engine, texid);
		if (i != 2) {
			sehle_texture_2d_set_format (tgt->tex[i], formats[i], channel_types[i], SEHLE_TEXTURE_COLOR_SPACE_LINEAR);
		} else {
			sehle_texture_2d_set_format (tgt->tex[i], formats[i], channel_types[i], SEHLE_TEXTURE_COLOR_SPACE_SRGB);
		}
		sehle_texture_2d_set_size (tgt->tex[i], width, height);
		/* Render-target textures are single-mip: set a non-mipmap filter so the
		 * Vulkan backend creates a single-level image (upper mip levels would
		 * otherwise never be transitioned, breaking sampler layout). */
		sehle_texture_2d_set_filter (tgt->tex[i], SEHLE_TEXTURE_FILTER_LINEAR, SEHLE_TEXTURE_FILTER_LINEAR);
	}
	sehle_resource_set_sate (&tgt->render_target.resource, SEHLE_RESOURCE_STATE_MODIFIED);
	return tgt;
}

void
sehle_render_target_deferred_set_load (SehleRenderTargetDeferred *tgt, unsigned int load_colors, unsigned int read_only_depth)
{
	arikkei_return_if_fail (tgt != NULL);
	if ((tgt->load_colors == (load_colors != 0)) && (tgt->read_only_depth == (read_only_depth != 0))) return;
	tgt->load_colors = (load_colors != 0);
	tgt->read_only_depth = (read_only_depth != 0);
	/* Rebuild the render pass with the new load mode. */
	sehle_resource_set_sate (&tgt->render_target.resource, SEHLE_RESOURCE_STATE_MODIFIED);
}

