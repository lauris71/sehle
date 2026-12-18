# Simple lighting

![Screenshot](./Sehle_tutorial_2.png)

In this tutorial we learn how to:

- Set up RenderableList
- Create simple forward-lit material
- Create different light types

We start from the last tutorial and add, remove and modify the content as needed.

In the previous lesson we simply used render layer 1. But anticipating the future, let's
give it a descriptive name now (we still do not use more than one layer in this tutorial).

    #define LAYER_SCENE 1

As the main method is growing pretty long, let's move the geometry creation into separate
methods.

First we want to create a 20mx20m flat platform under our scene.

    static void
    create_platform(SehleStaticMesh *mesh, SehleEngine *engine, SehlematerialDNS **mat_out)
    {

Create a static mesh object.

        az_instance_init_by_type(mesh, SEHLE_TYPE_STATIC_MESH);
        sehle_static_mesh_setup(mesh, engine, LAYER_SCENE);

Instead of building a VertexArray ourselves, we can use some pre-built ones provided by the engine. For the
platform we can use a 1mx1m flat grid.

        SehleVertexArray *va = sehle_engine_get_standard_geometry(engine, SEHLE_GEOMETRY_GRID_8x8);
        sehle_static_mesh_set_vertex_array(mesh, va);
        az_object_unref((AZObject *) va);

SehleMaterialControl reacts only to directional lights. For more interesting lighting we use the more
advanced MaterialDNS (Diffuse-Normal-Specular). It is a reference-counted object, so we return it
through the `mat_out` parameter so the caller can release it later.

        SehlematerialDNS *mat = sehle_material_dns_new(engine);
        sehle_material_dns_set_has_colors(mat, 0);
        sehle_material_dns_set_transparent(mat, 0, 0);
        *mat_out = mat;

Set up the StaticMesh like in the previous tutorial.

        sehle_static_mesh_resize_materials(mesh, 1);
        sehle_static_mesh_set_material(mesh, 0, SEHLE_MATERIAL_DNS_MATERIAL_IMPLEMENTATION, &mat->material_inst);

        sehle_static_mesh_resize_fragments(mesh, 1);
        mesh->frags[0].first = 0;
        mesh->frags[0].n_indices = va->ibuf->buffer.n_elements;
        mesh->frags[0].mat_idx = 0;

And set the StaticMesh local coordinate system and bounding box (we have to scale to cover the needed area).

        EleaMat3x4f m;
        elea_mat3x4f_set_scale_xyz(&m, 20, 20, 20);
        elea_mat3x4f_translate_left_xyz(&mesh->r2w, &m, -10, -10, 0);

        elea_aabox3f_set_values(&mesh->renderable_inst.bbox, -10, -10, 0, 10, 10, 0);
    }

We also add a similar method to create a cube. This one also takes the cube centre as an argument.

    static void
    create_cube(SehleStaticMesh *mesh, SehleEngine *engine, EleaVec3f pos, SehlematerialDNS **mat_out)

Everything is exactly the same as in the previous method, except we are using unit cube geometry. There are two
versions of the unit cube geometry - one with faces looking outside (the one we are using here) and another facing inside.

        SehleVertexArray *va = sehle_engine_get_standard_geometry(engine, SEHLE_GEOMETRY_UNIT_CUBE_OUTSIDE);
        sehle_static_mesh_set_vertex_array(mesh, va);
        az_object_unref((AZObject *) va);

The material is the same as the platform.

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

And set up the local coordinate system and the bounding box:

        elea_mat3x4f_set_translate(&mesh->r2w, &pos);
        elea_aabox3f_set_values(&mesh->renderable_inst.bbox, pos.x - 2, pos.y - 2, pos.z - 2, pos.x + 2, pos.y + 2, pos.z + 2);
    }

In the main method, everything is the same up to and including the creation and set up of the render context —
but with the Vulkan-specific window, surface and offscreen render target from the previous lesson:

    /* Initialize SDL */
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) < 0) {
        fprintf(stderr, "Cannot initialize SDL\n");
        exit(1);
    }
    atexit(SDL_Quit);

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

    SehleEngine *engine = sehle_engine_new();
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

    SehleRenderTarget *tgt = (SehleRenderTarget *) sehle_render_target_texture_new(engine, width, height,
        SEHLE_TEXTURE_RGBA, SEHLE_TEXTURE_U8, 1, 0);

    SehleRenderContext ctx;
    sehle_render_context_setup(&ctx, engine);
    sehle_render_context_set_target (&ctx, tgt);
    sehle_render_context_set_viewport (&ctx, 0, 0, width, height);

In this tutorial we create more than one renderable. To avoid calling the *display* and *render* methods
individually for each one, we can instead put the renderables into a collection.

SehleRenderableCollection is itself an interface type, but like with renderables and materials, there is a convenient
block type SehleRenderableList that implements a collection. It also handles bbox and layer based culling.

A renderable collection does not perform any memory management, it is strictly for grouping rendering calls. Thus the
user has to ensure that all renderables remain valid during the collection lifetime.

    SehleRenderableList list;
    sehle_renderable_list_setup(&list, engine, LAYER_SCENE);

