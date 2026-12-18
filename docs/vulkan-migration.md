# Sehle OpenGL → Vulkan Migration Plan

This document records the step-by-step plan for porting `libsehle` from OpenGL to
Vulkan. It is a living document: phases are ordered so the project stays buildable
and testable after each one, and later phases can be elaborated as the work
progresses.

## Goals and constraints

- Port **incrementally**; the first concrete milestone is getting **tutorial 1**
  (`tutorial/hello.c`, the rotating colored cube) to render through Vulkan.
- Small API changes are acceptable, but the **public API must not expose Vulkan**
  (no Vulkan types in installed headers).
- Keep the `SehleRenderContext` frontend in some shape — callers drive rendering
  through it as they do today.
- Resources should convert relatively easily, reusing the existing
  `SehleResource` state machine and `build()` hook.
- The hard part is the **RenderContext ↔ material interaction**, which must manage
  render passes and command buffers.
- Do **not** make every material support the swap chain. Render everything into a
  single offscreen framebuffer, then present via **one** post-process program.
- One standalone step (non-breaking) is updating all shaders to the required GLSL
  version (SPIR-V for Vulkan).

## Architectural facts this plan relies on

- `SehleRenderContext` (`sehle/render-context.h`) is effectively an immediate-mode
  GL recorder. `render_context_render_list` (`sehle/render-context.c:503`) sorts
  entries by material, bumps state via `sehle_engine_set_render_state`, then calls
  `sehle_material_bind` + `sehle_renderable_render`. That ordering maps directly
  onto Vulkan: bind pipeline + descriptor set, then record draw.
- `SehleResource` (`sehle/resource.h`) already has the right hook: a `build()`
  virtual plus a `CREATED/MODIFIED/READY` state machine with a single `gl_handle`.
  Converting = change the handle type and reimplement `build()`.
- `SehleRenderState` (`sehle/render-state.h`) is a bitfield
  (`SEHLE_RENDER_STATE_DEFAULT`, depth/blend/cull/color-write flags) that already
  encodes what a `VkPipeline` needs. `sehle_update_render_state` becomes
  "hash → cached `VkPipeline`".
- Target platform is macOS, so Vulkan means **MoltenVK**, and GL is capped at 4.1.
  The GL and Vulkan shader sources therefore cannot share a single GLSL version;
  both backends are kept alive during migration.

---

## Phase 0 — Shader modernization (standalone, non-breaking) — DONE

Do this first and in isolation; it touches no C code and no GL build.

- **Inventory the shaders** (`sehle/shaders/`), separating used from unused and
  dead references — see `sehle/shaders-vk/README.md` for the full table.
- **Add a Vulkan shader source tree** (`sehle/shaders-vk/`) with every *used*
  shader upgraded:
  - `#version 450`.
  - Explicit `layout(location=N)` on vertex inputs (per `sehle/sehle.h`
    `SEHLE_ATTRIBUTE_*`), fragment outputs, and inter-stage varyings.
  - GL-ism removal: `gl_FragData[0]` → explicit out, `gl_InstanceID` →
    `gl_InstanceIndex`, plus two latent bugs fixed (see README).
  - **Uniforms wrapped in a provisional `std140` block** at `set=0, binding=0`
    and samplers given explicit bindings. This is required: Vulkan does not
    allow loose non-opaque uniforms, a constraint discovered here that the
    original plan under-weighted. The layout is provisional and finalized in
    Phase 3 (uniform model), but the shader uniform *names* are preserved 1:1.
- **Add a `glslc` compile step** in CMake (`SEHLE_BUILD_VULKAN_SHADERS`, opt-in)
  that emits `.spv` for the standalone-ready set. Keep the existing `rc666`
  custom command and `glShaderSource` GL path intact (`sehle/CMakeLists.txt`).
- **Acceptance:** GL build/tutorial unchanged and green; `.spv` artifacts emitted
  (validated: 19 shaders compile via glslc).

> The multi-shader function libraries (`encodeGBuffer`/`decodeGBuffer`/
> `findTangentSpace`/`exposure`, plus the fragments that reference them, and
> `SMAA.txt`) are merged per program variant in Phase 3/6, since Vulkan allows
> one shader per stage.

---

## Phase 1 — Vulkan bootstrap (engine + window + swap chain)

- Add an internal-only backend module `sehle/vk/` with a private header
  (`sehle/vulkan-internal.h`) that is **not installed** and never `#include`d from a
  public header.
- Extend `SehleEngine` (`sehle/engine.h`) with a private backend pointer holding
  `VkInstance`, device, graphics + present queue, swap chain, and render pass.
- SDL side: use `SDL_WINDOW_VULKAN` + `SDL_Vulkan_CreateSurface`; replace
  `SDL_GL_CreateContext` in the tutorial behind a backend-agnostic helper.
- CMake: `find_package(Vulkan)` / MoltenVK, add a `SEHLE_BACKEND_VULKAN` toggle;
  the GL target keeps compiling when Vulkan is absent.
- **Acceptance:** device/swap chain initialize and validate; present of a cleared
  image works; GL build unaffected.

---

## Phase 2 — Resource/handle conversion (the easy part)

- Replace `unsigned int gl_handle` (`sehle/resource.h`) with a typed backend
  handle, keeping the `build()` virtual and state machine unchanged.
  `sehle_resource_build()` stays the single rebuild entry point.
