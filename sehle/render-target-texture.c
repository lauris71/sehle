#define __SEHLE_RENDER_TARGET_TEXTURE_C__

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

#include "render-target-texture.h"

#ifdef SEHLE_VULKAN
#include <sehle/vk/vulkan-internal.h>
#include <sehle/vk/vulkan-render-target.h>
#include <sehle/vk/vulkan-texture.h>

static void render_target_texture_build_vk (SehleRenderTargetTexture *ttex);
#endif

static void render_target_texture_class_init (SehleRenderTargetTextureClass *klass);
static void render_target_texture_finalize (SehleRenderTargetTextureClass *klass, SehleRenderTargetTexture *tgt);

/* SehleRenderTarget implementation */
static void render_target_texture_build (SehleResource *res);

unsigned int
sehle_render_target_texture_get_type (void)
{
	static unsigned int type = 0;
	if (!type) {
		az_register_type (&type, (const unsigned char *) "SehleRenderTargetTexture", SEHLE_TYPE_RENDER_TARGET, sizeof (SehleRenderTargetTextureClass), sizeof (SehleRenderTargetTexture), 0,
				0, 0,
					(void (*) (AZClass *)) render_target_texture_class_init,
						NULL,
						(void (*) (const AZImplementation *, void *)) render_target_texture_finalize);
	}
	return type;
}

static void
render_target_texture_class_init (SehleRenderTargetTextureClass *klass)
{
	klass->render_target_klass.resource_klass.build = render_target_texture_build;
}

static void
render_target_texture_finalize (SehleRenderTargetTextureClass *klass, SehleRenderTargetTexture *tgt)
{
	if (tgt->texdepth) {
		az_object_unref (AZ_OBJECT(tgt->texdepth));
	}
	if (tgt->texcolor) {
		az_object_unref (AZ_OBJECT(tgt->texcolor));
	}

	if (tgt->gl_rbuf_depth) glDeleteRenderbuffers (1, &tgt->gl_rbuf_depth);
}

static void
render_target_texture_build (SehleResource *res)
{
	SehleRenderTargetTexture *ttex = (SehleRenderTargetTexture *) res;

#ifdef SEHLE_VULKAN
	render_target_texture_build_vk (ttex);
#else
	if (ttex->texcolor && (ttex->texture_format != SEHLE_TEXTURE_RGB) && (ttex->texture_format != SEHLE_TEXTURE_RGBA)) {
		fprintf (stderr, "render_target_texture_build: Invalid texture format (%u)\n", ttex->texture_format);
		sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_INVALID);
		return;
	}
	if (ttex->texcolor && (ttex->channel_format != SEHLE_TEXTURE_U8) && (ttex->channel_format != SEHLE_TEXTURE_F16)) {
		fprintf (stderr, "render_target_texture_build: Invalid channel format (%u)\n", ttex->channel_format);
		sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_INVALID);
		return;
	}

	if (!res->gl_handle) glGenFramebuffers (1, &res->gl_handle);
	/*
	* GL_DRAW_FRAMEBUFFER
	* GL_READ_FRAMEBUFFER
	* GL_FRAMEBUFFER binds to both draw and read targets
	*/
	glBindFramebuffer (GL_FRAMEBUFFER, res->gl_handle);

	if (ttex->texcolor) {
		/* Color buffer is present */
		sehle_render_target_attach_color_texture (&ttex->render_target, ttex->texcolor, 0);
	} else {
		/* NULL color buffer */
		glDrawBuffer (GL_NONE);
		glReadBuffer (GL_NONE);
	}

	if (ttex->has_depth) {
		/* Depth buffer is present */
		if (ttex->texdepth) {
			/* Depth is texture */
			sehle_render_target_attach_depth_texture (&ttex->render_target, ttex->texdepth);
			if (ttex->gl_rbuf_depth) {
				glDeleteRenderbuffers (1, &ttex->gl_rbuf_depth);
				ttex->gl_rbuf_depth = 0;
			}
		} else {
			int depthtype = GL_DEPTH_STENCIL;
			if (ttex->depth_format == SEHLE_TEXTURE_DEPTH) {
				if (ttex->depth_channel == SEHLE_TEXTURE_D16) {
					depthtype = GL_DEPTH_COMPONENT16;
				} else if (ttex->depth_channel == SEHLE_TEXTURE_D24) {
					depthtype = GL_DEPTH_COMPONENT24;
				} else {
					depthtype = GL_DEPTH_COMPONENT32;
				}
			}
			if (!ttex->gl_rbuf_depth) glGenRenderbuffers (1, &ttex->gl_rbuf_depth);
			glBindRenderbuffer (GL_RENDERBUFFER, ttex->gl_rbuf_depth);
			glRenderbufferStorage (GL_RENDERBUFFER, depthtype, ttex->render_target.width, ttex->render_target.height);
			// glFramebufferRenderbuffer (GL_FRAMEBUFFER , GL_DEPTH_ATTACHMENT , GL_RENDERBUFFER , glrbufdepth);
			glFramebufferRenderbuffer (GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, ttex->gl_rbuf_depth);
		}
	}

	GLenum status = glCheckFramebufferStatus (GL_FRAMEBUFFER);
	if (status != GL_FRAMEBUFFER_COMPLETE) {
		fprintf (stderr, "Framebuffer error: %s\n", sehle_describe_framebuffer_status (status));
	}

	glBindFramebuffer (GL_FRAMEBUFFER, 0);
