#define __HELLO4_C__

/*
 * Sehle tutorial 4
 *
 * Deferred lighting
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
#include <sehle/light-spot.h>
#include <sehle/light-point.h>
#include <sehle/material-control.h>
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

#define LAYER_SOLID 1
#define LAYER_DEBUG 65536

static SDL_Window* window;
static SDL_GLContext gl_context;

static int width = 800;
static int height = 600;

#define LAYER_SCENE 1

/* Debug view: 0 = normal, 1..4 = depth/albedo/normal/specular GBuffer texture. */
static int debug_slot = 0;

typedef struct _HelloShape HelloShape;

enum {
    CUBE,
    SPHERE
};

struct _HelloShape {
    SehleStaticMesh mesh;
    EleaVec3f pos;
};

static void
create_shape(HelloShape *shape, SehleEngine *engine, unsigned int type, int dir,
    SehleMaterialImplementation *mat_impl, SehleMaterialInstance *mat_inst)
{
    unsigned int n_vertices, n_indices;
    if (type == CUBE) {
        n_vertices = 24;
        n_indices = 36;
    } else {
        elea_generate_sphere(NULL, 0, NULL, 0, NULL, 0, NULL, 1, 3, dir, &n_vertices, &n_indices);
    }
    SehleVertexBuffer *vbuf = sehle_vertex_buffer_new(engine, NULL, SEHLE_BUFFER_STATIC);
    sehle_vertex_buffer_setup_attrs(vbuf, n_vertices, SEHLE_ATTRIBUTE_VERTEX, 3, SEHLE_ATTRIBUTE_NORMAL, 3, SEHLE_ATTRIBUTE_TEXCOORD0, 2, SEHLE_ATTRIBUTE_COLOR, 4, -1);
    SehleIndexBuffer *ibuf = sehle_index_buffer_new(engine, NULL, SEHLE_BUFFER_STATIC);
    sehle_index_buffer_resize(ibuf, n_indices);
    float *vertices = sehle_vertex_buffer_map(vbuf, SEHLE_BUFFER_WRITE);
    uint32_t *indices = sehle_index_buffer_map(ibuf, SEHLE_BUFFER_WRITE);
    if (type == CUBE) {
        EleaVec3f p0 = {-1, -1, -1};
        EleaVec3f p1 = {1, 1, 1};
        elea_generate_box(vertices, 12 * 4, vertices + 3, 12 * 4, vertices + 6, 12 * 4, indices, &p0, &p1, dir);
    } else {
        elea_generate_sphere(vertices, 12 * 4, vertices + 3, 12 * 4, vertices + 6, 12 * 4, indices, 1, 3, dir, &n_vertices, &n_indices);
    }
    for (int i = 0; i < n_vertices; i++) {
        float *v = vertices + 12 * i;
        float x = v[0];
        float y = v[1];
        float z = v[2];
        v[8 + 0] = (z + 1) / 2;
        v[8 + 1] = (y + 1) / 2;
        v[8 + 2] = (x + 1) / 2;
        v[8 + 3]  = 1;
    }
    sehle_vertex_buffer_unmap(vbuf);
    sehle_index_buffer_unmap(ibuf);
    SehleVertexArray *va = sehle_vertex_array_new_from_buffers(engine, NULL, vbuf, ibuf);

    az_instance_init_by_type(&shape->mesh, SEHLE_TYPE_STATIC_MESH);
    sehle_static_mesh_setup(&shape->mesh, engine, 1);
    sehle_static_mesh_set_vertex_array(&shape->mesh, va);
    az_object_unref((AZObject *) va);
    az_object_unref((AZObject *) vbuf);
    az_object_unref((AZObject *) ibuf);
    shape->mesh.renderable_inst.bbox = EleaAABox3fInfinite;

    sehle_static_mesh_resize_materials(&shape->mesh, 1);
    sehle_static_mesh_set_material(&shape->mesh, 0, mat_impl, mat_inst);

    sehle_static_mesh_resize_fragments(&shape->mesh, 1);
    shape->mesh.frags[0].first = 0;
    shape->mesh.frags[0].n_indices = n_indices;
    shape->mesh.frags[0].mat_idx = 0;
}

