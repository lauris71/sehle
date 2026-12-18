# Rotating colored cube

![Screenshot](./Sehle_tutorial_1.png)

In this tutorial we learn how to:

- Set up Sehle engine and RenderContext
- Create simple geometry
- Create material
- Display and render

But first we have to include a handful of headers from [arikkei](https://github.com/lauris71/arikkei) and [elea](https://github.com/lauris71/elea) as well as from sehle itself. You can, of course, skip these for now and add one-by-one as needed.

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
    #include <sehle/material-control.h>
    #include <sehle/render-context.h>
    #include <sehle/render-target-texture.h>
    #include <sehle/render-target.h>
    #include <sehle/static-mesh.h>
    #include <sehle/texture.h>
    #include <sehle/vertex-array.h>
    #include <sehle/vertex-buffer.h>

We also need to create the window and provide the rendering surface. In this tutorial we use the SDL2 library, but any other method should work as well.

    #include <SDL2/SDL.h>
    #include <SDL2/SDL_vulkan.h>

SDL2 needs a certain amount of initialization code itself.

But first we create variables to store the window size. We need them later to manage window resize events.

    static int width = 800;
    static int height = 600;

Now SDL initialization. With the Vulkan backend we load the Vulkan library via SDL's Vulkan support function.

    /* Initialize SDL */
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) < 0) {
        fprintf(stderr, "Cannot initialize SDL\n");
        exit(1);
    }
    atexit(SDL_Quit);

    if (SDL_Vulkan_LoadLibrary(NULL) != 0) {
        fprintf(stderr, "SDL_Vulkan_LoadLibrary:%s\n", SDL_GetError());
        exit(1);
    }

    SDL_Window *window = SDL_CreateWindow("Sehle Tutorial 1", SDL_WINDOWPOS_UNDEFINED,
        SDL_WINDOWPOS_UNDEFINED, width, height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);
    if (!window) {
        fprintf(stderr, "SDL_CreateWindow:%s\n", SDL_GetError());
    }

Now hopefully the base system is set up and we can progress to the actual sehle rendering system.

The first thing is always to create an instance of `SehleEngine`. This is an opaque object that supervises
the whole rendering system. It provides:

- Vulkan instance and device creation
- resource allocation and sharing
- render state bookkeeping

Creating the engine initializes the Vulkan backend and makes the device accessible to sehle resource objects.
Although most objects can be created while the engine is not running, the actual graphics data will
not be built before it is started.

    SehleEngine *engine = sehle_engine_new();
    if (!engine->vk) {
        fprintf(stderr, "Vulkan backend unavailable\n");
        exit(1);
    }

Because sehle leaves surface creation to the host windowing system, we have to create a Vulkan surface for the
SDL window and hand it to the engine:

    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (!SDL_Vulkan_CreateSurface(window, sehle_engine_get_vk_instance(engine), &surface)) {
        fprintf(stderr, "SDL_Vulkan_CreateSurface:%s\n", SDL_GetError());
        exit(1);
    }
    if (!sehle_engine_setup_surface(engine, surface)) {
        fprintf(stderr, "sehle_engine_setup_surface failed\n");
        exit(1);
    }

The Vulkan backend has no "viewport" render target — there is no default framebuffer in Vulkan. So we render into an
offscreen color+depth render target and present it via the swap chain instead.

    SehleRenderTarget *tgt = (SehleRenderTarget *) sehle_render_target_texture_new(engine, width, height,
        SEHLE_TEXTURE_RGBA, SEHLE_TEXTURE_U8, 1, 0);

RenderTarget is a resource — a heavyweight reference-counted object. Other resource types are textures, vertex
buffers and shader programs. We create the target the same size as the previously created SDL window. Whenever the
window size changes, the target has to be resized manually (later we use the appropriate SDL event for that).

Now when the render target is set up we create the render context.

Render context holds the data related to one rendering task, both low and high-level:

- engine state
- viewport rectangle
- active render target
- active shader program
- render lists
- camera matrices
- data for high-level materials

If renderables, the material system and renderers are not used, it is not needed.

    SehleRenderContext ctx;
    sehle_render_context_setup(&ctx, engine);
    sehle_render_context_set_target (&ctx, tgt);
    sehle_render_context_set_viewport (&ctx, 0, 0, width, height);

Render context is a plain block type object and thus has to be managed externally. Here we simply allocate it on
the stack in the main method as we do all rendering here.

Now it is time to create some geometry. First we create vertex and index buffers and map these to CPU memory.

Vertex and index buffers are another example of a resource class. The engine caches resources by name — i.e. if
a resource of the same class with the same name is already created it will be re-used.

Vertex buffer contains an array of (tuples of) floats. For our purpose we need 9 floats per tuple (vertex):

- Coordinate: 3 floats
- TexCoord: 2 floats
- Color: 4 floats

