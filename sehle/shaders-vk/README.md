# Vulkan shader sources (`shaders-vk/`)

Vulkan-targeted GLSL sources, derived from `shaders/`. Every *used* shader is
upgraded to Vulkan GLSL and compiled to SPIR-V **at runtime** by libshaderc
(Phase 3), which resolves `#include` directives and the per-variant `#define`
header against an embedded dictionary built from this directory by `rc666`.

Note: these files are used by the Vulkan backend only. The original `shaders/`
tree (and its `rc666` dictionary) is untouched and continues to drive the
OpenGL backend during the migration.

## Stage and version

- No `#version` line is present in any file: the material code prepends a
  `#version` header (with the per-variant `#define`s), which the Vulkan shader
  build rewrites from `140` to `450`.
- Vertex/fragment stages are not encoded in the file extension (names match the
  GL originals, e.g. `control-vertex.txt`); the runtime shaderc call selects the
  stage from the `SehleShader` type.

## Location semantics (from `sehle/sehle.h`)

Vertex attribute locations follow `SEHLE_ATTRIBUTE_*`:

| Location | Attribute |
|---|---|
| 0 | `vertex` (`SEHLE_ATTRIBUTE_VERTEX`) |
| 1 | `normal` (`SEHLE_ATTRIBUTE_NORMAL`) |
| 2 | `texcoord` / `texcoord0` (`SEHLE_ATTRIBUTE_TEXCOORD0`) |
| 3 | `texcoord1` |
| 4 | `color` (`SEHLE_ATTRIBUTE_COLOR`) |
| 5 | `properties` / `tangent` / `texcoord2` |
| 6 | `bones` / `texcoord3` |
| 7 | `weights` |

Fragment outputs are `layout(location = 0) out vec4 color_fragment;` (single
attachment). The G-buffer MRT helper allocates locations 0 (normal), 1 (albedo),
2 (specular+shininess); the exact attachment indices are fixed with the
G-buffer render pass in Phase 6.

Inter-stage varyings carry explicit, matching locations on both the producer and
consumer stage (Vulkan requires this; OpenGL did not).

## Uniform model (frequency-tiered)

Uniforms are split by update frequency into three UBO bindings, a push-constant
range, and sampler bindings — all in one descriptor set (set=0):

| Binding | Block | Contents |
|---|---|---|
| 0 | `frame-params.glsl` (`FrameParams`) | `projection`, `r_projection`, `clip_plane` (per-frame) |
| 1 | `light-params.glsl` (`LightParams`) | forward light block (per-frame / lighting group) |
| 2 | `object-params.glsl` (`ObjectParams`) | `as2s[32]`, `o2v_array[128]` (per-object, dynamic) |
| 3..18 | samplers | `colorSampler`/`color_sampler`@3, `normalSampler`@4, `specularSampler`@5, `ambientSampler`@6 |

Push constants (`push-object.glsl`) carry the per-object transforms
`o2v_projection` (mat4 @ byte 0) and `o2v` (mat4x3 @ byte 64); per-material data
follows at byte 128, declared with explicit `layout(offset = 128)` in each
material fragment shader.

The host-side std140 structs mirror `SehleVkFrameParams` / `SehleVkLightParams` /
`SehleVkObjectParams` in `sehle/vk/vulkan-pipeline.h`. `projection` and
`o2v_projection` are GL clip matrices pre-multiplied by `C = diag(1,-1,0.5,0.5)`
at upload (Y flip + Z remap); `r_projection` is post-multiplied by `C^-1`; and
elea `mat4x3` (row-major 3×4) is transposed + padded to 64 bytes on upload.

The split has been applied to `control`, `depth`, `dns` and the post-process
shaders. The deferred/renderer shaders (`light*`, `sky`, `stars`, `particles`,
`water`, `terrain`, `foliage`, `occlusion`, `lightvolume`) still carry their
provisional single-`SehleParams` UBO at binding 0 and will be re-split with the
deferred-lighting rework.

## Shader inventory

### Converted (used)