#endif
}

#ifdef SEHLE_VULKAN
static void
render_target_texture_build_vk (SehleRenderTargetTexture *ttex)
{
	SehleResource *res = &ttex->render_target.resource;
	SehleVkEngine *vk = res->engine->vk;

	VkImageView color_view = VK_NULL_HANDLE;
	VkFormat color_format = VK_FORMAT_UNDEFINED;
	VkImageView depth_view = VK_NULL_HANDLE;
	VkFormat depth_format = VK_FORMAT_UNDEFINED;

	if (ttex->texcolor) {
		ttex->texcolor->texture.resource.state |= SEHLE_TEXTURE_RENDER_TARGET;
		if (sehle_resource_is_modified (&ttex->texcolor->texture.resource)) {
			sehle_resource_build (&ttex->texcolor->texture.resource);
		}
		if (sehle_resource_is_invalid (&ttex->texcolor->texture.resource) || !ttex->texcolor->texture.vk) {
			sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_INVALID);
			return;
		}
		color_view = sehle_vk_texture_view_mip0 (ttex->texcolor->texture.vk);
		color_format = sehle_vk_texture_get_format (ttex->texcolor->texture.vk);
	}

	if (ttex->has_depth && ttex->texdepth) {
		ttex->texdepth->texture.resource.state |= SEHLE_TEXTURE_RENDER_TARGET;
		if (sehle_resource_is_modified (&ttex->texdepth->texture.resource)) {
			sehle_resource_build (&ttex->texdepth->texture.resource);
		}
		if (sehle_resource_is_invalid (&ttex->texdepth->texture.resource) || !ttex->texdepth->texture.vk) {
			sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_INVALID);
			return;
		}
		depth_view = sehle_vk_texture_view_mip0 (ttex->texdepth->texture.vk);
		depth_format = sehle_vk_texture_get_format (ttex->texdepth->texture.vk);
	}

	if ((color_view == VK_NULL_HANDLE) && (depth_view == VK_NULL_HANDLE)) {
		fprintf (stderr, "render_target_texture_build_vk: no attachments\n");
		sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_INVALID);
		return;
	}

	if (!ttex->render_target.vk) {
		ttex->render_target.vk = sehle_vk_render_target_new (vk);
	}
	VkFormat color_formats[1] = { color_format };
	VkImageView color_views[1] = { color_view };
	sehle_vk_render_target_configure (ttex->render_target.vk,
		ttex->render_target.width, ttex->render_target.height,
		color_view != VK_NULL_HANDLE ? 1 : 0, color_formats, color_views,
		ttex->load_colors ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR,
		depth_format, depth_view,
		ttex->depth_read_only ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR,
		ttex->depth_read_only ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE,
		ttex->depth_read_only, ttex->depth_sample);

	sehle_resource_set_sate (res, SEHLE_RESOURCE_STATE_READY);
}
#endif

