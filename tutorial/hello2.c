#define __HELLO2_C__

/*
 * Sehle tutorial 2
 *
 * Simple forward lighting
 */

#include <stdio.h>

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
#include <sehle/light-spot.h>
#include <sehle/light-point.h>
#include <sehle/material-control.h>
#include <sehle/material-dns.h>
#include <sehle/render-context.h>
#include <sehle/render-target.h>
#include <sehle/renderable-list.h>
#include <sehle/static-mesh.h>
#include <sehle/texture-2d.h>
#include <sehle/vertex-array.h>
#include <sehle/vertex-buffer.h>

#include <SDL2/SDL.h>

#ifdef SEHLE_VULKAN
#include <SDL2/SDL_vulkan.h>
#include <sehle/render-target-texture.h>
#endif

static SDL_Window* window;
static SDL_GLContext gl_context;

static int width = 800;
static int height = 600;

/*
 * A base render layer
 */

#define LAYER_SCENE 1

/*
 * A helper function to create 20x20m ground platform
 */

static void
create_platform(SehleStaticMesh *mesh, SehleEngine *engine, SehlematerialDNS **mat_out)
{
    az_instance_init_by_type(mesh, SEHLE_TYPE_STATIC_MESH);
    sehle_static_mesh_setup(mesh, engine, LAYER_SCENE);
    /* Use pre-built flat rectangle as geometry */
    SehleVertexArray *va = sehle_engine_get_standard_geometry(engine, SEHLE_GEOMETRY_GRID_8x8);
    sehle_static_mesh_set_vertex_array(mesh, va);
    az_object_unref((AZObject *) va);

    /* Create material with lighting */
    SehlematerialDNS *mat = sehle_material_dns_new(engine);
    sehle_material_dns_set_has_colors(mat, 0);
    sehle_material_dns_set_transparent(mat, 0, 0);
    *mat_out = mat;

    /* Add material slot to static mesh and set material */
    sehle_static_mesh_resize_materials(mesh, 1);
    sehle_static_mesh_set_material(mesh, 0, SEHLE_MATERIAL_DNS_MATERIAL_IMPLEMENTATION, &mat->material_inst);
    /*
     * Set up static mesh fragment
     */
    sehle_static_mesh_resize_fragments(mesh, 1);
    mesh->frags[0].first = 0;
    mesh->frags[0].n_indices = va->ibuf->buffer.n_elements;
    mesh->frags[0].mat_idx = 0;

    EleaMat3x4f m;
    elea_mat3x4f_set_scale_xyz(&m, 20, 20, 20);
    elea_mat3x4f_translate_left_xyz(&mesh->r2w, &m, -10, -10, 0);

    elea_aabox3f_set_values(&mesh->renderable_inst.bbox, -10, -10, 0, 10, 10, 0);
}

static void
create_cube(SehleStaticMesh *mesh, SehleEngine *engine, EleaVec3f pos, SehlematerialDNS **mat_out)
{
    az_instance_init_by_type(mesh, SEHLE_TYPE_STATIC_MESH);
    sehle_static_mesh_setup(mesh, engine, LAYER_SCENE);
    SehleVertexArray *va = sehle_engine_get_standard_geometry(engine, SEHLE_GEOMETRY_UNIT_CUBE_OUTSIDE);
    sehle_static_mesh_set_vertex_array(mesh, va);
    az_object_unref((AZObject *) va);

    /* Create material with lighting */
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

    elea_mat3x4f_set_translate(&mesh->r2w, &pos);

    elea_aabox3f_set_values(&mesh->renderable_inst.bbox, pos.x - 2, pos.y - 2, pos.z - 2, pos.x + 2, pos.y + 2, pos.z + 2);
}