| GL source | Vulkan source | Notes |
|---|---|---|
| control-vertex.txt | control-vertex.txt | forward/material-control |
| control-fragment.txt | control-fragment.txt | |
| overlay-vertex.glsl | overlay-vertex.glsl | post-process/overlay |
| overlay-fragment.glsl | overlay-fragment.glsl | |
| exposure.txt | exposure.txt | function library |
| depth-vertex.txt | depth-vertex.txt | |
| depth-fragment.txt | depth-fragment.txt | |
| light-vertex.glsl | light-vertex.glsl | |
| light-fragment.glsl | light-fragment.glsl | calls decodeGBuffer (multi-shader) |
| decodeGBuffer.txt | decodeGBuffer.txt | function library |
| dns-vertex.txt | dns-vertex.txt | |
| dns-fragment.glsl | dns-fragment.glsl | multi-shader (findTangentSpace/encodeGBuffer) |
| findTangentSpace.txt | findTangentSpace.txt | function library |
| encodeGBuffer.txt | encodeGBuffer.txt | function library (MRT) |
| particles-vertex.txt | particles-vertex.txt | |
| particles-fragment.txt | particles-fragment.txt | |
| sky-vertex.txt | sky-vertex.txt | |
| sky-fragment.txt | sky-fragment.txt | |
| stars-vertex.txt | stars-vertex.txt | |
| stars-fragment.txt | stars-fragment.txt | |
| terrain-gbuf-vertex.txt | terrain-gbuf-vertex.txt | |
| terrain-gbuf-fragment.txt | terrain-gbuf-fragment.txt | calls encodeGBuffer (multi-shader) |
| water-vertex.txt | water-vertex.txt | |
| water-fragment.txt | water-fragment.txt | |
| foliage-gbuf-vertex.txt | foliage-gbuf-vertex.txt | |
| foliage-gbuf-fragment.txt | foliage-gbuf-fragment.txt | calls encodeGBuffer (multi-shader) |
| occlusion-vertex.txt | occlusion-vertex.txt | |
| occlusion-fragment.txt | occlusion-fragment.txt | calls decodeGBuffer (multi-shader) |
| lightvolume-fragment.txt | lightvolume-fragment.txt | calls decodeGBuffer (multi-shader) |

### Unused (not converted)

No C or header source references these; they would not even compile.

- `plain-vertex.txt`, `plain-fragment.txt`
- `point-attenuation.glsl` (its `point_attenuation` is duplicated inline in
  `light-fragment.glsl` / `dns-fragment.glsl`)
- `postprocess-vertex.txt`, `postprocess-blur4x4-fragment.txt`,
  `postprocess-tonemap-fragment.txt`

### Dead references

Referenced from C but the file does not exist in the dictionary (would only fail
at runtime if that program variant were ever built):

- `light-vertex.txt` and `gbuf-ssao-vertex.txt` in `sehle/light-volume.c` (the
  stencil / SSAO light-volume vertex shaders). The actual light volume vertex
  shader in use is `light-vertex.glsl`.

### Deferred (Phase 6)

- `SMAA.txt` — the SMAA library, consumed only by `smaa-renderer.c` (deferred
  post-processing). Migrate together with the SMAA renderer.

## Multi-shader programs (GL vs Vulkan)

Several GL programs link more than one shader of the same stage (e.g. three
fragment shaders: `dns-fragment.glsl` + `findTangentSpace.txt` +
`encodeGBuffer.txt`). Vulkan allows exactly one shader per stage, so those
function libraries are now `#include`d directly into the main fragment shader
(guarded by the same `#define` flags that select the variant), e.g.:

```glsl
#ifdef GBUFFER
#include "encodeGBuffer.txt"
#endif
```

The material code that attached those libraries as extra GL shader objects is
guarded with `#ifndef SEHLE_VULKAN`. The libraries (`findTangentSpace.txt`,
`encodeGBuffer.txt`, `decodeGBuffer.txt`, `exposure.txt`) are version-less files
with no entry point and must only be used via `#include`.

## Fixes applied during conversion

- `gl_FragData[0]` → `layout(location = 0) out vec4 color_fragment;`
  (`lightvolume-fragment.txt`, `particles-fragment.txt`).
- `gl_InstanceID` → `gl_InstanceIndex` (`depth-vertex.txt`,
  `occlusion-vertex.txt`, `foliage-gbuf-vertex.txt`).
- `dns-fragment.glsl`: fixed `out vec2 interpolatedTexCoordAmbient;` → `in`.
- `water-fragment.txt`: guarded the `DEPTH`-only `interpolatedDepth` usage so
  the default (`DEPTH=0`) variant compiles.
- Removed uniform initializers (e.g. `uniform vec4 primary = ...`) — not
  allowed on UBO members in Vulkan GLSL.

## Build

This directory is embedded at build time by a second `rc666` invocation
(`shaders-vk-code.c` + `shaders-vk-dict.c`, lookup method `sehle_get_vk_map`),
triggered by `-DSEHLE_BACKEND_VULKAN=ON`. At runtime, `sehle_shader_map` resolves
main sources (and the shaderc include-resolver resolves `#include`s) from this
dictionary, and `sehle_vk_shader_new` compiles the variant to a `VkShaderModule`
via libshaderc. No `.spv` files are shipped; compilation happens on the host.