static void
update_shape(HelloShape *shape, EleaVec3f pos, float angle)
{
    EleaMat3x4f m;
    elea_mat3x4f_set_translate(&m, &pos);
    elea_mat3x4f_rotate_right_axis_angle(&shape->mesh.r2w, &m, &EleaVec3fZ, angle);
}

/* Map a debug_slot (1..4) to the GBuffer texture index worth displaying. */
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

#define N_POINTS 100
typedef struct _HelloPoint HelloPoint;

static SehlePointLightImplementation point_impl;

struct _HelloPoint {
    SehlePointLightInstance point_inst;

    EleaVec3f pos;
    EleaVec3f speed;
    EleaVec3f acc;

    EleaAABox3f bbox;
};

static void
create_point(HelloPoint *point, SehleEngine *engine, EleaColor4f color, EleaVec3f pos)
{
    point->pos = pos;
    point->speed = EleaVec3f0;
    point->acc = EleaVec3f0;
    point->bbox = (EleaAABox3f) {-10, -10, 1.5f, 10, 10, 3};

    az_implementation_init_by_type((AZImplementation *) &point_impl, SEHLE_TYPE_POINT_LIGHT);
    az_instance_init((AZImplementation *) &point_impl, &point->point_inst);
    sehle_point_light_setup(&point->point_inst, engine, 0);
    point->point_inst.light_inst.ambient = EleaColor4fBlack;
    point->point_inst.light_inst.diffuse = color;
    sehle_point_light_set_point_attenuation (&point->point_inst, 0, 4.0f, 2);
    sehle_point_light_update_visuals(&point->point_inst);

    elea_mat3x4f_set_translate(&point->point_inst.light_inst.l2w, &point->pos);
    sehle_point_light_update_visuals(&point->point_inst);
}

static void
point_animate(HelloPoint *point, float dt)
{
    point->pos = elea_vec3f_mul_add(point->pos, point->speed, dt);
    elea_mat3x4f_set_translate(&point->point_inst.light_inst.l2w, &point->pos);
    sehle_point_light_update_visuals(&point->point_inst);

    point->speed = elea_vec3f_mul_add(point->speed, point->acc, dt);
    for (int i = 0; i < 3; i++) {
        if (point->pos.c[i] > point->bbox.max.c[i]) {
            point->acc.c[i] = -(point->pos.c[i] - point->bbox.max.c[i]);
        } else if (point->pos.c[i] < point->bbox.min.c[i]) {
            point->acc.c[i] = -(point->pos.c[i] - point->bbox.min.c[i]);
        } else {
            point->acc.c[i] = 0;
        }
        point->acc.c[i] -= point->speed.c[i] * fabs(point->speed.c[i]) / 10;
        float v = (float) (rand() / (RAND_MAX + 1.0));
        v = v - 0.5f;
        v *= 0.1f;
        point->acc.c[i] += v;
    }
}

typedef struct _HelloSpot HelloSpot;

struct _HelloSpot {
    SehleSpotLightImplementation spot_impl;
    SehleSpotLightInstance spot_inst;
    EleaVec3f pos;
    EleaVec3f tgt;

    SehleStaticMesh mesh;
    SehleMaterialControl mat;

    SehleRenderableList list;

    SehleRenderableImplementation *r_impl;
    SehleRenderableInstance *r_inst;
};