#ifndef SEHLE_VULKAN
static void
setup_sdl()
{
    if (!SDL_GL_LoadLibrary(NULL)) {
        fprintf(stderr, "SDL_GL_LoadLibrary:%s\n", SDL_GetError());
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);

    if (!SDL_GL_SetAttribute(SDL_GL_ACCELERATED_VISUAL, 1)) {
        fprintf(stderr, "SDL_GL_SetAttribute:%s\n", SDL_GetError());
    }
    if (!SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4)) {
        fprintf(stderr, "SDL_GL_SetAttribute:%s\n", SDL_GetError());
    }
    if (!SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1)) {
        fprintf(stderr, "SDL_GL_SetAttribute:%s\n", SDL_GetError());
    }

    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    window = SDL_CreateWindow("Sehle Tutorial 2", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, width, height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_OPENGL);
    if (!window) {
        fprintf(stderr, "SDL_CreateWindow:%s\n", SDL_GetError());
    }
    gl_context = SDL_GL_CreateContext(window);
    if (!gl_context) {
        fprintf(stderr, "SDL_GL_CreateContext:%s\n", SDL_GetError());
        exit(1);
    }
    int major, minor;
    SDL_GL_GetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, &major);
    SDL_GL_GetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, &minor);
    fprintf(stderr, "OpenGL version %d.%d\n", major, minor);
    SDL_GL_SetSwapInterval(0);
}
#endif

int
main(int argc, const char **argv)
{
    az_init();

    /* Initialize SDL */
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) < 0) {
        fprintf(stderr, "Cannot initialize SDL\n");
        exit(1);
    }
    atexit(SDL_Quit);

#ifdef SEHLE_VULKAN
    if (SDL_Vulkan_LoadLibrary(NULL) != 0) {
        fprintf(stderr, "SDL_Vulkan_LoadLibrary:%s\n", SDL_GetError());
        return 1;
    }
    window = SDL_CreateWindow("Sehle Tutorial 2", SDL_WINDOWPOS_UNDEFINED,
        SDL_WINDOWPOS_UNDEFINED, width, height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);
    if (!window) {
        fprintf(stderr, "SDL_CreateWindow:%s\n", SDL_GetError());
        return 1;
    }
#else
    setup_sdl();
#endif

    /*
     * Create sehle engine
     */
    SehleEngine *engine = sehle_engine_new();
#ifndef SEHLE_VULKAN
    sehle_engine_ensure_started(engine);
    if (!engine->running) {
        fprintf (stderr, "main:Cannot start sehle engine (invalid/missing OpenGL context?)");
        exit(1);
    }
#else
    if (!engine->vk) {
        fprintf(stderr, "Vulkan backend unavailable\n");
        return 1;
    }
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (!SDL_Vulkan_CreateSurface(window, sehle_engine_get_vk_instance(engine), &surface)) {
        fprintf(stderr, "SDL_Vulkan_CreateSurface:%s\n", SDL_GetError());
        return 1;
    }
    if (!sehle_engine_setup_surface(engine, surface)) {
        fprintf(stderr, "sehle_engine_setup_surface failed\n");
        return 1;
    }
#endif

    /*
     * Create a render target for drawing into viewport/offscreen
     */
#ifdef SEHLE_VULKAN
    SehleRenderTarget *tgt = (SehleRenderTarget *) sehle_render_target_texture_new(engine, (const uint8_t *) "offscreen", width, height, SEHLE_TEXTURE_RGBA, SEHLE_TEXTURE_U8, 1, 0);
#else
    SehleRenderTarget *tgt = sehle_render_target_new_viewport(engine, width, height);
