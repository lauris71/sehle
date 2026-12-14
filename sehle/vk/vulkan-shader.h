#ifndef __SEHLE_VULKAN_SHADER_H__
#define __SEHLE_VULKAN_SHADER_H__

//
// Libsehle
//
// Copyright (C) Lauris Kaplinski 2026
//

/*
 * Vulkan shader-module backend.
 *
 * Compiles a GLSL source string to SPIR-V at runtime with libshaderc and
 * creates a VkShaderModule. The source is expected to have a `#version` header
 * (the material code emits `#version 140`); it is rewritten to `#version 450`
 * here. `#include "file"` directives in the source are resolved via the
 * embedded Vulkan shader dictionary (sehle_get_vk_map).
 */

#include <sehle/vk/vulkan-internal.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SehleVkShader SehleVkShader;

/*
 * Compile `code` (GLSL, with a `#version` header) for `shader_type`
 * (SEHLE_SHADER_VERTEX / SEHLE_SHADER_FRAGMENT) into a VkShaderModule.
 * Returns NULL on a compile error (the error message is logged to stderr).
 */
SehleVkShader *sehle_vk_shader_new (SehleVkEngine *vk, unsigned int shader_type,
	const unsigned char *code, unsigned int code_size);
void sehle_vk_shader_delete (SehleVkShader *shader);

VkShaderModule sehle_vk_shader_module (SehleVkShader *shader);

#ifdef __cplusplus
};
#endif

#endif