- Map each resource's `build()`:
  - `SehleBuffer` (`sehle/buffer.h`) → `VkBuffer` + `VkDeviceMemory`.
    - `map`/`unmap` → host-visible or staging memory. Decide now: host-visible for
      STREAM/DYNAMIC, device-local + staging for STATIC. The sorted-triangles path
      reads vertex data on the CPU mid-frame, so that path needs host-visible
      memory.
  - `SehleTexture2D` (`sehle/texture-2d.h`) → `VkImage` / `VkImageView` /
    `VkSampler` + descriptor image info.
  - `SehleRenderTarget` (`sehle/render-target.h`) → `VkFramebuffer` +
    `VkRenderPass` (offscreen); swap chain image + a dedicated present render
    pass for the viewport target.
  - `SehleShader` / `SehleProgram` (`sehle/program.h`) → `VkShaderModule` (from
    Phase-0 SPIR-V) + `VkDescriptorSetLayout` + push-constant ranges. Uniform
    "locations" become descriptor bindings or push-constant offsets.
  - `SehleVertexArray` (`sehle/vertex-array.h`) → keep the CPU-side attribute
    layout; emit `VkVertexInputBindingDescription`/`AttributeDescription` at bind.
- **Acceptance:** resources create/destroy with zero validation errors; GL still
  green.

---

## Phase 3 — RenderState → pipeline/descriptor cache

- Implement `sehle_update_render_state` (`sehle/render-state.h`) for Vulkan: build
  a key = (program, render pass, flags, color mask) and return a cached
  `VkPipeline`. Viewport/scissor remain dynamic state.
- Convert the flag helpers (`SEHLE_DEPTH_*`, `SEHLE_BLEND_*`, cull, color-write →
  `VkColorComponentFlags`) into `VkPipeline*StateCreateInfo` fields.
- Define the uniform model: one per-frame UBO (view/proj/`o2v` etc., the
  `sehle_uniforms[]` list) + per-material push constants.
  `sehle_program_setUniform*` (`sehle/program.h`) writes into either.
- **Acceptance:** translation compiles and is covered by a small harness that keys
  a few state combinations; GL unaffected.

---

## Phase 4 — RenderContext ↔ material interaction (the hard part)

Keep the public `SehleRenderContext` API (`sehle/render-context.h:149-227`) and its
signature shape, but change what happens inside:

- **Introduce a frame/record model** inside `SehleRenderContext`:
  - `sehle_render_context_clear` → `begin_render_pass(offscreen)` + `vkCmdClear`.
  - `sehle_render_context_render_*` stage functions (`sehle/render-context.c`)
    → record into the current `VkCommandBuffer`, preserving `locked_state`
    masking.
  - `sehle_render_context_finish_frame` → **ends the pass and resets per-frame
    state only** (clears `render_list`, reflections, `numlights`), exactly as it
    does for GL today (`render-context.c:597`). It must **not** present.
- **Material `bind` becomes a recorder** (`sehle/material.h`):
  `sehle_material_bind` = `vkCmdBindPipeline` + `vkCmdPushConstants` +
  `vkCmdBindDescriptorSets`. The `textures[]` / `programs[]` slots become
  descriptor bindings; `used_textures` / `locked_textures` bookkeeping becomes
  descriptor-set slot management.
- **Renderable `render`** (`sehle_renderable_render` →
  `sehle_vertex_array_render_triangles`) → `vkCmdBindVertexBuffers` +
  `vkCmdBindIndexBuffer` + `vkCmdDrawIndexed`.
- **Defer/disable complex passes for this milestone.** Stencil light volumes,
  GBuffer-deferred, reflections, and occlusion
  (`sehle/render-context.c:369-461`, `530-560`) are GL-specific and don't map 1:1
  (two-sided stencil, `GL_SAMPLES_PASSED` queries). Guard them behind
  `SEHLE_BACKEND_VULKAN` stubs so tutorial 1's forward path
  (`STAGE_FORWARD` / `RENDER_FORWARD`, `hello.c:247-249`) works first.

### Present is a separate engine API, not part of the render context

Present needs the swap chain (engine-owned), a source color texture, and the
fixed post-process program — none of which is `SehleRenderContext` state. The
render context's `finish_frame` is already called on *multiple* contexts
(`ctx_fb`, `ctx_sb`, shadow/reflection passes in `scene-renderer.c`) that never
present, so present must not be tied to it.

- **API:** `unsigned int sehle_engine_present_render_target(SehleEngine *engine,
  SehleRenderTarget *tgt)` (Vulkan-only, under `SEHLE_VULKAN`), replacing the
  Phase-1 `sehle_engine_present_clear` stopgap.
- **Tutorial loop:**
  ```c
  sehle_render_context_render(&ctx, ...);
  sehle_render_context_finish_frame(&ctx);              /* reset only */
  sehle_engine_present_render_target(engine, tgt);      /* present */
  ```

### Synchronization ownership (future-proofing the async transition)

Decision: **engine-owned sync primitives + a per-target sync *token* on the
internal `SehleVkRenderTarget`; no sync on the texture; no "present-src" flag.**

- The render pass and present pass run on the **same graphics queue**, so the
  offscreen→sample handoff is an **in-buffer image barrier**, not a semaphore.
  Tutorial 1 records the whole frame (offscreen render → barrier to
  `SHADER_READ_ONLY_OPTIMAL` → post-process → present) in one command buffer, so
  the only real semaphores are the swap chain's `image_available` /
  `render_finished` — already owned by the swap chain/engine.