Index buffer contains an array of 32-bit integers.

We need 24 vertices (4 per side) and 36 indices (6 per side). For smooth objects the vertices can be shared
between neighbouring faces, but not for a sharp-edged cube.

    SehleVertexBuffer *vbuf = sehle_vertex_buffer_new(engine, "HelloCube", SEHLE_BUFFER_STATIC);
    sehle_vertex_buffer_setup_attrs(vbuf, 24, SEHLE_ATTRIBUTE_VERTEX, 3, SEHLE_ATTRIBUTE_TEXCOORD0, 2, SEHLE_ATTRIBUTE_COLOR, 4, -1);
    SehleIndexBuffer *ibuf = sehle_index_buffer_new(engine, "HelloCube", SEHLE_BUFFER_STATIC);
    sehle_index_buffer_resize(ibuf, 36);
    float *vertices = sehle_vertex_buffer_map(vbuf, SEHLE_BUFFER_WRITE);
    uint32_t *indices = sehle_index_buffer_map(ibuf, SEHLE_BUFFER_WRITE);

Fortunately Elea has a method to generate both cube vertices (coordinates and normals) and indices. We
have to specify the cube size (lower and upper bounds), vertex layout and whether the normals should
face outwards or inwards.

    EleaVec3f p0 = {-1, -1, -1};
    EleaVec3f p1 = {1, 1, 1};
    elea_generate_box(vertices, 9 * 4, NULL, 0, vertices + 3, 9 * 4, indices, &p0, &p1, 1);

Our vertex buffer does not contain normals so we specify NULL as the normals array location.

The cube generator did not assign colors so we have to do that manually. We just set the color channels to
(normalized) coordinate values for each vertex.

    for (int i = 0; i < 24; i++) {
        float *v = vertices + 9 * i;
        v[5 + 0] = (v[2] + 1) / 2;
        v[5 + 1] = (v[1] + 1) / 2;
        v[5 + 2] = (v[0] + 1) / 2;
        v[5 + 3] = 1;
    }

At last we unmap buffers, i.e. tell the engine that the data can be moved to video memory.

    sehle_vertex_buffer_unmap(vbuf);
    sehle_index_buffer_unmap(ibuf);

And attach the vertex and index buffers to a `SehleVertexArray`. The latter is simply a container of one or
more vertex buffers and one index buffer that simplifies (and speeds up) vertex binding for render calls.

    SehleVertexArray *va = sehle_vertex_array_new_from_buffers(engine, (const uint8_t *) "HelloCube", vbuf, ibuf);

To draw anything using the standard pipeline we need at least one `SehleRenderable` instance.

`SehleRenderable` is an interface, i.e. it has to be instantiated somewhere and its behaviour specified
by creating an implementation. Renderables have two methods in the implementation:

- `display` — submit the renderable to the display list
- `render` — draw the geometry (called from the display list)

For simple purposes we can use `SehleStaticMesh` — a block type that implements the renderable interface. It is
a plain block type and thus has to be initialized and destroyed by hand. For the purpose of the current tutorial
we just allocate it on the stack.

The renderable interface supports 32 distinct render layers — basically a user-defined mask that allows one
to switch renderable display on and off.

We also attach the created vertex array to the static mesh and specify its bounding box for fast visibility culling.

    SehleStaticMesh mesh;
    az_instance_init_by_type(&mesh, SEHLE_TYPE_STATIC_MESH);
    /* Bind static mesh to engine and set render layers */
    sehle_static_mesh_setup(&mesh, engine, 1);
    /* Set up static mesh geometry and bounding box */
    sehle_static_mesh_set_vertex_array(&mesh, va);
    elea_aabox3f_set_values(&mesh.renderable_inst.bbox, -1, -1, -1, 1, 1, 1);

The mesh now owns the vertex array (which in turn owns the buffers), so we release the construction-time references:

    az_object_unref((AZObject *) va);
    az_object_unref((AZObject *) vbuf);
    az_object_unref((AZObject *) ibuf);

Static mesh requires a material, so we have to set one up. Here we use `SehleMaterialControl` — the most simple
forward-rendered material type. It is intended for gizmos, controls and similar things, but for the first tutorial
this is enough.

`SehleMaterial` itself is actually an interface type, but `SehleMaterialControl` implements it so we do not have to
set up the implementation ourselves (like `SehleStaticMesh` implements `SehleRenderable`).

    SehleMaterialControl mat;
    sehle_material_control_init(&mat, engine);
    sehle_material_control_set_has_colors(&mat, 1);

Now we add the created material to static mesh material slot 0.

    sehle_static_mesh_resize_materials(&mesh, 1);
    sehle_static_mesh_set_material(&mesh, 0, SEHLE_MATERIAL_CONTROL_MATERIAL_IMPLEMENTATION, &mat.material_inst);