static void
create_spot(HelloSpot *spot, SehleEngine *engine, EleaColor4f color, EleaVec3f pos, EleaVec3f tgt)
{
    spot->pos = pos;
    spot->tgt = tgt;

    sehle_renderable_list_setup(&spot->list, engine, 1);
    spot->list.collection_inst.renderable_inst.layer_mask = 0xffffffff;
    spot->list.collection_inst.renderable_inst.bbox = EleaAABox3fInfinite;
    spot->r_impl = SEHLE_RENDERABLE_LIST_RENDERABLE_IMPLEMENTATION;
    spot->r_inst = &spot->list.collection_inst.renderable_inst;

    az_implementation_init_by_type((AZImplementation *) &spot->spot_impl, SEHLE_TYPE_SPOT_LIGHT);
    az_instance_init((AZImplementation *) &spot->spot_impl, &spot->spot_inst);
    sehle_spot_light_setup(&spot->spot_inst, engine, 0);
    spot->spot_inst.light_inst.ambient = EleaColor4fBlack;
    spot->spot_inst.light_inst.diffuse = EleaColor4fGreen;
    sehle_spot_light_set_point_attenuation (&spot->spot_inst, 2, 20.0f, 1);
    sehle_spot_light_set_spot_attenuation (&spot->spot_inst, 10.0f * M_PI / 180, 25.0f * M_PI / 180, 1);
    /* Spot light has complex geometry, in forward pass it is needed for bbox */
    sehle_spot_light_update_geometry(&spot->spot_inst);
    sehle_renderable_list_add_child(&spot->list, &spot->spot_impl.light_impl.renderable_impl, &spot->spot_inst.light_inst.renderable_inst);

    az_instance_init_by_type(&spot->mesh, SEHLE_TYPE_STATIC_MESH);
    /* Bind static mesh to engine and set render layers */
    sehle_static_mesh_setup(&spot->mesh, engine, LAYER_DEBUG);
    /* Set up static mesh geometry and bounding box */
    sehle_static_mesh_set_vertex_array(&spot->mesh, spot->spot_inst.light_inst.va);
    spot->mesh.renderable_inst.bbox = EleaAABox3fInfinite;

    sehle_material_control_init(&spot->mat, engine);
    sehle_material_control_set_has_colors(&spot->mat, 0);
    spot->mat.material_inst.state_flags &= ~SEHLE_FILL;
    spot->mat.ambient = color;
    spot->mat.color = color;

    /* Add material slot to static mesh and set material */
    sehle_static_mesh_resize_materials(&spot->mesh, 1);
    sehle_static_mesh_set_material(&spot->mesh, 0, SEHLE_MATERIAL_CONTROL_MATERIAL_IMPLEMENTATION, &spot->mat.material_inst);
    sehle_static_mesh_resize_fragments(&spot->mesh, 1);
    spot->mesh.frags[0].first = 0;
    spot->mesh.frags[0].n_indices = spot->mesh.va->ibuf->buffer.n_elements;
    spot->mesh.frags[0].mat_idx = 0;

    sehle_renderable_list_add_child(&spot->list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &spot->mesh.renderable_inst);

    elea_mat3x4f_set_look_at(&spot->spot_inst.light_inst.l2w, &pos, &tgt, &EleaVec3fZ);
    spot->mesh.r2w = spot->spot_inst.light_inst.l2w;
    sehle_spot_light_update_visuals(&spot->spot_inst);
}

static void
spot_animate(HelloSpot *spot, double time)
{
    EleaMat3x4f base;
    elea_mat3x4f_set_look_at(&base, &spot->pos, &spot->tgt, &EleaVec3fZ);

    float radius = 0.25f;
    float x = radius * cosf((float) time);
    float y = radius * sinf((float) time);
    EleaVec3f tgt_base = {x, y, -1};
    EleaVec3f tgt_w;
    elea_mat3x4f_transform_point(&tgt_w, &base, &tgt_base);

    elea_mat3x4f_set_look_at(&spot->spot_inst.light_inst.l2w, &spot->pos, &tgt_w, &EleaVec3fZ);
    spot->mesh.r2w = spot->spot_inst.light_inst.l2w;
    sehle_spot_light_update_visuals(&spot->spot_inst);
}

/*
 * A helper function to create 10x10m ground platform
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
     * Fragments are simply parts of mesh with different slice of index buffer and material
     * LOD is automatically set up to draw everything by default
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
setup_sdl()
{
    /* Initialize SDL */
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) < 0) {
        fprintf(stderr, "Cannot initialize SDL\n");
        exit(1);
    }
    atexit(SDL_Quit);
#ifndef SEHLE_VULKAN
    if (!SDL_GL_LoadLibrary(NULL)) {
        fprintf(stderr, "SDL_GL_LoadLibrary:%s\n", SDL_GetError());
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);

    // Request an OpenGL 4.5 context (should be core)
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
    window = SDL_CreateWindow("Sehle Tutorial 4", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, width, height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_OPENGL);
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
#else
    if (SDL_Vulkan_LoadLibrary(NULL) != 0) {
        fprintf(stderr, "SDL_Vulkan_LoadLibrary:%s\n", SDL_GetError());
        exit(1);
    }
    window = SDL_CreateWindow("Sehle Tutorial 4", SDL_WINDOWPOS_UNDEFINED,
        SDL_WINDOWPOS_UNDEFINED, width, height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);
    if (!window) {
        fprintf(stderr, "SDL_CreateWindow:%s\n", SDL_GetError());
        exit(1);
    }