SehleRenderTargetTexture *sehle_render_target_texture_new_full (SehleEngine *engine, const uint8_t *id, unsigned int width, unsigned int height,
	unsigned int has_color, SehleTexture2D *color_texture, unsigned int texture_format, unsigned int channel_format,
	unsigned int has_depth, unsigned int depth_is_texture, SehleTexture2D *depth_texture, unsigned int depth_format, unsigned int depth_channel)
{
	arikkei_return_val_if_fail (engine != NULL, NULL);
	arikkei_return_val_if_fail (SEHLE_IS_ENGINE (engine), NULL);
	arikkei_return_val_if_fail (has_color || !color_texture, NULL);
	arikkei_return_val_if_fail (!has_color || (texture_format == SEHLE_TEXTURE_RGB) || (texture_format == SEHLE_TEXTURE_RGBA), NULL);
	arikkei_return_val_if_fail (!has_color || (channel_format == SEHLE_TEXTURE_U8) || (channel_format == SEHLE_TEXTURE_F16), NULL);
	arikkei_return_val_if_fail (has_depth || !depth_texture, NULL);
	arikkei_return_val_if_fail (depth_is_texture || !depth_texture, NULL);
	arikkei_return_val_if_fail (!has_depth || (depth_format == SEHLE_TEXTURE_DEPTH) || (depth_format == SEHLE_TEXTURE_DEPTH_STENCIL), NULL);
	arikkei_return_val_if_fail (!has_depth || (depth_channel == SEHLE_TEXTURE_D16) || (depth_channel == SEHLE_TEXTURE_D24) || (depth_channel == SEHLE_TEXTURE_D32), NULL);
	arikkei_return_val_if_fail (!has_depth || (depth_format != SEHLE_TEXTURE_DEPTH_STENCIL) || (depth_channel == SEHLE_TEXTURE_D24), NULL);

	SehleRenderTargetTexture *ttex = (SehleRenderTargetTexture *) az_object_new (SEHLE_TYPE_RENDER_TARGET_TEXTURE);
	sehle_render_target_setup (&ttex->render_target, engine, id, width, height);

	ttex->texture_format = texture_format;
	ttex->channel_format = channel_format;
	if (has_color) {
		if (color_texture) {
			az_object_ref (AZ_OBJECT (color_texture));
			ttex->texcolor = color_texture;
		} else {
			uint8_t texid[32];
			snprintf ((char *) texid, sizeof(texid), "%s-color", id);
			ttex->texcolor = sehle_texture_2d_new (engine, texid);
			sehle_texture_2d_set_format (ttex->texcolor, ttex->texture_format, ttex->channel_format, SEHLE_TEXTURE_COLOR_SPACE_LINEAR);
			sehle_texture_2d_set_filter (ttex->texcolor, SEHLE_TEXTURE_FILTER_LINEAR, SEHLE_TEXTURE_FILTER_LINEAR);
		}
		sehle_texture_2d_set_size (ttex->texcolor, width, height);
	}

	ttex->has_depth = has_depth;
	ttex->depth_format = depth_format;
	ttex->depth_channel = depth_channel;
	if (has_depth) {
		if (depth_is_texture) {
			if (depth_texture) {
				az_object_ref (AZ_OBJECT (depth_texture));
				ttex->texdepth = depth_texture;
			} else {
				uint8_t texid[32];
				snprintf ((char *) texid, sizeof(texid), "%s-depth", id);
				ttex->texdepth = sehle_texture_2d_new (engine, texid);
				sehle_texture_2d_set_format (ttex->texdepth, SEHLE_TEXTURE_DEPTH, SEHLE_TEXTURE_D24, SEHLE_TEXTURE_COLOR_SPACE_LINEAR);
				sehle_texture_2d_set_filter (ttex->texdepth, SEHLE_TEXTURE_FILTER_LINEAR, SEHLE_TEXTURE_FILTER_LINEAR);
			}
			sehle_texture_2d_set_size (ttex->texdepth, width, height);
		}
#ifdef SEHLE_VULKAN
		else {
			/* Vulkan has no renderbuffer object; use a private depth texture so
			 * the attachment is a samplable VkImage built with
			 * DEPTH_STENCIL_ATTACHMENT usage. */
			uint8_t texid[32];
			snprintf ((char *) texid, sizeof(texid), "%s-depth", id);
			ttex->texdepth = sehle_texture_2d_new (engine, texid);
			sehle_texture_2d_set_format (ttex->texdepth, depth_format, depth_channel, SEHLE_TEXTURE_COLOR_SPACE_LINEAR);
			sehle_texture_2d_set_filter (ttex->texdepth, SEHLE_TEXTURE_FILTER_LINEAR, SEHLE_TEXTURE_FILTER_LINEAR);
			sehle_texture_2d_set_size (ttex->texdepth, width, height);
		}
#endif
	}

	sehle_resource_set_sate (&ttex->render_target.resource, SEHLE_RESOURCE_STATE_MODIFIED);
	return ttex;
}

SehleRenderTargetTexture *
sehle_render_target_texture_new (SehleEngine *engine, const uint8_t *id, unsigned int width, unsigned int height, unsigned int texture_format, unsigned int channel_format, unsigned int has_depth, unsigned int has_depth_texture)
{
	return sehle_render_target_texture_new_full (engine, id, width, height, 1, NULL, texture_format, channel_format, has_depth, has_depth_texture, NULL, SEHLE_TEXTURE_DEPTH_STENCIL, SEHLE_TEXTURE_D24);
}

SehleRenderTargetTexture *
sehle_render_target_texture_new_tex (SehleEngine *engine, const uint8_t *id, SehleTexture2D *texture, unsigned int has_depth, unsigned int has_depth_texture)
{
	return sehle_render_target_texture_new_full (engine, id, texture->width, texture->height, 1, texture, texture->texture.format, texture->texture.chtype, has_depth, has_depth_texture, NULL, SEHLE_TEXTURE_DEPTH_STENCIL, SEHLE_TEXTURE_D24);
}