Now create a platform using our helper function. Because MaterialDNS is a reference-counted object, we keep a
pointer to it to release it at the end.

    SehleStaticMesh platform;
    SehlematerialDNS *platform_mat = NULL;
    create_platform(&platform, engine, &platform_mat);

And add it to the list.

    sehle_renderable_list_add_child(&list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &platform.renderable_inst);

Do the same with a cube.

    SehleStaticMesh mesh;
    SehlematerialDNS *cube_mat = NULL;
    create_cube(&mesh, engine, (EleaVec3f) {0, 0, 2}, &cube_mat);
    sehle_renderable_list_add_child(&list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &mesh.renderable_inst);

Now it is time to create some lights.

Lights are renderables that can both:

- render themselves to the framebuffer in the deferred lighting pass
- give lighting information to materials in the forward and transparent passes (we are using this feature here)

They are interfaces, and unlike the previous ones, there are no wrapper objects. This is because a light
implementation can provide shadow maps and this has to remain implementable by user code. But in this
tutorial we can ignore shadows.

First a directional light. Create and initialize both implementation and instance.

    SehleDirectionalLightImplementation dirl_impl;
    SehleDirectionalLightInstance dirl_inst;
    az_implementation_init_by_type((AZImplementation *) &dirl_impl, SEHLE_TYPE_DIRECTIONAL_LIGHT);
    az_instance_init((AZImplementation *) &dirl_impl, &dirl_inst);

Set up the instance.

    sehle_directional_light_setup(&dirl_inst, engine, 0, 0);

Set the diffuse color (no need for other lighting types here).

    dirl_inst.light_inst.diffuse = EleaColor4fBlue;

Set up the light direction (negative z of the local coordinate system) and add the light to the collection.
A directional light always has an infinite bbox, so there is no need to set the bbox here.

    EleaVec3f light_pos = {-100, 100, 100};
    elea_mat3x4f_set_look_at(&dirl_inst.light_inst.l2w, &light_pos, &EleaVec3f0, &EleaVec3fZ);
    sehle_renderable_list_add_child(&list, &dirl_impl.light_impl.renderable_impl, &dirl_inst.light_inst.renderable_inst);

Now a point light.

    EleaVec3f point_pos = {5, -5, 2};
    SehlePointLightImplementation point_impl;
    SehlePointLightInstance point_inst;
    az_implementation_init_by_type((AZImplementation *) &point_impl, SEHLE_TYPE_POINT_LIGHT);
    az_instance_init((AZImplementation *) &point_impl, &point_inst);
    sehle_point_light_setup(&point_inst, engine, 0);

Here we want both ambient and diffuse lighting. Ambient light lits up even the parts that are not directly
facing the light, as long as these are in the light's influence area.

    point_inst.light_inst.ambient = elea_color4f_div(EleaColor4fRed, 3);
    point_inst.light_inst.diffuse = EleaColor4fRed;

Set up the lighting parameters.

Point attenuation describes how the lighting intensity changes by distance:

- min_distance is the length of the unlit zone immediately next to the light
- radius is the maximum distance where the light reaches
- falloff describes how fast the light decays by distance

The min_distance is not very useful for point lights, but is needed for spotlights that share the
attenuation parameters.

    sehle_point_light_set_point_attenuation (&point_inst, 2.0f, 10.0f, 2);

Set the local coordinate system (only position is used).

    elea_mat3x4f_set_translate(&point_inst.light_inst.l2w, &point_pos);

Like all renderables, lights have bounding boxes. These have to be recalculated whenever the local coordinate system
or attenuation parameters change (the exception is the directional light that always has an infinite bounding box).

    sehle_point_light_update_visuals(&point_inst);
    sehle_renderable_list_add_child(&list, &point_impl.light_impl.renderable_impl, &point_inst.light_inst.renderable_inst);

And now a spot light.

    EleaVec3f spot_pos = {-2, 2, 4};
    SehleSpotLightImplementation spot_impl;
    SehleSpotLightInstance spot_inst;
    az_implementation_init_by_type((AZImplementation *) &spot_impl, SEHLE_TYPE_SPOT_LIGHT);
    az_instance_init((AZImplementation *) &spot_impl, &spot_inst);
    sehle_spot_light_setup(&spot_inst, engine, 0);
    spot_inst.light_inst.ambient = elea_color4f_div(EleaColor4fGreen, 3);
    spot_inst.light_inst.diffuse = EleaColor4fGreen;

While a point light's intensity depends only on the distance from the light, a spotlight's
intensity also depends on the angle from the light centre line.

Spot attenuation describes how the lighting intensity changes by angle:

- inner angle is the maximum angle (from the centre line, in radians) where the light still has full intensity
- outer_angle is the maximum angle where the light reaches
- falloff describes how fast the light decays by angle from inner to outer

