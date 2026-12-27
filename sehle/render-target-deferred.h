#ifndef __SEHLE_RENDER_TARGET_DEFERRED_H__
#define __SEHLE_RENDER_TARGET_DEFERRED_H__

/*
 * Libsehle
 *
 * Copyright (C) Lauris Kaplinski 2007-2014
 *
 */

#define SEHLE_TYPE_RENDER_TARGET_DEFERRED (sehle_render_target_deferred_get_type ())
#define SEHLE_RENDER_TARGET_DEFERRED(r) (AZ_CHECK_INSTANCE_CAST ((r), SEHLE_TYPE_RENDER_TARGET_DEFERRED, SehleRenderTargetDeferred))
#define SEHLE_IS_RENDER_TARGET_DEFERRED(r) (AZ_CHECK_INSTANCE_TYPE ((r), SEHLE_TYPE_RENDER_TARGET_DEFERRED))

typedef struct _SehleRenderTargetDeferred SehleRenderTargetDeferred;
typedef struct _SehleRenderTargetDeferredClass SehleRenderTargetDeferredClass;

#include <sehle/render-target.h>

/*
 * RGBA buffer rendering
 *
 * fixme: RGBA does not work with 16-bit buffers - transparency blending messes up final alpha value
 *
 */

#define SEHLE_RENDER_TARGET_TEXTURE_DEPTH 0
#define SEHLE_RENDER_TARGET_TEXTURE_NORMAL 1
#define SEHLE_RENDER_TARGET_TEXTURE_ALBEDO_AMBIENT 2
#define SEHLE_RENDER_TARGET_TEXTURE_SPECULAR_SHININESS 3
#define SEHLE_RENDER_TARGET_NUM_TEXTURE_TYPES 4

#ifdef __cplusplus
extern "C" {
#endif

struct _SehleRenderTargetDeferred {
	SehleRenderTarget render_target;

	SehleTexture2D *tex[SEHLE_RENDER_TARGET_NUM_TEXTURE_TYPES];
	unsigned int handle[SEHLE_RENDER_TARGET_NUM_TEXTURE_TYPES];

	/* GBuffer render-pass load mode (deferred lighting / occlusion re-enter the
	 * same attachments). Vulkan only; GL re-binds the FBO which loads implicitly. */
	/* Load the color/depth attachments instead of clearing them (preserves the
	 * geometry GBuffer when the occlusion pass re-enters it). */
	unsigned int load_colors : 1;
	/* Depth is tested but not written (write-disabled read-only depth). */
	unsigned int read_only_depth : 1;
};

struct _SehleRenderTargetDeferredClass {
	SehleRenderTargetClass render_target_klass;
};

unsigned int sehle_render_target_deferred_get_type (void);

SehleRenderTargetDeferred *sehle_render_target_deferred_new (SehleEngine *engine, const uint8_t *id, unsigned int width, unsigned int height);

/* Set the GBuffer render-pass load mode for the next (re)configure. load_colors
 * preserves the color attachments instead of clearing them (the occlusion pass
 * re-enters the geometry GBuffer); read_only_depth tests the shared depth
 * without writing it. Marks the target modified so the render pass is rebuilt. */
void sehle_render_target_deferred_set_load (SehleRenderTargetDeferred *tgt, unsigned int load_colors, unsigned int read_only_depth);

#ifdef __cplusplus
};
#endif

#endif