SehleRenderTargetTexture *
sehle_render_target_texture_new_depth (SehleEngine *engine, const uint8_t *id, unsigned int width, unsigned int height, SehleTexture2D *depth_texture)
{
	SehleRenderTargetTexture *ttex = sehle_render_target_texture_new_full (engine, id, width, height,
		0, NULL, 0, 0,
		1, 1, depth_texture, SEHLE_TEXTURE_DEPTH, SEHLE_TEXTURE_D24);
	if (ttex) ttex->depth_sample = 1;
	return ttex;
}

SehleTexture2D *
sehle_render_target_texture_get_color (SehleRenderTargetTexture *ttex)
{
	if (ttex->texcolor) az_object_ref (AZ_OBJECT (ttex->texcolor));
	return ttex->texcolor;
}

SehleTexture2D *
sehle_render_target_texture_get_depth (SehleRenderTargetTexture *ttex)
{
	if (ttex->texdepth) az_object_ref (AZ_OBJECT (ttex->texdepth));
	return ttex->texdepth;
}

void
sehle_render_target_texture_set_color (SehleRenderTargetTexture *ttex, SehleTexture2D *texture)
{
	if (texture == ttex->texcolor) return;
	if (ttex->texcolor) az_object_unref (AZ_OBJECT (ttex->texcolor));
	ttex->texcolor = texture;
	if (ttex->texcolor) az_object_ref (AZ_OBJECT (ttex->texcolor));
	sehle_resource_set_sate (&ttex->render_target.resource, SEHLE_RESOURCE_STATE_MODIFIED);
}

void
sehle_render_target_texture_set_depth (SehleRenderTargetTexture *ttex, unsigned int has_depth, SehleTexture2D *texture)
{
	arikkei_return_if_fail (!has_depth || texture);
	if ((has_depth == ttex->has_depth) && (texture == ttex->texdepth)) return;
	ttex->has_depth = has_depth;
	if (ttex->texdepth) az_object_unref (AZ_OBJECT (ttex->texdepth));
	ttex->texdepth = texture;
	if (ttex->texdepth) az_object_ref (AZ_OBJECT (ttex->texdepth));
	/* An explicitly shared depth texture (deferred light pass) is only ever
	 * tested, never written: it stays in the read-only depth layout. */
	ttex->depth_read_only = (has_depth && texture) ? 1 : 0;
	sehle_resource_set_sate (&ttex->render_target.resource, SEHLE_RESOURCE_STATE_MODIFIED);
}

SehleTexture2D *
sehle_render_target_texture_replace_color (SehleRenderTargetTexture *ttex, SehleTexture2D *new_texture)
{
	arikkei_return_val_if_fail (ttex->texcolor, NULL);
	if (new_texture == ttex->texcolor) return new_texture;
	if (!new_texture) {
		uint8_t texid[32];
		snprintf ((char *) texid, sizeof(texid), "%s-color-replacement", ttex->render_target.resource.id);
		new_texture = sehle_texture_2d_new (ttex->render_target.resource.engine, texid);
		sehle_texture_2d_set_filter (new_texture, SEHLE_TEXTURE_FILTER_LINEAR, SEHLE_TEXTURE_FILTER_LINEAR);
	}
	SehleTexture2D *old_texture = sehle_render_target_texture_get_color (ttex);
	sehle_render_target_texture_set_color (ttex, new_texture);
	return old_texture;
}

SehleTexture2D *
sehle_render_target_texture_replace_depth (SehleRenderTargetTexture *ttex, SehleTexture2D *new_texture)
{
	arikkei_return_val_if_fail (ttex->has_depth && ttex->texdepth, NULL);
	if (new_texture == ttex->texdepth) return new_texture;
	if (!new_texture) {
		new_texture = sehle_texture_2d_new (ttex->render_target.resource.engine, NULL);
		sehle_texture_2d_set_format (new_texture, SEHLE_TEXTURE_DEPTH, SEHLE_TEXTURE_D24, SEHLE_TEXTURE_COLOR_SPACE_LINEAR);
		sehle_texture_2d_set_filter (new_texture, SEHLE_TEXTURE_FILTER_LINEAR, SEHLE_TEXTURE_FILTER_LINEAR);
	}
	SehleTexture2D *old_texture = sehle_render_target_texture_get_depth (ttex);
	sehle_render_target_texture_set_depth (ttex, 1, new_texture);
	return old_texture;
}

void
sehle_render_target_texture_set_load (SehleRenderTargetTexture *ttex, unsigned int load_colors)
{
	arikkei_return_if_fail (ttex != NULL);
	load_colors = load_colors ? 1 : 0;
	if (load_colors == ttex->load_colors) return;
	ttex->load_colors = load_colors;
	sehle_resource_set_sate (&ttex->render_target.resource, SEHLE_RESOURCE_STATE_MODIFIED);
}