A spotlight also has pointlight attenuation parameters to describe the distance-based intensity falloff.

    sehle_spot_light_set_point_attenuation (&spot_inst, 0, 20.0f, 1);
    sehle_spot_light_set_spot_attenuation (&spot_inst, 0.6f, 0.75f, 1);

A spot light has a complex light cone that has to be rebuilt whenever either the spot or point
attenuation parameters change. It is not needed for forward lighting, but we include it here
for completeness.

    sehle_spot_light_update_geometry(&spot_inst);

Set up the local coordinate system. For a spotlight, the local negative z determines the light direction.

    elea_mat3x4f_set_look_at(&spot_inst.light_inst.l2w, &spot_pos, &EleaVec3f0, &EleaVec3fZ);
    sehle_spot_light_update_visuals(&spot_inst);
    sehle_renderable_list_add_child(&list, &spot_impl.light_impl.renderable_impl, &spot_inst.light_inst.renderable_inst);

Once all renderables have been added to the collection, we let the collection update its mask and
bbox to cover all the content.

    sehle_renderable_list_update_visuals(&list);

Set up the view and projection matrices.

    EleaVec3f viewpoint = {10, 20, 20};
    EleaMat3x4f v2w;
    elea_mat3x4f_set_look_at(&v2w, &viewpoint, &EleaVec3f0, &EleaVec3fZ);
    EleaMat4x4f proj;
    elea_mat4x4f_set_frustum_fov(&proj, 0.01f, (float) width / height, 0.01f, 100.0f);
    sehle_render_context_set_view (&ctx, &v2w, &proj);

And bind the context before rendering:

    sehle_render_context_bind(&ctx);

    double start = arikkei_get_time();
    double time;
    unsigned int alive = 1;
    while (alive) {
        SDL_Event evt;
        SDL_PollEvent(&evt);
        switch (evt.type) {
            case SDL_KEYDOWN:
                if (evt.key.keysym.sym == SDLK_ESCAPE) alive = 0;
                break;
            case SDL_WINDOWEVENT:
                if (evt.window.event == SDL_WINDOWEVENT_RESIZED) {
                    width = evt.window.data1;
                    height = evt.window.data2;
                    SDL_SetWindowSize(window, width, height);
                    sehle_render_target_resize(tgt, width, height);
                    sehle_render_context_set_viewport(&ctx, 0, 0, width, height);
                    sehle_engine_update_surface(engine, surface);
                }
                break;
            case SDL_QUIT:
                alive = 0;
                break;
            default:
                time = arikkei_get_time() - start;

Rotate the cube:

                elea_mat3x4f_set_rotation_axis_angle(&mesh.r2w, &EleaVec3fZ, fmod(time / 10, 2 * M_PI));

Rotate the directional light and change its intensity:

                light_pos.x = 100 * cos(time);
                light_pos.y = 100 * sin(time);
                elea_mat3x4f_set_look_at(&dirl_inst.light_inst.l2w, &light_pos, &EleaVec3f0, &EleaVec3fZ);
                dirl_inst.light_inst.diffuse = elea_color4f_mul(EleaColor4fBlue, (1 + sin(time / 2)) / 2);

Rotate the position of the point light around the centre:

                point_pos.x = -5 * cos(-time);
                point_pos.y = -5 * sin(-time);
                elea_mat3x4f_set_translate(&point_inst.light_inst.l2w, &point_pos);

Rotate the direction of the spot light:

                EleaVec3f spot_dst;
                spot_dst.x = spot_pos.x + 2 * cos(time);
                spot_dst.y = spot_pos.y + 2 * sin(time);
                spot_dst.z = 0;
                elea_mat3x4f_set_look_at(&spot_inst.light_inst.l2w, &spot_pos, &spot_dst, &EleaVec3fZ);
                break;
        }

Now come the actual rendering calls. Re-bind the context, clear the frame, display the collection and render
the forward stage:

        sehle_render_context_bind(&ctx);
        sehle_render_context_begin_frame (&ctx, 1, 1, &EleaColor4fBlack);
        sehle_render_context_display_frame(&ctx, SEHLE_RENDERABLE_LIST_RENDERABLE_IMPLEMENTATION, &list.collection_inst.renderable_inst, LAYER_SCENE, SEHLE_STAGE_FORWARD);
        sehle_render_context_render (&ctx, SEHLE_STAGE_FORWARD, SEHLE_RENDER_FORWARD, 1, 0);
        sehle_render_context_finish_frame(&ctx);

Note that the lights are passed to the collection just like any other renderable. In the forward stage they do not
draw geometry - they only register their lighting parameters with the render context, which forwards them to the
DNS material's shader when rendering the platform and the cube.

Present the rendered offscreen target to the swap chain:

        sehle_engine_present_render_target(engine, tgt);
    }

When we finish rendering, we first drain the queue and then release everything we created, so their Vulkan
resources are freed before the device is destroyed:

    sehle_engine_wait_idle(engine);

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

    az_object_unref((AZObject *) tgt);
    sehle_engine_delete(engine);

And shut down SDL:

    SDL_DestroyWindow(window);
    SDL_Quit();