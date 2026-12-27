#define __HELLO5_C__

/*
 * Sehle tutorial 5
 *
 * Shadow mapping (directional light, single cascade)
 */

#include <stdio.h>
#include <stdlib.h>

#include <az/az.h>
#include <arikkei/arikkei-iolib.h>

#include <elea/aabox.h>
#include <elea/color.h>
#include <elea/geometry.h>
#include <elea/matrix3x4.h>
#include <elea/matrix4x4.h>
#include <elea/vector3.h>
#include <sehle/engine.h>
#include <sehle/index-buffer.h>
#include <sehle/light-directional.h>
#include <sehle/material-dns.h>
#include <sehle/program-overlay.h>
#include <sehle/program.h>
#include <sehle/render-context.h>
#include <sehle/render-target-deferred.h>
#include <sehle/render-target-texture.h>
#include <sehle/renderable-list.h>
#include <sehle/static-mesh.h>
#include <sehle/texture-2d.h>
#include <sehle/vertex-array.h>
#include <sehle/vertex-buffer.h>

#include <SDL2/SDL.h>

#ifdef SEHLE_VULKAN
#include <SDL2/SDL_vulkan.h>
#include <sehle/render-target.h>
#endif

#define LAYER_SCENE 1

static SDL_Window* window;
static SDL_GLContext gl_context;

static int width = 800;
static int height = 600;

/* Debug view: 0 = normal, 1..4 = depth/albedo/normal/specular, 5 = shadow map. */
static int debug_slot = 0;
/* Key 0: render the main passes from the light's view/projection. */
static int light_view = 0;

static int
debug_texture_index(int slot)
{
    switch (slot) {
        case 1: return SEHLE_RENDER_TARGET_TEXTURE_DEPTH;
        case 2: return SEHLE_RENDER_TARGET_TEXTURE_ALBEDO_AMBIENT;
        case 3: return SEHLE_RENDER_TARGET_TEXTURE_NORMAL;
        case 4: return SEHLE_RENDER_TARGET_TEXTURE_SPECULAR_SHININESS;
        default: return -1;
    }
}

static void
create_platform(SehleStaticMesh *mesh, SehleEngine *engine, SehlematerialDNS **mat_out)
{
    az_instance_init_by_type(mesh, SEHLE_TYPE_STATIC_MESH);
    sehle_static_mesh_setup(mesh, engine, LAYER_SCENE);
    SehleVertexArray *va = sehle_engine_get_standard_geometry(engine, SEHLE_GEOMETRY_GRID_8x8);
    sehle_static_mesh_set_vertex_array(mesh, va);
    az_object_unref((AZObject *) va);

    SehlematerialDNS *mat = sehle_material_dns_new(engine);
    sehle_material_dns_set_has_colors(mat, 0);
    sehle_material_dns_set_transparent(mat, 0, 0);
    *mat_out = mat;

    sehle_static_mesh_resize_materials(mesh, 1);
    sehle_static_mesh_set_material(mesh, 0, SEHLE_MATERIAL_DNS_MATERIAL_IMPLEMENTATION, &mat->material_inst);
    sehle_static_mesh_resize_fragments(mesh, 1);
    mesh->frags[0].first = 0;
    mesh->frags[0].n_indices = va->ibuf->buffer.n_elements;
    mesh->frags[0].mat_idx = 0;

    EleaMat3x4f m;
    elea_mat3x4f_set_scale_xyz(&m, 20, 20, 20);
    elea_mat3x4f_translate_left_xyz(&mesh->r2w, &m, -10, -10, 0);
    elea_aabox3f_set_values(&mesh->renderable_inst.bbox, -10, -10, 0, 10, 10, 0);
}