- **Future async split** (reflections/shadow render before consume, separate
  submissions): the engine owns a pool of **timeline semaphores**; the internal
  `SehleVkRenderTarget` records a *borrowed* token — `(last_write_semaphore,
  last_value, current_layout)` — describing "the last write on me". Every
  consumer (present, reflection/forward sampling, shadow lookup) does the same
  protocol: wait for the target's last-write signal, transition the image, use
  it. When `render()` writes a target it bumps `last_value` and records the
  semaphore.
- This makes "present" just **one more consumer** of the render target, not a
  property of the texture — so no `SEHLE_TEXTURE_PRESENT_SRC` bit and no sync
  fields on `SehleTexture` are needed. The public API and calling code will not
  change when the recorder graduates from in-buffer barriers to timeline
  semaphores.

- **Acceptance:** tutorial 1 renders the rotating colored cube through
  Vulkan/MoltenVK with correct present, resize, and ESC quit.

---

## Phase 5 — Single post-process to the swap chain

- Implement **one** post-process program (reuse the overlay/tonemap logic,
  `sehle/shaders/postprocess-tonemap-fragment.txt` + `sehle/program-overlay.h`)
  that samples the offscreen color texture and writes each swap chain image.
  This program is owned lazily by the engine and is what
  `sehle_engine_present_render_target` binds; it is not reachable as a material.
- Everything else (all materials) renders only into the single offscreen
  framebuffer, as specified.
- Handle swap chain recreation on resize (the `SDL_WINDOWEVENT_RESIZED` path in
  `hello.c`).

---

## Phase 6 — Incremental re-enablement (roadmap)

Not needed for tutorial 1; each is its own step with its own render pass:

- **Depth/shadow** → depth-only render pass.
- **GBuffer deferred** → multiple color attachments on the offscreen pass.
- **Lights** → rework stencil volumes (two-sided stencil exists in Vulkan, but
  `glStencilOpSeparate` semantics differ; consider depth-bounds or a two-pass
  approach).
- **Transparent / density / reflections / occlusion / SMAA**, one at a time.

---

## Risks and open decisions

- **MoltenVK / Metal limits:** no geometry shaders, no `glPolygonOffset` quirks,
  occlusion queries need `vkGetQueryPoolResults` with availability bits. Decide how
  `sehle_render_context_render_shadow` (polygon offset) and reflection visibility
  queries degrade.
- **Map/unmap for sorted triangles** (`sehle/render-context.c:239-254`) reads
  vertex data on the CPU mid-frame — needs host-visible/staging memory now, and a
  compute pass or index reordering later.
- **Uniform/UBO layout and descriptor-set structure** must be fixed in Phase 3
  since it touches every material. (Surfaced in Phase 0: Vulkan requires
  non-opaque uniforms in blocks — the provisional `SehleParams` UBO + sampler
  bindings in `shaders-vk/` are throwaway scaffolding until Phase 3 finalizes
  the per-frame-vs-per-material split and push-constant usage.)
- **GLSL version skew:** macOS GL is capped at 4.1, so GL and Vulkan shader
  sources cannot be identical — dual-source is unavoidable (Phase 0 acknowledges
  this rather than fighting it).
- **Present/target synchronization ownership** — *resolved*, see Phase 4:
  engine-owned sync primitives (timeline semaphores for the async future; the
  swap-chain already owns its binary semaphores) + a borrowed per-target sync
  token (`last_write_semaphore`/`last_value`/`layout`) on the internal
  `SehleVkRenderTarget`, no sync on `SehleTexture`, no present-src flag.

## Progress log

- **Phase 0 — done.** `sehle/shaders-vk/` (used shaders upgraded to `#version 450`
  + explicit locations + provisional UBO/sampler layout), `shaders-vk/README.md`
  (inventory, conventions, merge notes), CMake `SEHLE_BUILD_VULKAN_SHADERS` +
  `sehle-vulkan-shaders` target (19 standalone shaders compile to SPIR-V).
  GL build untouched.
- **Phase 1 — engine bootstrap done, surface/swapchain deferred.** New internal
  module `sehle/vk/vulkan-internal.{c,h}` (not installed): instance, physical/logical
  device, graphics/transfer queues, validation (see below), format support query,
  command pool, descriptor pool, and `SEHLE_VK_MAX_FRAMES_IN_FLIGHT` (3) command
  buffers. `SehleEngine` holds an opaque `SehleVkEngine *` (only under
  `SEHLE_VULKAN`; public headers stay Vulkan-free). CMake `SEHLE_BACKEND_VULKAN`
  (off by default) + `SEHLE_VK_VALIDATION` toggles; `find_package(Vulkan)` with
  `/usr/local` added to `CMAKE_PREFIX_PATH` (SDK install prefix on macOS).
  - Validation: `#ifdef SEHLE_VK_VALIDATION` compiles it in, the module's
    `validate` param (from `SEHLE_VULKAN_VALIDATE` env) enables it at runtime, and
    messages go to stderr at WARNING/ERROR severity.
  - Formats resolved at init with fallback candidates; MoltenVK's missing
    RGB8 (`VK_FORMAT_R8G8B8_UNORM`) is detected and logged as a warning.
  - Validation caught that `VK_KHR_swapchain` (device) requires `VK_KHR_surface`
    at instance scope; the instance now enables `VK_KHR_surface` up front.
  - **Surface/swap chain done.** New internal modules `sehle/vk/vulkan-render-pass.{c,h}`
    (`SehleVkRenderPass`, present-only color pass) and
    `sehle/vk/vulkan-swapchain.{c,h}` (`SehleVkSwapchain`: swap chain, image views,
    per-image framebuffers, acquire/clear/present). The engine exposes minimal
    Vulkan-specific methods only under `SEHLE_VULKAN` (they take/return
    `VkSurfaceKHR`/`VkInstance`, the one place Vulkan leaks into the public
    header): `sehle_engine_get_vk_instance`, `sehle_engine_setup_surface`,
    `sehle_engine_update_surface`, `sehle_engine_present_clear`.
    Instance surface extensions `VK_EXT_metal_surface`/`VK_MVK_macos_surface`
    are enabled so `SDL_Vulkan_CreateSurface` works. `sehle_engine_new` no
    longer force-inits GLEW under `SEHLE_VULKAN` (the Vulkan path has no GL
    context); GL contexts still init lazily in `sehle_engine_ensure_started`.
    `tutorial/hello.c` now branches on `SEHLE_VULKAN`: the Vulkan path creates a
    Vulkan window, calls `SDL_Vulkan_CreateSurface`, and presents a cleared image;
    the GL path is unchanged. Validation-clean present loop verified (per-image
    `render_finished` semaphores to avoid swap-chain semaphore reuse races).
  - **Phase 1 acceptance met:** device + swap chain initialize and pass the
    validation layer, and present of a cleared image works; the GL build is
    unaffected.