#endif

    /*
     * Create render context
     */
    SehleRenderContext ctx;
    sehle_render_context_setup(&ctx, engine);
    sehle_render_context_set_target (&ctx, tgt);
    sehle_render_context_set_viewport (&ctx, 0, 0, width, height);

    /*
     * Renderable collection
     */
    SehleRenderableList list;
    sehle_renderable_list_setup(&list, engine, LAYER_SCENE);

    /* First create 10x10m platform at z=0 */
    SehleStaticMesh platform;
    SehlematerialDNS *platform_mat = NULL;
    create_platform(&platform, engine, &platform_mat);
    sehle_renderable_list_add_child(&list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &platform.renderable_inst);

    /* Now create 2m cube hovering above it */
    SehleStaticMesh mesh;
    SehlematerialDNS *cube_mat = NULL;
    create_cube(&mesh, engine, (EleaVec3f) {0, 0, 2}, &cube_mat);
    sehle_renderable_list_add_child(&list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &mesh.renderable_inst);

    /*
     * Lights (forward mode: lights only inform the render context via window
     * instead of rendering geometry).
     */
    SehleDirectionalLightImplementation dirl_impl;
    SehleDirectionalLightInstance dirl_inst;
    az_implementation_init_by_type((AZImplementation *) &dirl_impl, SEHLE_TYPE_DIRECTIONAL_LIGHT);
    az_instance_init((AZImplementation *) &dirl_impl, &dirl_inst);
    sehle_directional_light_setup(&dirl_inst, engine, 0, 0);
    dirl_inst.light_inst.diffuse = EleaColor4fBlue;
    EleaVec3f light_pos = {-100, 100, 100};
    elea_mat3x4f_set_look_at(&dirl_inst.light_inst.l2w, &light_pos, &EleaVec3f0, &EleaVec3fZ);
    sehle_renderable_list_add_child(&list, &dirl_impl.light_impl.renderable_impl, &dirl_inst.light_inst.renderable_inst);

    EleaVec3f point_pos = {5, -5, 2};
    SehlePointLightImplementation point_impl;
    SehlePointLightInstance point_inst;
    az_implementation_init_by_type((AZImplementation *) &point_impl, SEHLE_TYPE_POINT_LIGHT);
    az_instance_init((AZImplementation *) &point_impl, &point_inst);
    sehle_point_light_setup(&point_inst, engine, 0);
    point_inst.light_inst.ambient = elea_color4f_div(EleaColor4fRed, 3);
    point_inst.light_inst.diffuse = EleaColor4fRed;
    sehle_point_light_set_point_attenuation (&point_inst, 2.0f, 10.0f, 2);
    elea_mat3x4f_set_translate(&point_inst.light_inst.l2w, &point_pos);
    sehle_point_light_update_visuals(&point_inst);
    sehle_renderable_list_add_child(&list, &point_impl.light_impl.renderable_impl, &point_inst.light_inst.renderable_inst);

    EleaVec3f spot_pos = {-2, 2, 4};
    SehleSpotLightImplementation spot_impl;
    SehleSpotLightInstance spot_inst;
    az_implementation_init_by_type((AZImplementation *) &spot_impl, SEHLE_TYPE_SPOT_LIGHT);
    az_instance_init((AZImplementation *) &spot_impl, &spot_inst);
    sehle_spot_light_setup(&spot_inst, engine, 0);
    spot_inst.light_inst.ambient = elea_color4f_div(EleaColor4fGreen, 3);
    spot_inst.light_inst.diffuse = EleaColor4fGreen;
    sehle_spot_light_set_point_attenuation (&spot_inst, 0, 20.0f, 1);
    sehle_spot_light_set_spot_attenuation (&spot_inst, 0.6f, 0.75f, 1);
    sehle_spot_light_update_geometry(&spot_inst);
    elea_mat3x4f_set_look_at(&spot_inst.light_inst.l2w, &spot_pos, &EleaVec3f0, &EleaVec3fZ);
    sehle_spot_light_update_visuals(&spot_inst);
    sehle_renderable_list_add_child(&list, &spot_impl.light_impl.renderable_impl, &spot_inst.light_inst.renderable_inst);

    /*
     * Update mask and bbox to cover all renderables.
     */
    sehle_renderable_list_update_visuals(&list);

    /*
     * Set up view and projection matrices
     */
    EleaVec3f viewpoint = {10, 20, 20};
    EleaMat3x4f v2w;
    elea_mat3x4f_set_look_at(&v2w, &viewpoint, &EleaVec3f0, &EleaVec3fZ);
    EleaMat4x4f proj;
    elea_mat4x4f_set_frustum_fov(&proj, 0.01f, (float) width / height, 0.01f, 100.0f);
    sehle_render_context_set_view (&ctx, &v2w, &proj);

    sehle_render_context_bind(&ctx);

    double start = arikkei_get_time();
    double time, x, y;
    unsigned int alive = 1;
    while (alive) {
        SDL_Event evt;
        SDL_PollEvent(&evt);
        switch (evt.type) {
            case SDL_MOUSEBUTTONDOWN:
                break;
            case SDL_MOUSEBUTTONUP:
                break;
            case SDL_MOUSEMOTION:
                break;
            case SDL_MOUSEWHEEL:
                break;
            case SDL_KEYDOWN:
                if (evt.key.keysym.sym == SDLK_ESCAPE) {
                    alive = 0;
                }
                break;
            case SDL_KEYUP:
                break;
            case SDL_TEXTINPUT:
                break;
            case SDL_WINDOWEVENT:
                switch (evt.window.event) {
                    case SDL_WINDOWEVENT_RESIZED:
                        width = evt.window.data1;
                        height = evt.window.data2;
                        SDL_SetWindowSize(window, width, height);
                        sehle_render_target_resize(tgt, width, height);
                        sehle_render_context_set_viewport(&ctx, 0, 0, width, height);
#ifdef SEHLE_VULKAN
                        sehle_engine_update_surface(engine, surface);
#endif
                        break;
                }
                break;
            case SDL_QUIT:
                alive = 0;
                break;
            default:
                time = arikkei_get_time() - start;
                /* Rotate the cube */
                elea_mat3x4f_set_rotation_axis_angle(&mesh.r2w, &EleaVec3fZ, fmod(time / 10, 2 * M_PI));

                /* Rotate directional light and change its intensity */
                light_pos.x = 100 * cos(time);
                light_pos.y = 100 * sin(time);
                elea_mat3x4f_set_look_at(&dirl_inst.light_inst.l2w, &light_pos, &EleaVec3f0, &EleaVec3fZ);
                dirl_inst.light_inst.diffuse = elea_color4f_mul(EleaColor4fBlue, (1 + sin(time / 2)) / 2);

                /* Rotate the position of point light around the center */
                point_pos.x = -5 * cos(-time);
                point_pos.y = -5 * sin(-time);
                elea_mat3x4f_set_translate(&point_inst.light_inst.l2w, &point_pos);

                /* Rotate the direction of spot light */
                EleaVec3f spot_dst;
                spot_dst.x = spot_pos.x + 2 * cos(time);
                spot_dst.y = spot_pos.y + 2 * sin(time);
                spot_dst.z = 0;
                elea_mat3x4f_set_look_at(&spot_inst.light_inst.l2w, &spot_pos, &spot_dst, &EleaVec3fZ);

                break;
        }
        /* Re-bind context */
        sehle_render_context_bind(&ctx);
        /* Clear frame */
        sehle_render_context_begin_frame (&ctx, 1, 1, &EleaColor4fBlack);
        /* Display renderable */
        sehle_render_context_display_frame(&ctx, SEHLE_RENDERABLE_LIST_RENDERABLE_IMPLEMENTATION, &list.collection_inst.renderable_inst, LAYER_SCENE, SEHLE_STAGE_FORWARD);
        /* Render everything that was submitted at display stage  */
        sehle_render_context_render (&ctx, SEHLE_STAGE_FORWARD, SEHLE_RENDER_FORWARD, 1, 0);
        /* Clean up context */
        sehle_render_context_finish_frame(&ctx);

#ifdef SEHLE_VULKAN
        sehle_engine_present_render_target(engine, tgt);
#else
        SDL_GL_SwapWindow(window);
#endif
    }