/* cube = 0, sphere = 1 */
static void
create_shape(SehleStaticMesh *mesh, SehleEngine *engine, unsigned int type,
    SehleMaterialImplementation *mat_impl, SehleMaterialInstance *mat_inst)
{
    unsigned int n_vertices, n_indices;
    if (type == 0) { n_vertices = 24; n_indices = 36; }
    else { elea_generate_sphere(NULL, 0, NULL, 0, NULL, 0, NULL, 1, 3, 1, &n_vertices, &n_indices); }

    SehleVertexBuffer *vbuf = sehle_vertex_buffer_new(engine, NULL, SEHLE_BUFFER_STATIC);
    sehle_vertex_buffer_setup_attrs(vbuf, n_vertices, SEHLE_ATTRIBUTE_VERTEX, 3, SEHLE_ATTRIBUTE_NORMAL, 3, SEHLE_ATTRIBUTE_TEXCOORD0, 2, SEHLE_ATTRIBUTE_COLOR, 4, -1);
    SehleIndexBuffer *ibuf = sehle_index_buffer_new(engine, NULL, SEHLE_BUFFER_STATIC);
    sehle_index_buffer_resize(ibuf, n_indices);
    float *vertices = sehle_vertex_buffer_map(vbuf, SEHLE_BUFFER_WRITE);
    uint32_t *indices = sehle_index_buffer_map(ibuf, SEHLE_BUFFER_WRITE);
    if (type == 0) {
        EleaVec3f p0 = {-1, -1, -1};
        EleaVec3f p1 = {1, 1, 1};
        elea_generate_box(vertices, 12 * 4, vertices + 3, 12 * 4, vertices + 6, 12 * 4, indices, &p0, &p1, 1);
    } else {
        elea_generate_sphere(vertices, 12 * 4, vertices + 3, 12 * 4, vertices + 6, 12 * 4, indices, 1, 3, 1, &n_vertices, &n_indices);
    }
    for (int i = 0; i < n_vertices; i++) {
        float *v = vertices + 12 * i;
        v[8 + 0] = 0.7f;
        v[8 + 1] = 0.7f;
        v[8 + 2] = 0.7f;
        v[8 + 3] = 1.0f;
    }
    sehle_vertex_buffer_unmap(vbuf);
    sehle_index_buffer_unmap(ibuf);
    SehleVertexArray *va = sehle_vertex_array_new_from_buffers(engine, NULL, vbuf, ibuf);

    az_instance_init_by_type(mesh, SEHLE_TYPE_STATIC_MESH);
    sehle_static_mesh_setup(mesh, engine, LAYER_SCENE);
    sehle_static_mesh_set_vertex_array(mesh, va);
    az_object_unref((AZObject *) va);
    az_object_unref((AZObject *) vbuf);
    az_object_unref((AZObject *) ibuf);
    mesh->renderable_inst.bbox = EleaAABox3fInfinite;

    sehle_static_mesh_resize_materials(mesh, 1);
    sehle_static_mesh_set_material(mesh, 0, mat_impl, mat_inst);
    sehle_static_mesh_resize_fragments(mesh, 1);
    mesh->frags[0].first = 0;
    mesh->frags[0].n_indices = n_indices;
    mesh->frags[0].mat_idx = 0;
}

static void
place_shape(SehleStaticMesh *mesh, EleaVec3f pos, float scale)
{
    EleaMat3x4f m;
    elea_mat3x4f_set_scale_xyz(&m, scale, scale, scale);
    elea_mat3x4f_translate_left_xyz(&mesh->r2w, &m, pos.x, pos.y, pos.z);
}

static void
setup_sdl()
{
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) < 0) {
        fprintf(stderr, "Cannot initialize SDL\n");
        exit(1);
    }
    atexit(SDL_Quit);