- **Phase 2 — vertex/index buffers + vertex array done.** New internal module
  `sehle/vk/vulkan-buffer.{c,h}` (`SehleVkBuffer`) backs `SehleBuffer` (a
  `SehleVkBuffer *vk` member, only under `SEHLE_VULKAN`; the GL `gl_handle` path
  is untouched). Mapping strategy:
  - `SEHLE_BUFFER_DYNAMIC`/`STREAM`: single host-visible, host-coherent `VkBuffer`
    kept **persistently mapped**; `map()` returns the persistent pointer,
    `unmap()` flushes (if non-coherent) and clears the flag. No staging.
  - `SEHLE_BUFFER_STATIC`: device-local final buffer + a **transient host-visible
    staging buffer created in `map()` and destroyed in `unmap()`** (write-once
    upload via `vkCmdCopyBuffer` + fence wait). This avoids permanently doubling
    memory for static buffers while keeping the GL map/unmap lifecycle.
  - `buf->values` still means "the CPU pointer handed to the caller" in all
    cases, so `sehle_vertex_buffer_set_value*` work unchanged.
  - `SehleVertexArray` has no Vulkan object (vertex-input state is baked into the
    pipeline in Phase 3/4); its `build()` just ensures the referenced child
    buffers are built. `bind()`/`render_*()` are stubs until Phase 4.
  - `sehle_engine_new` sets `engine->running = 1` as soon as the device exists
    (buffers need only the device, not a surface), gating `sehle_resource_build`.
  - Verified: static/dynamic/stream vertex and index buffers create, map, unmap,
    upload and destroy with **zero validation errors**; GL build + tutorial
    unchanged.
- **Phase 2 — texture 2D done (cubemap deferred).** New internal module
  `sehle/vk/vulkan-texture.{c,h}` (`SehleVkTexture`: VkImage/DeviceMemory/
  ImageView/Sampler) backs `SehleTexture2D` (a `SehleVkTexture *vk` member on
  `SehleTexture`, only under `SEHLE_VULKAN`). Details:
  - `set_pixels_from_pixblock`: clones the pixblock packed, then uploads level 0.
    **RGB→RGBA expansion** is done during upload: a 3-channel source is widened
    to 4 with alpha = 1, because MoltenVK has no 3-channel format (the
    standard textures in `sehle_engine_get_standard_texture` are R8G8B8).
  - `set_pixels_from_image`: uncompressed uploads all mip levels; **compressed
    (BC*) formats bail to INVALID** (MoltenVK has no BC support — nothing we
    can do).
  - **Mipmap auto-generation**: Vulkan has no `glGenerateMipmap`; implemented
    with a `vkCmdBlitImage` chain (each level blitted from the previous), after
    the level-0 `vkCmdCopyBufferToImage`. (This is the "command" approach.)
  - **Render-target usage flag**: new `SEHLE_TEXTURE_RENDER_TARGET` bit on
    `resource.state`, set by `sehle_render_target_attach_color_texture` /
    `attach_depth_texture`. The Vulkan build adds `COLOR_ATTACHMENT` or
    `DEPTH_STENCIL_ATTACHMENT` image usage accordingly (depth selected from the
    `DEPTH`/`DEPTH_STENCIL` format). `RGB8` (VK_FORMAT_R8G8B8_UNORM) remains
    unsupported and is logged; render targets use RGBA8/BGRA8.
  - `map(READ)` returns 0 (Vulkan readback not implemented); `map(WRITE)` keeps
    the CPU backing store and uploads it on `unmap` → build.
  - Format mapping (`sehle_vk_texture_format`) covers R/RG/RGB/RGBA, depth/
    depth-stencil and compressed enums; unsupported combinations become INVALID.
  - Verified: RGB→RGBA + mip blit, WRITE-map upload, and set_pixels_from_image
    (auto mipmaps) all run with **zero validation errors**; GL build unchanged.