#ifdef SEHLE_VULKAN
    sehle_engine_wait_idle(engine);
#endif

    /* Release scene objects so their Vulkan/GL resources are freed. */
    sehle_render_context_release(&ctx);
    sehle_renderable_list_clear(&list);
    sehle_renderable_list_release(&list);
    az_instance_finalize_by_type(&platform, SEHLE_TYPE_STATIC_MESH);
    az_instance_finalize_by_type(&mesh, SEHLE_TYPE_STATIC_MESH);
    sehle_material_dns_delete(platform_mat);
    sehle_material_dns_delete(cube_mat);
    sehle_light_release(&dirl_inst.light_inst);
    sehle_light_release(&point_inst.light_inst);
    sehle_light_release(&spot_inst.light_inst);
    az_instance_finalize((AZImplementation *) &dirl_impl, &dirl_inst);
    az_instance_finalize((AZImplementation *) &point_impl, &point_inst);
    az_instance_finalize((AZImplementation *) &spot_impl, &spot_inst);

#ifdef SEHLE_VULKAN
    az_object_unref((AZObject *) tgt);
#endif
    sehle_engine_delete(engine);

    SDL_DestroyWindow(window);
#ifndef SEHLE_VULKAN
    SDL_GL_DeleteContext(gl_context);
#endif
    SDL_Quit();

    return 0;
}