#endif
}

int
main(int argc, const char **argv)
{
    az_init();
    setup_sdl();

    /* 
     * Create sehle engine and ensure it is running
     */
    SehleEngine *engine = sehle_engine_new();
#ifdef SEHLE_VULKAN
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
#else
    sehle_engine_ensure_started(engine);
    if (!engine->running) {
        fprintf (stderr, "main:Cannot start sehle engine (invalid/missing OpenGL context?)");
        exit(1);
    }
#endif

    /*
     * Create a render target for drawing into viewport (GL only; Vulkan
     * presents the offscreen fbuf directly via the swapchain).
     */
#ifndef SEHLE_VULKAN
    SehleRenderTarget *tgt_viewport = sehle_render_target_new_viewport(engine, width, height);
#endif

    /*
     * Deferred target
     */
	SehleRenderTargetDeferred *tgt_gbuf = sehle_render_target_deferred_new (engine, (const uint8_t *) "scene-gbuffer", width, height);
    /*
     * Framebuffer target
     */
    SehleRenderTargetTexture *tgt_fbuf = sehle_render_target_texture_new (engine, (const uint8_t *) "scene-framebuffer", width, height, SEHLE_TEXTURE_RGBA, SEHLE_TEXTURE_F16, 1, 1);
	SEHLE_CHECK_ERRORS (0);
	/* Share single depth texture between framebuffer and gbuffer */
	sehle_render_target_texture_set_depth (tgt_fbuf, 1, tgt_gbuf->tex[SEHLE_RENDER_TARGET_TEXTURE_DEPTH]);

    /*
     * Create render context
     * It manages automatically:
     *  - low level engine state (drawing flags, render target, viewport, program)
     *  - high-level state for material system
     * It s not needef if neither renderables, material system nor renderers are used
     */
    SehleRenderContext ctx;
    sehle_render_context_setup(&ctx, engine);
    ctx.global_ambient = EleaColor4fBlack;// elea_color4f_from_rgba(0.1f, 0.1f, 0.1f, 1);
    //sehle_render_context_set_target (&ctx, tgt_viewport);
    //sehle_render_context_set_viewport (&ctx, 0, 0, width, height);
    
    /*
     * As we create more than one renderable we want to put these into renderable collection so
     * we do not have to call display separately for each item
     * The collection also handles bbox and layewr based culling
     */
    SehleRenderableList list;
    sehle_renderable_list_setup(&list, engine, 1);

    SehlematerialDNS shape_mat;
    az_instance_init_by_type(&shape_mat, SEHLE_TYPE_MATERIAL_DNS);
    sehle_material_dns_set_has_colors(&shape_mat, 0);
    sehle_material_dns_set_transparent(&shape_mat, 0, 0);

#define N_SHAPES 25
    HelloShape shapes[N_SHAPES];
    for (int i = 0; i < N_SHAPES; i++) {
        float x = (float) ((double) rand() / RAND_MAX);
        float y = (float) ((double) rand() / RAND_MAX);
        unsigned int s = (rand() > (RAND_MAX / 2)) ? CUBE : SPHERE;
        create_shape(&shapes[i], engine, s, 1,
            SEHLE_MATERIAL_DNS_MATERIAL_IMPLEMENTATION, &shape_mat.material_inst);
        update_shape(&shapes[i], (EleaVec3f) {18 * x - 9, 18 * y - 9, 0}, 0);
        sehle_renderable_list_add_child(&list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &shapes[i].mesh.renderable_inst);
    }

    /* Create plafrom with helper function */
    SehleStaticMesh platform;
    SehlematerialDNS *platform_mat = NULL;
    create_platform(&platform, engine, &platform_mat);
    sehle_renderable_list_add_child(&list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &platform.renderable_inst);

    /*
     * Now we are ready to create some lights
     *
     * Light are themselves renderables that can both:
     * - render themselves to framebuffer in deferred lighting pass
     * - give lighting information to materials in forward and transparent passes (we are using this)
     */

    HelloPoint point[N_POINTS];
    for (int i = 0; i < N_POINTS; i++) {
        float x = (float) ((double) rand() / RAND_MAX);
        float y = (float) ((double) rand() / RAND_MAX);
        float h = (float) (rand() / (RAND_MAX + 1.0));
        EleaColor4f color;
        elea_color4fp_set_hsv(&color, h, 1.0f, 1.0f, 1.0f);
        create_point(&point[i], engine, color, (EleaVec3f) {x * 20 - 10, y * 20 - 10, 2});
        sehle_renderable_list_add_child(&list, &point_impl.light_impl.renderable_impl, &point[i].point_inst.light_inst.renderable_inst);
    }

    /*
     * Once all renderables have been added to the collection we let the collection to
     * update mask and bbox
     */
    sehle_renderable_list_update_visuals(&list);

    /*
     * Set up view and projection matrices
     */
    EleaVec3f viewpoint = {0, 16, 16};
    EleaVec3f target = {0, 3, 0};
    EleaMat3x4f v2w;
    elea_mat3x4f_set_look_at(&v2w, &viewpoint, &target, &EleaVec3fZ);
    EleaMat4x4f proj;
    elea_mat4x4f_set_frustum_fov(&proj, 1.0f, (float) width / height, 1.0f, 100.0f);
    /* Update view parameters in render context  */
    sehle_render_context_set_view (&ctx, &v2w, &proj);

    /* Get program for direct texture transfer (GL only; Vulkan presents the
     * fbuf via the post-process pass-through swapchain shader). */
#ifndef SEHLE_VULKAN
    SehleProgram *prog_overlay = sehle_program_overlay_get_reference (engine, SEHLE_PROGRAM_OVERLAY_HAS_TEXTURE, 0);
#endif

    /*
     * Bind render context - i.e. ensure that the engine state matches that of context
     */
    sehle_render_context_bind(&ctx);

    double start = arikkei_get_time();
    double time, x, y;
    unsigned int alive = 1;
    unsigned int n_frames = 0;
    unsigned int max_frames = 0;
    {
        const char *tf = getenv("SEHLE_TEST_FRAMES");
        if (tf) max_frames = (unsigned int) atoi(tf);
    }
    while (alive) {
        if (max_frames && n_frames >= max_frames) { alive = 0; break; }
        n_frames += 1;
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
                } else if (evt.key.keysym.sym == SDLK_1) {
                    debug_slot = (debug_slot == 1) ? 0 : 1;
                } else if (evt.key.keysym.sym == SDLK_2) {
                    debug_slot = (debug_slot == 2) ? 0 : 2;
                } else if (evt.key.keysym.sym == SDLK_3) {
                    debug_slot = (debug_slot == 3) ? 0 : 3;
                } else if (evt.key.keysym.sym == SDLK_4) {
                    debug_slot = (debug_slot == 4) ? 0 : 4;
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
#ifndef SEHLE_VULKAN
                        /*
                         * Resize render target
                         * This is only needed for proper framebuffers (not window taget) but we keep it here
                         */
                        sehle_render_target_resize(tgt_viewport, width, height);
#else
                        sehle_engine_update_surface(engine, surface);
#endif
                        /*
                         * Resize render context
                         */
                        sehle_render_context_set_viewport(&ctx, 0, 0, width, height);
                        break;
                }
                break;
            case SDL_QUIT:
                alive = 0;
                break;
            default:
                time = arikkei_get_time() - start;
                /* Rotate the cube */
                //update_shape(&shape, (EleaVec3f) {0, 0, 0}, fmod(time / 10, 2 * M_PI));
                for (int i = 0; i < N_POINTS; i++) {
                    point_animate(&point[i],  0.01f);
                }
                break;
        }

        sehle_render_context_reset (&ctx);
        sehle_render_context_set_view (&ctx, &v2w, &proj);

        /*
         * Render opaque geometry into GBuffer
         */
        sehle_render_context_set_target (&ctx, (SehleRenderTarget *) tgt_gbuf);
        sehle_render_context_set_viewport (&ctx, 0, 0, width, height);
        /* Clear everything */
        sehle_render_context_begin_frame (&ctx, 1, 1, &EleaColor4fBlack);
        /* Opaque layer objects to GBuffer */
        sehle_render_context_display_frame (&ctx, SEHLE_RENDERABLE_LIST_RENDERABLE_IMPLEMENTATION, &list.collection_inst.renderable_inst,
            1, SEHLE_STAGE_SOLID);
        sehle_render_context_render_gbuffer (&ctx);
        sehle_render_context_finish_frame (&ctx);

        /*
         * Set target to framebuffer
         */
	    sehle_render_context_set_target (&ctx, (SehleRenderTarget *) tgt_fbuf);
        sehle_render_context_set_viewport (&ctx, 0, 0, width, height);
        sehle_render_context_bind(&ctx);
        /* Clear colors, keep depth */
        EleaColor4f bg = elea_color4f_div(EleaColor4fBlack, 4);
        sehle_render_context_begin_frame (&ctx, 0, 1, &bg);

        sehle_render_context_bind_gbuf_textures (&ctx, tgt_gbuf->tex[SEHLE_RENDER_TARGET_TEXTURE_DEPTH],
            tgt_gbuf->tex[SEHLE_RENDER_TARGET_TEXTURE_NORMAL],
            tgt_gbuf->tex[SEHLE_RENDER_TARGET_TEXTURE_ALBEDO_AMBIENT],
            tgt_gbuf->tex[SEHLE_RENDER_TARGET_TEXTURE_SPECULAR_SHININESS], 0, 0, 1.0f, 1.0f);

        // Lightmaps
        // The problem is, that UINT8 buffers do not support subtractive blend
        // Thus we better render lightmap here so we do not have to create FP16 SSAO buffers
        sehle_render_context_display_frame (&ctx, SEHLE_RENDERABLE_LIST_RENDERABLE_IMPLEMENTATION, &list.collection_inst.renderable_inst,
            1, SEHLE_STAGE_LIGHTS);
        // Lighting for opaque geometry
        sehle_render_context_render_lights (&ctx);
        sehle_render_context_finish_frame (&ctx);