#ifndef SEHLE_VULKAN
    if (!SDL_GL_LoadLibrary(NULL)) fprintf(stderr, "SDL_GL_LoadLibrary:%s\n", SDL_GetError());
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_ACCELERATED_VISUAL, 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    window = SDL_CreateWindow("Sehle Tutorial 5", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, width, height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_OPENGL);
    if (!window) fprintf(stderr, "SDL_CreateWindow:%s\n", SDL_GetError());
    gl_context = SDL_GL_CreateContext(window);
    if (!gl_context) { fprintf(stderr, "SDL_GL_CreateContext:%s\n", SDL_GetError()); exit(1); }
    SDL_GL_SetSwapInterval(0);
#else
    if (SDL_Vulkan_LoadLibrary(NULL) != 0) {
        fprintf(stderr, "SDL_Vulkan_LoadLibrary:%s\n", SDL_GetError());
        exit(1);
    }
    window = SDL_CreateWindow("Sehle Tutorial 5", SDL_WINDOWPOS_UNDEFINED,
        SDL_WINDOWPOS_UNDEFINED, width, height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);
    if (!window) { fprintf(stderr, "SDL_CreateWindow:%s\n", SDL_GetError()); exit(1); }
#endif
}

int
main(int argc, const char **argv)
{
    az_init();
    setup_sdl();

    SehleEngine *engine = sehle_engine_new();
#ifdef SEHLE_VULKAN
    if (!engine->vk) { fprintf(stderr, "Vulkan backend unavailable\n"); return 1; }
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (!SDL_Vulkan_CreateSurface(window, sehle_engine_get_vk_instance(engine), &surface)) {
        fprintf(stderr, "SDL_Vulkan_CreateSurface:%s\n", SDL_GetError());
        return 1;
    }
    if (!sehle_engine_setup_surface(engine, surface)) return 1;
#else
    sehle_engine_ensure_started(engine);
    if (!engine->running) { fprintf(stderr, "main:Cannot start sehle engine\n"); exit(1); }
#endif

#ifndef SEHLE_VULKAN
    SehleRenderTarget *tgt_viewport = sehle_render_target_new_viewport(engine, width, height);
#endif

    /*
     * Create deferred and framebuffer targets.
     */
    SehleRenderTargetDeferred *tgt_gbuf = sehle_render_target_deferred_new(engine, (const uint8_t *) "scene-gbuffer", width, height);
    SehleRenderTargetTexture *tgt_fbuf = sehle_render_target_texture_new(engine, (const uint8_t *) "scene-framebuffer", width, height, SEHLE_TEXTURE_RGBA, SEHLE_TEXTURE_U8, 1, 1);
    sehle_render_target_texture_set_depth(tgt_fbuf, 1, tgt_gbuf->tex[SEHLE_RENDER_TARGET_TEXTURE_DEPTH]);

    /*
     * Set up the rendering context.
     */
    SehleRenderContext ctx;
    sehle_render_context_setup(&ctx, engine);
    ctx.global_ambient = elea_color4f_from_rgba(0.3f, 0.1f, 0.1f, 1.0f);

    /*
     * Create render list for the scene. The render list is a collection of renderable objects.
     */
    SehleRenderableList list;
    sehle_renderable_list_setup(&list, engine, LAYER_SCENE);

    /*
     * Shared DNS material for the shadow-casting shapes.
     */
    SehlematerialDNS shape_mat;
    az_instance_init_by_type(&shape_mat, SEHLE_TYPE_MATERIAL_DNS);
    sehle_material_dns_set_has_colors(&shape_mat, 0);
    sehle_material_dns_set_transparent(&shape_mat, 0, 0);

    /*
     * Create objects - a platform, 2 cubes and 2 spheres floating above it.
     */
    SehleStaticMesh platform;
    SehlematerialDNS *platform_mat = NULL;
    create_platform(&platform, engine, &platform_mat);
    sehle_renderable_list_add_child(&list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &platform.renderable_inst);
    /* 2 cubes + 2 spheres floating 1-4m above the platform. */
    SehleStaticMesh shapes[4];
    float shape_pos[4][3] = { { -3, -3, 1.5f }, { 3, -2, 2.5f }, { -3, 3, 3.0f }, { 2, 3, 4.0f } };
    float shape_scale[4] = { 1.0f, 1.2f, 0.8f, 1.0f };
    for (int i = 0; i < 4; i++) {
        create_shape(&shapes[i], engine, i < 2 ? 0 : 1,
            SEHLE_MATERIAL_DNS_MATERIAL_IMPLEMENTATION, &shape_mat.material_inst);
        place_shape(&shapes[i], (EleaVec3f) { shape_pos[i][0], shape_pos[i][1], shape_pos[i][2] },
            shape_scale[i]);
        sehle_renderable_list_add_child(&list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &shapes[i].renderable_inst);
    }

    /*
     * Directional light with a single-cascade shadow map. The shadow prepass
     * renders shadow-casting geometry (layer mask shadow_mask) from the light's
     * point of view; the deferred light pass then samples it.
     */
    SehleDirectionalLightImplementation dirl_impl;
    SehleDirectionalLightInstance dirl_inst;
    az_implementation_init_by_type((AZImplementation *) &dirl_impl, SEHLE_TYPE_DIRECTIONAL_LIGHT);
    az_instance_init((AZImplementation *) &dirl_impl, &dirl_inst);
    sehle_directional_light_setup(&dirl_inst, engine, 0, 1);
    dirl_inst.light_inst.diffuse = (EleaColor4f) { 0.1f, 0.1f, 0.2f, 1.0f };
    dirl_inst.light_inst.direct = (EleaColor4f) { 0.1f, 0.1f, 0.2f, 1.0f };
    dirl_inst.light_inst.shadow_mask = LAYER_SCENE; /* cast shadows from the scene layer */
    sehle_renderable_list_add_child(&list, &dirl_impl.light_impl.renderable_impl, &dirl_inst.light_inst.renderable_inst);

    sehle_renderable_list_update_visuals(&list);

    EleaVec3f viewpoint = { 8, 12, 10 };
    EleaVec3f target = { 0, 0, 1 };
    EleaMat3x4f v2w;
    elea_mat3x4f_set_look_at(&v2w, &viewpoint, &target, &EleaVec3fZ);
    EleaMat4x4f proj;
    elea_mat4x4f_set_frustum_fov(&proj, 5.0f, (float) width / height, 5.0f, 30.0f);
    //elea_mat4x4f_set_ortho(&proj, -10, 10, -10, 10, 0, 30);
    sehle_render_context_set_view(&ctx, &v2w, &proj);

#ifndef SEHLE_VULKAN
    SehleProgram *prog_overlay = sehle_program_overlay_get_reference(engine, SEHLE_PROGRAM_OVERLAY_HAS_TEXTURE, 0);
#endif

    sehle_render_context_bind(&ctx);

    double start = arikkei_get_time();
    float azimuth = 0;
    float elev = 0.6f;
    EleaVec3f lpos = { 40 * (float) cos(azimuth), 40 * (float) sin(azimuth), 40 * elev };
    elea_mat3x4f_set_look_at(&dirl_inst.light_inst.l2w, &lpos, &EleaVec3f0, &EleaVec3fZ);

    unsigned int alive = 1;
    unsigned int n_frames = 0;
    unsigned int max_frames = 0;
    { const char *tf = getenv("SEHLE_TEST_FRAMES"); if (tf) max_frames = (unsigned int) atoi(tf); }
    while (alive) {
        if (max_frames && n_frames >= max_frames) { alive = 0; break; }
        n_frames += 1;

        SDL_Event evt;
        SDL_PollEvent(&evt);
        switch (evt.type) {
            case SDL_KEYDOWN:
                if (evt.key.keysym.sym == SDLK_ESCAPE) alive = 0;
                else if (evt.key.keysym.sym == SDLK_0) light_view = !light_view;
                else if (evt.key.keysym.sym == SDLK_1) debug_slot = (debug_slot == 1) ? 0 : 1;
                else if (evt.key.keysym.sym == SDLK_2) debug_slot = (debug_slot == 2) ? 0 : 2;
                else if (evt.key.keysym.sym == SDLK_3) debug_slot = (debug_slot == 3) ? 0 : 3;
                else if (evt.key.keysym.sym == SDLK_4) debug_slot = (debug_slot == 4) ? 0 : 4;
                else if (evt.key.keysym.sym == SDLK_5) debug_slot = (debug_slot == 5) ? 0 : 5;
                break;
            case SDL_WINDOWEVENT:
                if (evt.window.event == SDL_WINDOWEVENT_RESIZED) {
                    width = evt.window.data1;
                    height = evt.window.data2;
                    SDL_SetWindowSize(window, width, height);
#ifndef SEHLE_VULKAN
                    sehle_render_target_resize(tgt_viewport, width, height);
#else
                    sehle_engine_update_surface(engine, surface);
#endif
                    sehle_render_context_set_viewport(&ctx, 0, 0, width, height);
                }
                break;
            case SDL_QUIT:
                alive = 0;
                break;
        }

        double time = arikkei_get_time() - start;

        /* Animate the light: orbit the direction and vary the elevation. */
        float azimuth = (float) (time * 0.4);
        float elev = 0.6f + 0.35f * (float) sin(time * 0.5);
        EleaVec3f lpos = { 40 * (float) cos(azimuth), 40 * (float) sin(azimuth), 40 * elev };
        elea_mat3x4f_set_look_at(&dirl_inst.light_inst.l2w, &lpos, &EleaVec3f0, &EleaVec3fZ);

        sehle_render_context_reset(&ctx);
        ctx.global_ambient = elea_color4f_from_rgba(0.3f, 0.1f, 0.1f, 1.0f);
        sehle_render_context_set_view(&ctx, &v2w, &proj);

        /* Shadow prepass: uses the real main camera to fit the light frustum. */
        sehle_render_context_shadow_begin(&ctx);
        sehle_render_context_display_frame(&ctx, SEHLE_RENDERABLE_LIST_RENDERABLE_IMPLEMENTATION,
            &list.collection_inst.renderable_inst, LAYER_SCENE, SEHLE_STAGE_SHADOW);
        sehle_render_context_render_shadows(&ctx, SEHLE_RENDERABLE_LIST_RENDERABLE_IMPLEMENTATION,
            &list.collection_inst.renderable_inst);

        /* Debug: render the main passes from the shadow camera's eye (view + ortho
         * projection) to inspect how the light frames the scene (the shadow map is
         * rendered from exactly this view). */
        if (light_view) {
            sehle_render_context_set_view(&ctx, &dirl_inst.shadow_view, &dirl_inst.shadow_projection);
        } else {
            sehle_render_context_set_view(&ctx, &v2w, &proj);
        }

        /* GBuffer pass. */
        sehle_render_context_set_target(&ctx, (SehleRenderTarget *) tgt_gbuf);
        sehle_render_context_set_viewport(&ctx, 0, 0, width, height);
        sehle_render_context_begin_frame(&ctx, 1, 1, &EleaColor4fBlack);
        sehle_render_context_display_frame(&ctx, SEHLE_RENDERABLE_LIST_RENDERABLE_IMPLEMENTATION,
            &list.collection_inst.renderable_inst, LAYER_SCENE, SEHLE_STAGE_SOLID);
        sehle_render_context_render_gbuffer(&ctx);
        sehle_render_context_finish_frame(&ctx);

        /* Lighting pass. */
        sehle_render_context_set_target(&ctx, (SehleRenderTarget *) tgt_fbuf);
        sehle_render_context_set_viewport(&ctx, 0, 0, width, height);
        sehle_render_context_bind(&ctx);
        sehle_render_context_begin_frame(&ctx, 0, 1, &EleaColor4fBlack);

        sehle_render_context_bind_gbuf_textures(&ctx,
            tgt_gbuf->tex[SEHLE_RENDER_TARGET_TEXTURE_DEPTH],
            tgt_gbuf->tex[SEHLE_RENDER_TARGET_TEXTURE_NORMAL],
            tgt_gbuf->tex[SEHLE_RENDER_TARGET_TEXTURE_ALBEDO_AMBIENT],
            tgt_gbuf->tex[SEHLE_RENDER_TARGET_TEXTURE_SPECULAR_SHININESS], 0, 0, 1.0f, 1.0f);

        sehle_render_context_display_frame(&ctx, SEHLE_RENDERABLE_LIST_RENDERABLE_IMPLEMENTATION,
            &list.collection_inst.renderable_inst, LAYER_SCENE, SEHLE_STAGE_LIGHTS);
        sehle_render_context_render_lights(&ctx);
        sehle_render_context_finish_frame(&ctx);

#ifdef SEHLE_VULKAN
        if (debug_slot == 5) {
            sehle_engine_present_texture(engine, dirl_inst.light_inst.shadow);
        } else if (debug_slot) {
            sehle_engine_present_texture(engine, (SehleTexture *) tgt_gbuf->tex[debug_texture_index(debug_slot)]);
        } else {
            sehle_engine_present_render_target(engine, (SehleRenderTarget *) tgt_fbuf);
        }
#else
        SehleTexture2D *present_tex = NULL;
        if (debug_slot == 5) present_tex = (SehleTexture2D *) dirl_inst.light_inst.shadow;
        else if (debug_slot) present_tex = tgt_gbuf->tex[debug_texture_index(debug_slot)];
        else present_tex = tgt_fbuf->texcolor;

        sehle_render_context_set_target(&ctx, tgt_viewport);
        sehle_render_context_set_viewport(&ctx, 0, 0, width, height);
        sehle_render_context_set_program(&ctx, prog_overlay);
        ctx.render_state.flags = SEHLE_RENDER_STATE_DEFAULT;
        sehle_render_flags_clear(&ctx.render_state.flags, SEHLE_DEPTH_TEST | SEHLE_DEPTH_WRITE | SEHLE_BLEND);
        sehle_render_context_set_texture_to_channel(&ctx, (SehleTexture *) present_tex, 0);
        sehle_render_context_bind(&ctx);
        sehle_program_setUniform1i(prog_overlay, SEHLE_PROGRAM_OVERLAY_TEXTURE, 0);
        sehle_render_context_draw_overlay_rect_2d(&ctx, 0, 0, width, height, 0, 0, 1, 1);
        SDL_GL_SwapWindow(window);
#endif
    }

#ifdef SEHLE_VULKAN
    sehle_engine_wait_idle(engine);
#endif

    sehle_render_context_release(&ctx);
    sehle_renderable_list_clear(&list);
    sehle_renderable_list_release(&list);
    az_instance_finalize_by_type(&platform, SEHLE_TYPE_STATIC_MESH);
    sehle_material_dns_delete(platform_mat);
    for (int i = 0; i < 4; i++) az_instance_finalize_by_type(&shapes[i], SEHLE_TYPE_STATIC_MESH);
    az_instance_finalize_by_type(&shape_mat, SEHLE_TYPE_MATERIAL_DNS);
    sehle_light_release(&dirl_inst.light_inst);
    az_instance_finalize((AZImplementation *) &dirl_impl, &dirl_inst);
    sehle_render_target_texture_set_depth(tgt_fbuf, 0, NULL);
    az_object_unref((AZObject *) tgt_fbuf);
    az_object_unref((AZObject *) tgt_gbuf);

    sehle_engine_delete(engine);
    SDL_DestroyWindow(window);
#ifndef SEHLE_VULKAN
    SDL_GL_DeleteContext(gl_context);
#endif
    SDL_Quit();
    return 0;
}