- **Phase 2 — render targets done (single color + optional depth).** New internal
  module `sehle/vk/vulkan-render-target.{c,h}` (`SehleVkRenderTarget` =
  `VkRenderPass` + `VkFramebuffer`). `SehleRenderTarget` gains an opaque
  `SehleVkRenderTarget *vk` member. `sehle_render_target_configure` recreates
  the render pass only when an attachment format changes and the framebuffer
  only when size/views change; offscreen color+stored-depth attachments use
  `CLEAR` load / `STORE` store with `SHADER_READ_ONLY_OPTIMAL` final layout
  (vs the present pass's `PRESENT_SRC`). Depth-without-texture (`depth_is_texture
  = 0`) now creates a **private depth `SehleTexture2D`** under `SEHLE_VULKAN`
  (Vulkan has no renderbuffer object), and `build_vk` sets
  `SEHLE_TEXTURE_RENDER_TARGET` on both color and depth textures so their images
  get `COLOR_ATTACHMENT`/`DEPTH_STENCIL_ATTACHMENT` usage. Depth-stencil image
  views now include the STENCIL aspect. Decision recorded: no separate
  `RenderTargetDeferred`/GBuffer class — one unified `SehleRenderTarget` with a
  per-attachment texture array (Phase 6 generalizes past the current 1-color
  case). Verified: color+depth (private image) and color-only offscreen targets
  build with **zero validation errors**; GL build unchanged.
- **Phase 2 — shaders + programs done (compilation to VkShaderModule).** New
  internal module `sehle/vk/vulkan-shader.{c,h}` (`SehleVkShader`) compiles a
  GLSL variant to SPIR-V **at runtime** with libshaderc and creates a
  `VkShaderModule`. Key decisions:
  - **Multi-shader-per-stage** solved with **GLSL `#include`**: the `shaders-vk/`
    main fragments now `#include` their function libraries
    (`findTangentSpace`/`encodeGBuffer`/`decodeGBuffer`/`exposure`), guarded by
    the same `#define` flags that select the variant. The library attachment in
    the material code (`material-dns/foliage/terrain.c`, `program-overlay.c`) is
    wrapped in `#ifndef SEHLE_VULKAN`. No name-lookup engine and no hand-collating.
  - All `shaders-vk/*` files lost their `#version 450` (the material header
    supplies `#version 140`, rewritten to `450` by `sehle_vk_shader_new`), so
    `#include` files are legal (no second `#version`).
  - New embedded dictionary `shaders-vk-dict` (rc666 lookup method
    `sehle_get_vk_map`) backs both the `sehle_shader_map` Vulkan branch and the
    shaderc `#include` resolver.
  - `SehleShader` gains an opaque `SehleVkShader *vk`; its Vulkan build compiles
    `code` → module. `SehleProgram` Vulkan build validates exactly one vertex +
    one fragment shader and sets READY (pipeline/layout creation is Phase 3).
  - The obsolete standalone `SEHLE_BUILD_VULKAN_SHADERS` glslc CMake step was
    removed (superseded by runtime shaderc); CMake now links `shaderc_combined`.
  - Two real bugs found/fixed: (1) GLSL `discard` lowers to
    `OpDemoteToHelperInvocation`, so `VkPhysicalDeviceVulkan13Features::
    shaderDemoteToHelperInvocation` is now enabled at device creation; (2)
    `engine_finalize` now frees cached resources *before* destroying the device.
  - Verified: a GBUFFER + normal-mapped DNS program (both `#include` libraries)
    compiles to modules and tears down with **zero validation errors**; GL
    build/tutorial unchanged. NOTE: pre-existing material refcount bug — the
    `*_get_reference` helpers never unref the shaders they fetch — leaks mirrors
    in the GL path too (masked by GL context teardown); to be fixed in Phase 4.
- **Phase 3 — uniform model + pipeline cache done.** New internal module
  `sehle/vk/vulkan-pipeline.{c,h}` (`SehleVkPipelineCache` + per-frame UBO). The
  uniform model is now final for the tutorial-1 path:
  - **One shared per-frame UBO** at set=0 binding=0 (`struct SehleVkPerFrame`,
    std140, declared in `shaders-vk/per-frame.glsl`): `o2v_projection`,
    `o2v`, `projection`, `clip_plane`, `as2s[32]`, `o2v_array[128]` (instanced
    transforms).
  - **Material/instance data via push constants** (`MaterialParams`), range
    clamped to the device `maxPushConstantsSize` (256 on MoltenVK).
  - **Samplers** at set=0 bindings 1..16 (matches `SEHLE_RENDER_STATE_NUM_TEXTURES`).
  - The engine owns the single `VkDescriptorSetLayout`, `VkPipelineLayout`, the
    per-frame UBO (buffer+memory+persistent map+descriptor set) and the pipeline
    cache. `sehle_vk_pipeline_get(prog, va, render_pass, flags)` builds/caches a
    `VkGraphicsPipeline` keyed on (vs/fs module, render pass, flags, vertex-input
    layout derived from the `SehleVertexArray`, `SEHLE_FILL`→topology).
  - Render-state flag → Vulkan translation implemented (cull→cullMode,
    depth test/write/func, blend eq/src/dst, color-write mask, fill→polygon
    mode); viewport/scissor are dynamic.
  - Split the tutorial-1 + simple shaders into the new model (`control`,
    `depth`, `overlay`, `dns` vertex + GBUFFER fragment, `per-frame.glsl`).
  - **Verified:** a temporary harness built 3 pipelines (default/no-cull/
    blend) via the cache with correct dedup + distinct combos and **zero
    validation errors**; GL build unchanged.
  - **Deferred (documented):** the deferred/renderer shaders (`light*`, `sky`,
    `stars`, `particles`, `water`, `terrain`, `foliage`, `occlusion`,
    `lightvolume`) still carry their provisional single-`SehleParams` UBO at
    binding 0 (type-compatible, compile fine, will be re-split in Phase 6); the
    DNS FORWARD light block (~496 bytes) exceeds the push range and stays
    oversized until the deferred-lighting rework. Command-buffer recording /
    drawing (bind pipeline+descriptors, bind vertex/index buffers, draw) is
    Phase 4.
- **Phase 4 — RenderContext↔material recording done (MaterialControl FORWARD).**
  New internal module `sehle/vk/vulkan-record.{c,h}` implements the frame
  recorder. The full tutorial-1 forward path now records and executes on Vulkan
  (offscreen color+depth target, control-material cube, indexed draw) with the
  present still a cleared swap chain (Phase 5 wires the real post-process).
  - **Frame model:** `sehle_render_context_clear` → `sehle_vk_frame_begin`
    (begin command buffer + offscreen render pass + clear); `finish_frame` →
    `sehle_vk_frame_end` (end pass + submit + wait). Present is separate.
  - **Draw:** `sehle_vertex_array_render_triangles` → `sehle_vk_draw_indexed`,
    which binds the cached pipeline, the per-frame descriptor set, staged push
    constants, viewport/scissor (GL→Vulkan Y flip), the single interleaved
    vertex buffer (binding 0) and the index buffer, then `vkCmdDrawIndexed`.
  - **Uniform writes:** `sehle_program_setUniform*` branches under Vulkan to
    write per-frame UBO (`SehleVkEngine.per_frame_mapped`) or the push-constant
    staging buffer, via `sehle_vk_uniform_resolve(name)` (a name→kind/offset
    table: o2v/projection/o2v_projection/clip_plane/as2s → UBO; diffuse/opacity/
    ambient/light_* → push; samplers → binding).
  - **State storage:** `sehle_update_render_state` + `update_program/target/
    texture/viewport/flags` are store-only under Vulkan
    (`#ifndef SEHLE_VULKAN` around the `gl*` calls); `SEHLE_CHECK_ERRORS` is a
    no-op under Vulkan (no GL context).
  - **Vertex input:** the pipeline now derives a single binding-0
    (`stride = buffer.stride*4`) with per-attribute `location=i`, `offset=
    offsets[i]*4` from the `SehleVertexArray` (sehle's single-interleaved-buffer
    model). Unused attributes (e.g. texcoord on a non-textured variant) emit a
    benign "not consumed" validation warning.
  - **Bugs fixed:** (1) depth-stencil format mapped to the MoltenVK-native
    `D32_SFLOAT_S8_UINT` (no D24 in Metal); depth textures are attachment-only
    (SAMPLED usage added only when the format supports it), and the offscreen
    depth attachment ends in `DEPTH_STENCIL_ATTACHMENT_OPTIMAL`. (2) render
    target / material / mesh lifetime leaks in the tutorial now released so
    teardown is validation-clean. (3) The present path uses a dedicated command
    buffer (`command_buffers[1]`) so it no longer races the offscreen recorder.
  - **Verified:** the cube renders offscreen (36 indices, push=20 bytes) with
    **zero validation errors** (one benign "attribute not consumed" warning); GL
    build/tutorial unchanged.
- **Phase 5 — single post-process to the swap chain done.** New internal module
  `sehle/vk/vulkan-post-process.{c,h}` (`SehleVkPostProcess`) owns a fixed
  fullscreen-triangle pipeline + sampler descriptor set, plus two new dictionary
  shaders (`shaders-vk/fullscreen-triangle.txt`,
  `shaders-vk/postprocess-color-fragment.txt`). The engine owns it lazily.
  `sehle_engine_present_render_target(engine, tgt)` (replacing the Phase-1
  `present_clear` stopgap) samples the offscreen color texture into the swap
  chain: acquire → begin present pass → fullscreen draw → submit → present.
  - **Synchronization:** the offscreen render pass now has a second subpass
    dependency (0 → EXTERNAL, `COLOR_ATTACHMENT_WRITE` → `FRAGMENT_SHADER`/
    `SHADER_READ`) so the color attachment ends in `SHADER_READ_ONLY_OPTIMAL` and
    its writes are visible across the separate present submission; the present
    pass likewise gained a 0 → EXTERNAL dependency exposing its writes to
    `PRESENT_SRC`. `vkDeviceWaitIdle` and a `sehle_engine_wait_idle` helper
    resolve the teardown ordering so the post-process descriptor set and the
    offscreen texture's sampler are torn down cleanly.
  - Swap chain refactored into `sehle_vk_swapchain_acquire` /
    `sehle_vk_swapchain_submit_and_present` / `sehle_vk_swapchain_present_texture`.
  - **Verified:** the offscreen cube is presented through the post-process with
    **zero validation errors/leaks** (one benign "attribute not consumed"
    warning); GL build/tutorial unchanged.
- **Clip-correction (Y flip + Z remap) implemented.** GL clip-space matrices are
  now remapped to Vulkan at uniform-upload time (not at present): the resolver
  marks `projection` and `o2v_projection` with `SEHLE_VK_UNIFORM_CLIP_CORRECT`,
  and `sehle_program_setUniformMatrix4fv` pre-multiplies them by
  `C = diag(1, -1, 0.5, 0.5-z-offset)` (per-column: `x, -y, 0.5z+0.5w, w`) before
  writing the per-frame UBO. The `draw_indexed` viewport/scissor is now a
  straight pass-through (the Y flip moved out of the viewport into the
  projection); the `o2v` view matrix and CPU-side `ctx->proj`/`rproj`/`vspace`
  remain unflipped. This makes the flip an invariant of "how a projection leaves
  the engine", so it is consistent in every render-to-texture→sample round-trip
  (reflections, shadows, GBuffer) rather than only at present.
- **Front-face / culling correction.** The front face is
  `VK_FRONT_FACE_COUNTER_CLOCKWISE` (Vulkan default), matching OpenGL's
  `GL_CCW`. The first attempt used `VK_FRONT_FACE_CLOCKWISE` (assuming the
  projection Y-negation alone reverses winding), which produced a hollow cube
  (backface culling removed the front faces). The net winding is *not* reversed
  by the projection flip alone — `sehle_render_context_clear`/the view matrix
  (`elea_mat3x4f_set_look_at` with `+Z` up) contributes the remaining
  orientation factor — so the GL-native CCW convention is preserved end-to-end.
- **Uniform rearrangement (frequency-tiered) + `begin_frame` rename done.**
  The single per-frame UBO was replaced with a three-tier uniform model plus a
  per-object push range:
  - **Binding 0 `FrameParams`** (`projection`, `r_projection`, `clip_plane`) —
    truly per-frame, published once in `sehle_render_context_render` (not by the
    materials). `projection` is GL-clip pre-multiplied by `C=diag(1,-1,0.5,0.5)`;
    `r_projection` (added for completeness, for eye-space reconstruction) is
    post-multiplied by `C^-1`.
  - **Binding 1 `LightParams`** — the forward light block (global_ambient +
    light_ambient/diffuse/direct/pos/dir/point_attn/spot_attn), resolving the
    DNS-FORWARD push overflow. std140 vec4 packing handled by the writer via a
    per-uniform `components`/`stride` (vec3 light groups use 3-in-4).
  - **Binding 2 `ObjectParams`** — `as2s`/`o2v_array` (reserved, dynamic later).
  - **Push constants** — per-object `o2v_projection` (mat4 @0) + `o2v` (mat4x3
    @64, elea row-major 3×4 transposed+padded on upload); material data at 128.
  - **Samplers** shifted to bindings 3..18 (color@3, normal@4, specular@5,
    ambient@6).
  - The uniform resolver is now program-aware (`sehle_vk_uniform_resolve(prog,
    name, &tier,&offset,&components,&stride)`), disambiguating e.g. "ambient"
    (Control vec4 vs DNS scalar).
  - `sehle_render_context_clear` → `sehle_render_context_begin_frame` (public
    rename; it begins the command buffer/render pass on Vulkan and clears on GL).
    `static_mesh_render` no longer writes `projection` under Vulkan (still does
    under GL, since other GL renderables reuse it).
  - Verified: tutorial 1 renders with **zero validation errors/leaks**; GL
    build/tutorial unchanged.
- **MaterialDNS + forward lights done (tutorial 2 on Vulkan).**
  - `material_dns_bind` under Vulkan writes only per-material data (diffuse/
    specular/shininess/ambient → push constants; textures → samplers); the
    per-frame `clip_plane` and the forward light block are guarded with
    `#ifndef SEHLE_VULKAN` and handed to the engine instead.
  - `sehle_vk_light_write(vk, ctx)` fills the `LightParams` UBO (binding 1) from
    the render context's collected lights (global_ambient + light ambient/
    diffuse/direct/pos/dir/point_attn/spot_attn), called once per frame in
    `sehle_render_context_render`. In forward mode the lights do **not** render
    geometry — `light_display` just fills `ctx->lights[]`/`numlights` via
    `sehle_render_context_add_light` (confirmed: `setup_forward` sets
    `info.pos`/`info.point_attn`/`info.spot_attn`; no `schedule_render`).
  - `tutorial/hello2.c` ported to Vulkan (offscreen RGBA+depth target, shared
    scene code, `SDL_Vulkan_CreateSurface`, `present_render_target`), plus proper
    scene-object teardown.
  - **Three real resource-lifecycle bugs fixed along the way:**
    1. `sehle_program_dns_get_reference` / `sehle_depth_program_get_reference`
       leaked a reference per shader (never unref'd the fetched shaders); now
       unref'd after `sehle_program_add_shader` (same as material-control).
    2. `sehle_material_dns_delete` did not call `sehle_material_release`, so the
       material's program references were never dropped.
    3. `sehle_build_geometry`'s UNIT_CUBE_OUTSIDE/INSIDE branches never released
       the vertex/index buffer creation references (the GRID branch did), leaking
       4 buffers = 8 Vulkan objects; now unref'd after `set_vertex_data`/`set_index_data`.
  - Verified: tutorial 2 renders the forward-lit platform + cube with **zero
    validation errors/leaks** (one benign "attribute 2 not consumed" warning,
    expected for the no-texture variant); GL build/tutorial unchanged.
- Phase 6 — Shadow-mapping prepass (replaces re-entrant render_shadow)

  The legacy shadow path (`light::render` → `render_shadow` mid-pass, `light-directional.c`
  `directional_light_render`) briefly pauses the current render pass to generate a shadow
  map, then re-binds and continues. That is a GL-specific pattern: it works because GL
  implicitly serializes state, but it is illegal in Vulkan (self-modifying a command buffer
  mid-recording). The fix is a first-class shadow **prepass**:

  - `display` (CPU-only) collects the visible lights and, for each shadow-casting light,
    fills a `SehleShadowRequest` describing the shadow passes: one per cascade (directional),
    cone (spot), or cube face (point). The light's `render_shadow` method becomes a pure
    "describe" step — it computes matrices and appends sub-passes; it does not record or
    submit anything. Execution is delegated to the light's implementation knowledge via the
    pass list, but recording is centralized.
  - `sehle_render_context_render_shadows` iterates the sub-passes generically and records
    depth-only passes, submitting them **before** the gbuffer/light passes record. The light
    pass then only samples an already-written, already-laid-out depth texture (read-only
    depth layout).
  - Density (`stained-glass`/smoke) is a **separate** sub-pass sharing the written shadow
    depth read-only — never combined with the depth write. Pass A writes depth (loadOp=CLEAR);
    pass B loads that depth (`DEPTH_STENCIL_READ_ONLY_OPTIMAL`, depth-test no-write) into a
    target with a density **color** attachment (cleared, additive). `SehleShadowPass.density`
    flags this. The split means a depth-only light needs no color state at all.
  - This matches the existing `scene-renderer.c` `ctx_sb` inline shadow loop; that loop is
    hoisted into the prepass so it also runs on Vulkan.

  Step list (each keeps the project buildable):

  1. `SEHLE_STAGE_SHADOW` stage bit + `SehleShadowRequest`/`SehleShadowPass` (pass-list form)
     + context request list. **Done.**
  2. Depth-bias render flag (`SEHLE_DEPTH_BIAS`) replacing the hard-coded `glPolygonOffset`
     in `render_context_render_shadow`; wire to Vulkan `depthBias*` pipeline state.
  3. Depth-only shadow render target (`render-target-texture` with no color attachment,
     final depth layout `DEPTH_STENCIL_READ_ONLY_OPTIMAL`); optional density color target
     sharing the same depth view (read-only). **Done** (`sehle_render_target_texture_new_depth`,
     `depth_sample` flag; `sehle_vk_render_target_configure` gains a `depth_sample` final-layout
     mode distinct from the subpass `read_only_depth` reference). Note: the initial layout is
     still UNDEFINED on a depth-only pass with CLEAR; the shared-density path uses
     `read_only_depth=1` + `depth_sample=0` (the read-only final layout covers both).
  4. `sehle_render_context_render_shadows()` iteration over `passes[]` (pure pass).
     **Done** — iterates each request's `passes[]` with a dedicated scratch `SehleRenderContext`
     (so the main render list is untouched): set view/target/viewport, `begin_frame(depth)`,
     `display_frame(caster root)`, `render_shadow` (depth+bias); optional density sub-pass when
     `pass->density && density_target`. One Vulkan submit per begin/finish pair. The caster root
     (usually the same scene root as the main `display_frame`) is passed to `_render_shadows`
     as an argument, not per-light; request keeps `caster_mask`/`caster_stages` + optional
     `density_target`. Density still needs a target to be supplied by the light/pool (step 6).
  5. Rewire `light_display`/`render_shadow` to fill pass lists; delete the
     re-entrant `render_shadow`+`bind` bailout in `directional_light_render`.
     **Done** — `SehleLight` gained `shadow_mask` (0 = no shadow; user-set caster layer mask) and
     `shadow_stages` (default SOLID|TRANSPARENT). `light_display` schedules at STAGE_SHADOW via the
     repurposed `render_shadow` vfunc (CPU-only "describe+schedule", never called from `::render`).
     `directional_light_render` no longer renders mid-pass; it only samples the pre-written shadow. The
     directional `dirl_render_shadow` owns a per-light depth-only target (`sehle_render_target_texture_new_depth`),
     computes CSM splits (camera-frustum bbox in light space + log split factors, self-contained adaptation of
     `scene-renderer.c`), fills one pass per cascade with quadrant viewports, and schedules the request. The
     re-entrant block is removed. Point/spot `render_shadow` impls are still TODO (no callers yet).
  6. Port `scene-renderer.c`'s inline shadow loop onto the prepass. **Done** — `ctx_sb` shadow
     context removed; `sehle_scene_renderer_render_colors` now runs
     `shadow_begin → display_frame(LIGHTS, STAGE_SHADOW) → render_shadows(impl, inst)` before the
     gbuffer pass. `sehle_scene_renderer_render_directional_shadow` (and its duplicated CSM split
     math) deleted; the split math now lives in `dirl_render_shadow`. Shadow storage is resolved
     per-light via the new `SehleLightImplementation.get_shadow_texture` provider vfunc (NULL →
     private per-light depth target via `sehle_light_get_shadow_texture`), so the scene renderer no
     longer owns a shadow pool at sehle level. Reflection (mirror) targets are deferred to a later
     phase: they will live in a scene-renderer support pool as independent color+depth targets,
     sized with set limits and driven by an occlusion-query prepass between gbuffer and
     lighting/transparent.
  7. Validate GL + Vulkan; add a minimal shadow smoke test. **Partially done** — GL + Vulkan build
     clean and hello2/3/4 run with zero validation errors; the shadow prepass is dormant (default
     `shadow_mask = 0`, no tutorial exercises shadow casting yet), so an end-to-end shadow smoke
     test is TODO once point/spot and the light-pass shadow *sampling* (shadowSampler/densitySampler
     descriptor write under Vulkan) are wired.

  Texture strategy: a fixed shadow **pool** provided by the high-level engine via the
  `get_shadow_texture` vfunc (atlas/pool); the light falls back to a private per-light depth
  target when the vfunc is absent. The engine is single-in-flight today (`vkWaitForFences` at
  frame end), so no per-frame double-buffering is needed yet — grow the pool to N frames when
  N-frame pipelining lands. CSM splits may later become a `texture2DArray` (one split per layer).

  Cheap trims for later: per-light/per-scene dirty flags (skip static shadow re-render),
  per-split caster culling, cached caster index ranges, priority + max-distance cutoff, and
  front-face culling instead of depth bias on closed casters.