#ifdef SEHLE_VULKAN
        /* In debug mode present the selected GBuffer texture (the lighting pass
         * above already ran, leaving all GBuffer textures in a sampleable
         * layout: colors SHADER_READ_ONLY, depth DEPTH_STENCIL_READ_ONLY). */
        if (debug_slot) {
            sehle_engine_present_texture (engine, (SehleTexture *) tgt_gbuf->tex[debug_texture_index(debug_slot)]);
        } else {
            sehle_engine_present_render_target (engine, (SehleRenderTarget *) tgt_fbuf);
        }
#else
        SehleTexture2D *present_tex = debug_slot ? tgt_gbuf->tex[debug_texture_index(debug_slot)] : tgt_fbuf->texcolor;
        sehle_render_context_set_target (&ctx, tgt_viewport);
        sehle_render_context_set_viewport (&ctx, 0, 0, width, height);
        sehle_render_context_set_program (&ctx, prog_overlay);
        ctx.render_state.flags = SEHLE_RENDER_STATE_DEFAULT;
        sehle_render_flags_clear (&ctx.render_state.flags, SEHLE_DEPTH_TEST | SEHLE_DEPTH_WRITE);
        sehle_render_flags_clear (&ctx.render_state.flags, SEHLE_BLEND);
        sehle_render_context_set_texture_to_channel (&ctx, (SehleTexture *) present_tex, 0);
        sehle_render_context_bind (&ctx);
        sehle_program_setUniform1i (prog_overlay, SEHLE_PROGRAM_OVERLAY_TEXTURE, 0);

        sehle_render_context_draw_overlay_rect_2d (&ctx, 0, 0, width, height, 0, 0, 1, 1);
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
    sehle_material_dns_delete(platform_mat);
    for (int i = 0; i < N_SHAPES; i++) {
        az_instance_finalize_by_type(&shapes[i].mesh, SEHLE_TYPE_STATIC_MESH);
    }
    az_instance_finalize_by_type(&shape_mat, SEHLE_TYPE_MATERIAL_DNS);
    for (int i = 0; i < N_POINTS; i++) {
        sehle_light_release(&point[i].point_inst.light_inst);
    }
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