A single static mesh can have multiple fragments with different materials and LOD levels. Here we just create a
single fragment, assign all indices to it and set its material index to 0.

    sehle_static_mesh_resize_fragments(&mesh, 1);
    mesh.frags[0].first = 0;
    mesh.frags[0].n_indices = va->ibuf->buffer.n_elements;
    mesh.frags[0].mat_idx = 0;

With that our object-to-be-rendered is ready.

Now set up the view matrices in `SehleRenderContext`.

    EleaVec3f viewpoint = {2, 4, 3};
    EleaMat3x4f v2w;
    elea_mat3x4f_set_look_at(&v2w, &viewpoint, &EleaVec3f0, &EleaVec3fZ);
    EleaMat4x4f proj;
    elea_mat4x4f_set_frustum_fov(&proj, 0.1f, (float) width / height, 0.1f, 100.0f);
    /* Update view parameters in render context */
    sehle_render_context_set_view (&ctx, &v2w, &proj);

And finally start the main rendering loop:

    double start = arikkei_get_time();
    unsigned int alive = 1;
    while (alive) {
        SDL_Event evt;
        while (SDL_PollEvent(&evt)) {
            switch (evt.type) {
                case SDL_KEYDOWN:
                    if (evt.key.keysym.sym == SDLK_ESCAPE) alive = 0;
                    break;
                case SDL_WINDOWEVENT:
                    if (evt.window.event == SDL_WINDOWEVENT_RESIZED) {
                        width = evt.window.data1;
                        height = evt.window.data2;

Resize the render target and surface. This is needed for proper framebuffers like our offscreen target.

                        sehle_render_target_resize(tgt, width, height);

Resize render context (needed to keep the engine state up to date) and tell the engine to recreate the swap chain:

                        sehle_render_context_set_viewport(&ctx, 0, 0, width, height);
                        sehle_engine_update_surface(engine, surface);
                    }
                    break;
                case SDL_QUIT:
                    alive = 0;
                    break;
            }
        }

        double time = arikkei_get_time() - start;

Rotate the static mesh. Normally whenever the local coordinate system changes, the bbox should be updated, but we
set the original bbox large enough to contain the rotated version.

        elea_mat3x4f_set_rotation_axis_angle(&mesh.r2w, &EleaVec3fZ, fmod(time, 2 * M_PI));

Now come the actual rendering calls.

Render context should be bound before rendering — i.e. update the engine render state to match the one of the render context.

        sehle_render_context_bind(&ctx);

Clear the frame to a uniform color.

        EleaColor4f bg = {0.32f, 0.3f, 0.27f, 1.0f};
        sehle_render_context_begin_frame (&ctx, 1, 1, &bg);

Next display all our renderables. This calls the *display* virtual method of the renderables, submitting geometry for
the subsequent render calls.

Display uses the concept of render stages. A stage is one semantic part of multi-pass rendering (e.g. STAGE_SOLID,
STAGE_TRANSPARENT, STAGE_LIGHTING). Here we use the forward stage. We will also specify the layers to be processed.

Please note that passing our `SehleStaticMesh` to the display method is actually done with two parameters — an
implementation (`SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION`) and an instance (`&mesh.renderable_inst`). This is how
polymorphism in the AZ type system works — every type instance that is neither final nor an object has to be accompanied
by the corresponding implementation.

        sehle_render_context_display_frame(&ctx, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &mesh.renderable_inst, 1, SEHLE_STAGE_FORWARD);

Next render everything that was submitted in the display pass. This, for each submitted renderable, calls the *bind*
virtual method of its material and then the *render* virtual method of the renderable, finally sending the submitted
data to the engine.

Render uses both display stage and render type. Render type defines which parts and properties of the renderable are
relevant and how they should be handled (e.g. RENDER_DEPTH, RENDER_DENSITY, RENDER_AMBIENT). Here we use RENDER_FORWARD type.

It also allows one to skip materials by type.

        sehle_render_context_render (&ctx, SEHLE_STAGE_FORWARD, SEHLE_RENDER_FORWARD, 1, 0);

Clean up the render context (free lists etc.).

        sehle_render_context_finish_frame(&ctx);

And present the rendered offscreen target to the swap chain.

        sehle_engine_present_render_target(engine, tgt);
    }

When we finish rendering, we release the objects we created so their Vulkan resources are freed before the device
is destroyed:

    sehle_material_control_finalize(&mat);
    az_instance_finalize_by_type(&mesh, SEHLE_TYPE_STATIC_MESH);
    sehle_render_context_release(&ctx);

Drain the queue first so the offscreen texture's sampler (referenced by the presentation descriptor set) is no longer
in use, then release the render target and delete the engine.

    sehle_engine_wait_idle(engine);
    az_object_unref((AZObject *) tgt);
    sehle_engine_delete(engine);

And shut down SDL:

    SDL_DestroyWindow(window);
    SDL_Quit();