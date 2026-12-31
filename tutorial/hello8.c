#define __HELLO8_C__

/*
 * Sehle tutorial 8
 *
 * Deferred rendering + shadows + planar reflections + UI overlay.
 */

#include <stdio.h>
#include <stdlib.h>

#include <az/az.h>
#include <arikkei/arikkei-iolib.h>

#include <nr/pixblock.h>

#include <elea/aabox.h>
#include <elea/color.h>
#include <elea/geometry.h>
#include <elea/matrix3x4.h>
#include <elea/matrix4x4.h>
#include <elea/vector3.h>
#include <sehle/engine.h>
#include <sehle/index-buffer.h>
#include <sehle/light-directional.h>
#include <sehle/material-control.h>
#include <sehle/material-dns.h>
#include <sehle/material-mirror.h>
#include <sehle/program-overlay.h>
#include <sehle/program.h>
#include <sehle/render-context.h>
#include <sehle/render-target.h>
#include <sehle/renderable-list.h>
#include <sehle/scene-renderer.h>
#include <sehle/static-mesh.h>
#include <sehle/texture-2d.h>
#include <sehle/ui-renderer.h>
#include <sehle/vertex-array.h>
#include <sehle/vertex-buffer.h>

#include <SDL2/SDL.h>

#ifdef SEHLE_VULKAN
#include <SDL2/SDL_vulkan.h>
#include <sehle/render-target.h>
#endif

static SDL_Window* window;
static SDL_GLContext gl_context;

static int width = 800;
static int height = 600;

/* Debug view: 0 = normal, 6 = reflection texture. */
static int debug_slot = 0;

static void
create_floor(SehleStaticMesh *mesh, SehleEngine *engine, SehlematerialDNS **mat_out)
{
    az_instance_init_by_type(mesh, SEHLE_TYPE_STATIC_MESH);
    sehle_static_mesh_setup(mesh, engine, SEHLE_SCENE_RENDERER_OPAQUE);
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
    sehle_static_mesh_setup(mesh, engine, SEHLE_SCENE_RENDERER_OPAQUE);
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

/*
 * Reflective surface: a flat quad in the mirror plane (object-space z = 0),
 * sized and positioned by r2w. static_mesh_display derives the reflection plane
 * from r2w's translation and Z column, so the local +Z axis is the mirror
 * normal. Here we build a floor mirror (normal +Z) at z = 0.
 */
static void
create_mirror(SehleStaticMesh *mesh, SehleEngine *engine,
    SehleMaterialImplementation *mat_impl, SehleMaterialInstance *mat_inst,
    float size)
{
    const float h = size * 0.5f;
    const float verts[] = {
        -h, -h, 0.0f,
         h, -h, 0.0f,
         h,  h, 0.0f,
        -h,  h, 0.0f
    };
    const uint32_t indices[] = { 0, 1, 2, 0, 2, 3 };

    SehleVertexBuffer *vbuf = sehle_vertex_buffer_new(engine, NULL, SEHLE_BUFFER_STATIC);
    sehle_vertex_buffer_setup_attrs(vbuf, 4, SEHLE_ATTRIBUTE_VERTEX, 3, -1);
    float *av = sehle_vertex_buffer_map(vbuf, SEHLE_BUFFER_WRITE);
    memcpy(av, verts, sizeof(verts));
    sehle_vertex_buffer_unmap(vbuf);
    SehleIndexBuffer *ibuf = sehle_index_buffer_new(engine, NULL, SEHLE_BUFFER_STATIC);
    sehle_index_buffer_resize(ibuf, 6);
    uint32_t *ai = sehle_index_buffer_map(ibuf, SEHLE_BUFFER_WRITE);
    memcpy(ai, indices, sizeof(indices));
    sehle_index_buffer_unmap(ibuf);
    SehleVertexArray *va = sehle_vertex_array_new_from_buffers(engine, NULL, vbuf, ibuf);

    az_instance_init_by_type(mesh, SEHLE_TYPE_STATIC_MESH);
    sehle_static_mesh_setup(mesh, engine, SEHLE_SCENE_RENDERER_TRANSPARENT);
    sehle_static_mesh_set_vertex_array(mesh, va);
    az_object_unref((AZObject *) va);
    az_object_unref((AZObject *) vbuf);
    az_object_unref((AZObject *) ibuf);
    elea_aabox3f_set_values(&mesh->renderable_inst.bbox, -h, -h, 0.0f, h, h, 0.0f);

    sehle_static_mesh_resize_materials(mesh, 1);
    sehle_static_mesh_set_material(mesh, 0, mat_impl, mat_inst);
    sehle_static_mesh_resize_fragments(mesh, 1);
    mesh->frags[0].first = 0;
    mesh->frags[0].n_indices = 6;
    mesh->frags[0].mat_idx = 0;

    /* Identity orientation: local +Z is world +Z (mirror normal up). The quad
     * already sits at z = 0 in object space. */
    mesh->r2w = EleaMat3x4fIdentity;
}

/*
 * Sky dome: an inside-out unit cube (reversed winding so the interior is
 * visible) colored top = light blue, bottom = reddish-beige, using the same
 * unlit colored-cube material as the first tutorial. It is drawn by the scene
 * renderer's sky pass (SKY layer, transparent stage); the control material's
 * NUM_LIGHTS = 0 shader variant writes diffuse * vertex color flat, so no light
 * data is needed and it shows the same gradient on both backends.
 */
static void
create_sky(SehleStaticMesh *mesh, SehleEngine *engine, SehleMaterialControl **mat_out)
{
    SehleVertexBuffer *vbuf = sehle_vertex_buffer_new(engine, NULL, SEHLE_BUFFER_STATIC);
    sehle_vertex_buffer_setup_attrs(vbuf, 24, SEHLE_ATTRIBUTE_VERTEX, 3, SEHLE_ATTRIBUTE_COLOR, 4, -1);
    SehleIndexBuffer *ibuf = sehle_index_buffer_new(engine, NULL, SEHLE_BUFFER_STATIC);
    sehle_index_buffer_resize(ibuf, 36);
    float *vertices = sehle_vertex_buffer_map(vbuf, SEHLE_BUFFER_WRITE);
    uint32_t *indices = sehle_index_buffer_map(ibuf, SEHLE_BUFFER_WRITE);
    EleaVec3f p0 = {-1, -1, -1};
    EleaVec3f p1 = {1, 1, 1};
    /* 7 floats per vertex: vertex(3) + color(4). dir = -1 flips the winding +
     * normals so the box is seen from the inside (faces face toward the camera). */
    elea_generate_box(vertices, 7 * 4, NULL, 0, NULL, 0, indices, &p0, &p1, -1);
    EleaVec3f bottom = { 0.72f, 0.55f, 0.45f };
    EleaVec3f top = { 0.55f, 0.70f, 0.95f };
    for (int i = 0; i < 24; i++) {
        float *v = vertices + 7 * i;
        float t = (v[2] + 1.0f) * 0.5f;
        v[3 + 0] = bottom.x + (top.x - bottom.x) * t;
        v[3 + 1] = bottom.y + (top.y - bottom.y) * t;
        v[3 + 2] = bottom.z + (top.z - bottom.z) * t;
        v[3 + 3] = 1.0f;
    }
    sehle_vertex_buffer_unmap(vbuf);
    sehle_index_buffer_unmap(ibuf);
    SehleVertexArray *va = sehle_vertex_array_new_from_buffers(engine, NULL, vbuf, ibuf);

    az_instance_init_by_type(mesh, SEHLE_TYPE_STATIC_MESH);
    sehle_static_mesh_setup(mesh, engine, SEHLE_SCENE_RENDERER_SKY);
    sehle_static_mesh_set_vertex_array(mesh, va);
    az_object_unref((AZObject *) va);
    az_object_unref((AZObject *) vbuf);
    az_object_unref((AZObject *) ibuf);

    SehleMaterialControl *mat = sehle_material_control_new(engine);
    sehle_material_control_set_has_colors(mat, 1);
    /* Re-stage the default forward material into the transparent pass so the
     * scene renderer draws it in the sky stage. */
    mat->material_inst.render_stages = SEHLE_STAGE_TRANSPARENT;
    mat->material_inst.render_types = SEHLE_RENDER_TRANSPARENT;
    /* The sky only fills the background: depth-test against the shared gbuffer
     * depth (opaque geometry occludes it), but do not write depth (the gbuffer
     * depth attachment is read-only during the transparent pass). */
    sehle_render_flags_clear(&mat->material_inst.state_flags, SEHLE_DEPTH_WRITE);
    *mat_out = mat;

    sehle_static_mesh_resize_materials(mesh, 1);
    sehle_static_mesh_set_material(mesh, 0, SEHLE_MATERIAL_CONTROL_MATERIAL_IMPLEMENTATION, &mat->material_inst);
    sehle_static_mesh_resize_fragments(mesh, 1);
    mesh->frags[0].first = 0;
    mesh->frags[0].n_indices = 36;
    mesh->frags[0].mat_idx = 0;

    EleaMat3x4f m;
    elea_mat3x4f_set_scale_xyz(&m, 25, 25, 25);
    elea_mat3x4f_translate_left_xyz(&mesh->r2w, &m, 0, 0, 0);
    elea_aabox3f_set_values(&mesh->renderable_inst.bbox, -25, -25, -25, 25, 25, 25);
}

/*
 * Draw one texture as a screen-space UI preview (HAS_TEXTURE|HAS_COLORS overlay,
 * white per-corner colors so the texture is shown un-tinted). The src rect is
 * flipped vertically on Vulkan: Vulkan render targets are stored top-down
 * (v=0 at the top) while the ui-renderer's texcoords follow the GL bottom-up
 * convention, the same V-flip the mirror shader applies when sampling the
 * reflection texture.
 */
static void
draw_texture_preview(SehleUIRenderer *ui, SehleProgram *prog, SehleTexture2D *tex,
    float x0, float y0, float x1, float y1)
{
    if (!tex) return;
    static const EleaColor4f white[4] = {
        { 1.0f, 1.0f, 1.0f, 1.0f },
        { 1.0f, 1.0f, 1.0f, 1.0f },
        { 1.0f, 1.0f, 1.0f, 1.0f },
        { 1.0f, 1.0f, 1.0f, 1.0f }
    };
    NRRectf dst = { x0, y0, x1, y1 };
    NRRectf src;
    src.x0 = 0.0f;
    src.x1 = (float) tex->width;
#ifdef SEHLE_VULKAN
    src.y0 = (float) tex->height;
    src.y1 = 0.0f;
#else
    src.y0 = 0.0f;
    src.y1 = (float) tex->height;
#endif
    /* Opaque overwrite (no blend) so render-target alpha (e.g. the albedo's
     * ambient/occlusion factor) does not wash out the preview. */
    unsigned int flags = SEHLE_RENDER_STATE_DEFAULT & ~(SEHLE_DEPTH_TEST | SEHLE_DEPTH_WRITE | SEHLE_BLEND);
    sehle_ui_renderer_begin(ui, prog, flags);
    sehle_ui_renderer_set_texture(ui, tex);
    sehle_ui_renderer_add_rect(ui, &dst, &src, tex->width, tex->height, white);
    sehle_ui_renderer_finish(ui);
}

/*
 * Minimal AngelCode bmfont (binary, v3) support. The .tga glyph bitmap is
 * black-on-transparent, so read_font_bitmap rewrites the RGB to white while
 * preserving the coverage alpha; the ui-renderer's white primary color then
 * reproduces white text. Glyph metrics come from the .fnt chars block.
 */

typedef struct _TGAHeader {
    uint8_t ID_len;
    uint8_t CMap_type;
    uint8_t Img_type;
    uint8_t Cmap[5];
    uint16_t x_origin;
    uint16_t y_origin;
    uint16_t width;
    uint16_t height;
    uint8_t depth;
    uint8_t desc;
    uint8_t pixels[];
} TGAHeader;

typedef struct _FontGlyph {
    unsigned short x, y, w, h;
    short xoff, yoff, xadv;
} FontGlyph;

typedef struct _BitmapFont {
    SehleTexture2D *texture;
    unsigned int scale_w, scale_h;
    unsigned int line_height;
    FontGlyph glyphs[128];
} BitmapFont;

static void
read_font_bitmap(NRPixBlock *pxb, const char *filename)
{
    uint64_t csize;
    const uint8_t *cdata = arikkei_mmap((const uint8_t *) filename, &csize);
    if (!cdata) {
        fprintf(stderr, "Cannot read %s\n", filename);
        exit(1);
    }
    TGAHeader *hdr = (TGAHeader *) cdata;
    if (hdr->Img_type != 2 || hdr->depth != 32) {
        fprintf(stderr, "%s: expected 32-bit uncompressed TGA\n", filename);
        exit(1);
    }
    nr_pixblock_setup_transient(pxb, NR_PIXBLOCK_MODE_R8G8B8A8N, 0, 0, hdr->width, hdr->height, 0);
    for (uint16_t row = 0; row < hdr->height; row++) {
        const uint8_t *s = hdr->pixels + row * hdr->width * 4;
        uint8_t *d = nr_pixblock_get_row(pxb, row);
        for (uint16_t col = 0; col < hdr->width; col++) {
            /* BGRA glyph coverage -> RGBA white (RGB fully on everywhere so
             * linear filtering stays white and straight alpha blends clean). */
            d[0] = 255;
            d[1] = 255;
            d[2] = 255;
            d[3] = s[3];
            s += 4;
            d += 4;
        }
    }
    arikkei_munmap(cdata, csize);
}

static void
parse_font_metrics(BitmapFont *font, const char *filename)
{
    uint64_t csize;
    const uint8_t *d = arikkei_mmap((const uint8_t *) filename, &csize);
    if (!d) {
        fprintf(stderr, "Cannot read %s\n", filename);
        exit(1);
    }
    if (d[0] != 'B' || d[1] != 'M' || d[2] != 'F' || d[3] != 3) {
        fprintf(stderr, "%s: unsupported bmfont format\n", filename);
        exit(1);
    }
    memset(font->glyphs, 0, sizeof(font->glyphs));
    const uint8_t *p = d + 4;
    const uint8_t *end = d + csize;
    while (p + 5 <= end) {
        uint8_t type = p[0];
        uint32_t size = (uint32_t) p[1] | ((uint32_t) p[2] << 8) | ((uint32_t) p[3] << 16) | ((uint32_t) p[4] << 24);
        const uint8_t *body = p + 5;
        p = body + size;
        if (type == 2 && size >= 8) {
            font->line_height = (unsigned int) body[0] | ((unsigned int) body[1] << 8);
            font->scale_w = (unsigned int) body[4] | ((unsigned int) body[5] << 8);
            font->scale_h = (unsigned int) body[6] | ((unsigned int) body[7] << 8);
        } else if (type == 4 && size >= 20) {
            unsigned int n = size / 20;
            for (unsigned int i = 0; i < n; i++) {
                const uint8_t *c = body + i * 20;
                uint32_t id = (uint32_t) c[0] | ((uint32_t) c[1] << 8) | ((uint32_t) c[2] << 16) | ((uint32_t) c[3] << 24);
                if (id < 128) {
                    FontGlyph *g = &font->glyphs[id];
                    g->x = (unsigned short) (c[4] | (c[5] << 8));
                    g->y = (unsigned short) (c[6] | (c[7] << 8));
                    g->w = (unsigned short) (c[8] | (c[9] << 8));
                    g->h = (unsigned short) (c[10] | (c[11] << 8));
                    g->xoff = (short) (c[12] | (c[13] << 8));
                    g->yoff = (short) (c[14] | (c[15] << 8));
                    g->xadv = (short) (c[16] | (c[17] << 8));
                }
            }
        }
    }
    arikkei_munmap(d, csize);
}

static BitmapFont
load_font(SehleEngine *engine, const char *tga_path, const char *fnt_path)
{
    BitmapFont font;
    memset(&font, 0, sizeof(font));
    NRPixBlock pxb;
    read_font_bitmap(&pxb, tga_path);
    font.texture = sehle_texture_2d_new(engine, (const uint8_t *) "sans-serif");
    sehle_texture_2d_set_filter(font.texture, SEHLE_TEXTURE_FILTER_LINEAR, SEHLE_TEXTURE_FILTER_LINEAR);
    sehle_texture_2d_set_mapping(font.texture, 1);
    sehle_texture_2d_set_pixels_from_pixblock(font.texture, &pxb);
    nr_pixblock_release(&pxb);
    parse_font_metrics(&font, fnt_path);
    return font;
}

/* Draw the given string (ASCII only) into the ui-renderer. x and y_topleft are
 * top-down screen coordinates (y = 0 at the top of the screen). The
 * ui-renderer's dst rect is bottom-up (y = 0 at the bottom), so the quad is
 * placed via disp_h - (y_topleft + yoff). The glyph atlas is a file-loaded
 * texture whose first (top) row is texel v=0 on both backends, so its src rect
 * must be vertically descending (src.y0 = glyph bottom, src.y1 = glyph top) to
 * draw upright. */
static void
draw_text(BitmapFont *font, SehleUIRenderer *ui, SehleProgram *prog,
    const char *text, float x, float y_topleft, float scale, float disp_h)
{
    static const EleaColor4f white[4] = {
        { 1.0f, 1.0f, 1.0f, 1.0f },
        { 1.0f, 1.0f, 1.0f, 1.0f },
        { 1.0f, 1.0f, 1.0f, 1.0f },
        { 1.0f, 1.0f, 1.0f, 1.0f }
    };
    sehle_ui_renderer_begin(ui, prog, SEHLE_UI_RENDERER_DEFAULT_FLAGS);
    sehle_ui_renderer_set_texture(ui, font->texture);

    float pen_x = x;
    for (const unsigned char *ch = (const unsigned char *) text; *ch; ch++) {
        FontGlyph *g = &font->glyphs[*ch];
        if (g->w && g->h) {
            /* Top edge of the glyph, in the ui-renderer's bottom-up space. */
            float top = disp_h - (y_topleft + (float) g->yoff * scale);
            NRRectf dst;
            dst.x0 = pen_x + (float) g->xoff * scale;
            dst.x1 = dst.x0 + (float) g->w * scale;
            dst.y0 = top - (float) g->h * scale;
            dst.y1 = top;
            NRRectf src;
            src.x0 = (float) g->x;
            src.x1 = (float) (g->x + g->w);
            src.y0 = (float) (g->y + g->h);
            src.y1 = (float) g->y;
            sehle_ui_renderer_add_rect(ui, &dst, &src, font->scale_w, font->scale_h, white);
        }
        pen_x += (float) g->xadv * scale;
    }
    sehle_ui_renderer_finish(ui);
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
    window = SDL_CreateWindow("Sehle Tutorial 8", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, width, height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_OPENGL);
    if (!window) fprintf(stderr, "SDL_CreateWindow:%s\n", SDL_GetError());
    gl_context = SDL_GL_CreateContext(window);
    if (!gl_context) { fprintf(stderr, "SDL_GL_CreateContext:%s\n", SDL_GetError()); exit(1); }
    SDL_GL_SetSwapInterval(0);
#else
    if (SDL_Vulkan_LoadLibrary(NULL) != 0) {
        fprintf(stderr, "SDL_Vulkan_LoadLibrary:%s\n", SDL_GetError());
        exit(1);
    }
    window = SDL_CreateWindow("Sehle Tutorial 8", SDL_WINDOWPOS_UNDEFINED,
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

    SehleSceneRenderer *renderer = sehle_scene_renderer_new(engine, width, height);
    renderer->global_ambient = elea_color4f_from_rgba(0.3f, 0.1f, 0.1f, 1.0f);
    /* One reflection level: a single mirror, no mirror-in-mirror (which would
     * need ping-pong targets). */
    renderer->mirror_levels = 1;

    /* UI overlay draws on top of the scene framebuffer (LOAD preserves the
     * scene underneath). Two programs: a colored-rectangle overlay for the
     * gradient test, and a textured overlay for the render-target previews. */
    SehleProgram *prog_ui = sehle_program_overlay_get_reference(engine, SEHLE_PROGRAM_OVERLAY_HAS_COLORS, 0);
    SehleProgram *prog_ui_tex = sehle_program_overlay_get_reference(engine,
        SEHLE_PROGRAM_OVERLAY_HAS_TEXTURE | SEHLE_PROGRAM_OVERLAY_HAS_COLORS, 0);
    SehleUIRenderer *ui = sehle_ui_renderer_new(renderer->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER]);
    sehle_ui_renderer_set_viewport(ui, 0, 0, width, height);

    /* Bitmap font for UI text overlay (AngelCode bmfont + whitened TGA). */
    BitmapFont font = load_font(engine, "sans-serif.tga", "sans-serif.fnt");

    SehleRenderableList list;
    sehle_renderable_list_setup(&list, engine, 0);
    list.collection_inst.renderable_inst.layer_mask = 0xffffffff;

    /* Shared DNS material for the shapes. */
    SehlematerialDNS shape_mat;
    az_instance_init_by_type(&shape_mat, SEHLE_TYPE_MATERIAL_DNS);
    sehle_material_dns_set_has_colors(&shape_mat, 0);
    sehle_material_dns_set_transparent(&shape_mat, 0, 0);

    /* Opaque floor + four floating shapes. */
    SehleStaticMesh floor;
    SehlematerialDNS *floor_mat = NULL;
    create_floor(&floor, engine, &floor_mat);
    sehle_renderable_list_add_child(&list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &floor.renderable_inst);

    SehleStaticMesh shapes[4];
    float shape_pos[4][3] = { { -3, -3, 1.25f }, { 3, -2, 1.5f }, { -3, 3, 1.75f }, { 2, 3, 2.0f } };
    float shape_scale[4] = { 1.0f, 1.2f, 0.8f, 1.0f };
    for (int i = 0; i < 4; i++) {
        create_shape(&shapes[i], engine, i < 2 ? 0 : 1,
            SEHLE_MATERIAL_DNS_MATERIAL_IMPLEMENTATION, &shape_mat.material_inst);
        place_shape(&shapes[i], (EleaVec3f) { shape_pos[i][0], shape_pos[i][1], shape_pos[i][2] },
            shape_scale[i]);
        sehle_renderable_list_add_child(&list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &shapes[i].renderable_inst);
    }

    /* Reflective floor patch on top of the opaque floor (raised slightly to
     * avoid coplanar z-fighting with the opaque grid). */
    SehleMaterialMirror *mirror_mat = sehle_material_mirror_new(engine);
    sehle_material_mirror_set_color(mirror_mat, &EleaColor4fWhite);
    SehleStaticMesh mirror;
    create_mirror(&mirror, engine,
        SEHLE_MATERIAL_MIRROR_MATERIAL_IMPLEMENTATION, &mirror_mat->reflecting_inst.material_inst,
        8.0f);
    /* Lift the mirror plane just above the floor (z = 0.01) so its reflection
     * plane is x/y at z ~ 0.01; the r2w translation is what defines the plane. */
    elea_mat3x4f_set_translate_xyz(&mirror.r2w, 0.0f, 0.0f, 0.01f);
    mirror.renderable_inst.bbox.c[2] = 0.0f;
    mirror.renderable_inst.bbox.c[5] = 0.02f;
    sehle_renderable_list_add_child(&list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &mirror.renderable_inst);

    /* Sky dome surrounding the scene. */
    SehleStaticMesh sky;
    SehleMaterialControl *sky_mat = NULL;
    create_sky(&sky, engine, &sky_mat);
    sehle_renderable_list_add_child(&list, SEHLE_STATIC_MESH_RENDERABLE_IMPLEMENTATION, &sky.renderable_inst);

    /* Directional light (single-cascade shadow). */
    SehleDirectionalLightImplementation dirl_impl;
    SehleDirectionalLightInstance dirl_inst;
    az_implementation_init_by_type((AZImplementation *) &dirl_impl, SEHLE_TYPE_DIRECTIONAL_LIGHT);
    az_instance_init((AZImplementation *) &dirl_impl, &dirl_inst);
    sehle_directional_light_setup(&dirl_inst, engine, 0, 1);
    dirl_inst.light_inst.diffuse = (EleaColor4f) { 0.3f, 0.3f, 0.3f, 1.0f };
    dirl_inst.light_inst.direct = (EleaColor4f) { 0.3f, 0.3f, 0.9f, 1.0f };
    dirl_inst.light_inst.shadow_mask = SEHLE_SCENE_RENDERER_OPAQUE;
    sehle_renderable_list_add_child(&list, &dirl_impl.light_impl.renderable_impl, &dirl_inst.light_inst.renderable_inst);

    sehle_renderable_list_update_visuals(&list);

    EleaVec3f viewpoint = { 8, 12, 10 };
    EleaVec3f target = { 0, 0, 1 };
    EleaMat3x4f v2w;
    elea_mat3x4f_set_look_at(&v2w, &viewpoint, &target, &EleaVec3fZ);
    EleaMat4x4f proj;
    elea_mat4x4f_set_frustum_fov(&proj, 5.0f, (float) width / height, 5.0f, 70.0f);

#ifndef SEHLE_VULKAN
    SehleProgram *prog_overlay = sehle_program_overlay_get_reference(engine, SEHLE_PROGRAM_OVERLAY_HAS_TEXTURE, 0);
#endif

    double start = arikkei_get_time();
    EleaVec3f lpos = { 40, 0, 40 * 0.6f };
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
                else if (evt.key.keysym.sym == SDLK_6) debug_slot = (debug_slot == 6) ? 0 : 6;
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
                    sehle_scene_renderer_resize(renderer, width, height);
                    sehle_ui_renderer_set_viewport(ui, 0, 0, width, height);
                }
                break;
            case SDL_QUIT:
                alive = 0;
                break;
        }

        double time = arikkei_get_time() - start;

        /* Animate the light. */
        float azimuth = (float) (time * 0.4);
        float elev = 0.6f + 0.35f * (float) sin(time * 0.5);
        EleaVec3f lp = { 40 * (float) cos(azimuth), 40 * (float) sin(azimuth), 40 * elev };
        elea_mat3x4f_set_look_at(&dirl_inst.light_inst.l2w, &lp, &EleaVec3f0, &EleaVec3fZ);

        float area[4] = { 0, 0, 1, 1 };
        sehle_scene_renderer_render_colors(renderer, area, &v2w, &proj, NULL,
            SEHLE_RENDERABLE_LIST_RENDERABLE_IMPLEMENTATION, &list.collection_inst.renderable_inst);

        /* Gradient-colored UI rectangles over the scene (top layer, LOAD). */
        sehle_ui_renderer_begin(ui, prog_ui, SEHLE_UI_RENDERER_DEFAULT_FLAGS);
        {
            NRRectf dst;
            EleaColor4f c[4];
            dst.x0 = 24; dst.y0 = 24; dst.x1 = 200; dst.y1 = 64;
            c[0] = (EleaColor4f) { 1, 0, 0, 0.9f };
            c[1] = (EleaColor4f) { 0, 1, 0, 0.9f };
            c[2] = (EleaColor4f) { 0, 0, 1, 0.9f };
            c[3] = (EleaColor4f) { 1, 1, 0, 0.9f };
            sehle_ui_renderer_add_rect(ui, &dst, NULL, 0, 0, c);
            dst.x0 = 24; dst.y0 = 80; dst.x1 = 200; dst.y1 = 120;
            c[0] = (EleaColor4f) { 0, 1, 1, 0.9f };
            c[1] = (EleaColor4f) { 1, 0, 1, 0.9f };
            c[2] = (EleaColor4f) { 1, 1, 1, 0.9f };
            c[3] = (EleaColor4f) { 0, 0, 0, 0.9f };
            sehle_ui_renderer_add_rect(ui, &dst, NULL, 0, 0, c);
            dst.x0 = 300; dst.y0 = 200; dst.x1 = 520; dst.y1 = 320;
            c[0] = (EleaColor4f) { 1, 0.4f, 0, 0.7f };
            c[1] = (EleaColor4f) { 1, 0.4f, 0, 0.0f };
            c[2] = (EleaColor4f) { 1, 1, 0, 0.0f };
            c[3] = (EleaColor4f) { 1, 1, 0, 0.7f };
            sehle_ui_renderer_add_rect(ui, &dst, NULL, 0, 0, c);
        }
        sehle_ui_renderer_finish(ui);

        /* Render-target previews across the bottom: gbuffer albedo, gbuffer
         * normal, the light's shadow map, and the reflection texture. Each is
         * drawn through its own begin/set_texture/finish so the ui-renderer's
         * single Vulkan descriptor set is not mutated mid-render-pass. */
        {
            float pw = 180.0f, ph = 120.0f, gap = 12.0f;
            float x = gap;
            float y0 = (float) height - ph - gap;
            float y1 = (float) height - gap;
            draw_texture_preview(ui, prog_ui_tex,
                renderer->textures[SEHLE_SCENE_RENDERER_GBUF_ALBEDO_AMBIENT], x, y0, x + pw, y1);
            x += pw + gap;
            draw_texture_preview(ui, prog_ui_tex,
                renderer->textures[SEHLE_SCENE_RENDERER_GBUF_NORMAL], x, y0, x + pw, y1);
            x += pw + gap;
            draw_texture_preview(ui, prog_ui_tex,
                (SehleTexture2D *) dirl_inst.light_inst.shadow, x, y0, x + pw, y1);
            x += pw + gap;
            draw_texture_preview(ui, prog_ui_tex,
                renderer->mirror[0], x, y0, x + pw, y1);
        }

        /* White "Hello Sehle!" title (top-left, half scale). */
        draw_text(&font, ui, prog_ui_tex, "Hello Sehle!", 24.0f, 16.0f, 0.5f, (float) height);

#ifdef SEHLE_VULKAN
        if (debug_slot == 6) {
            sehle_engine_present_texture(engine, (SehleTexture *) renderer->mirror[0]);
        } else {
            sehle_engine_present_render_target(engine, (SehleRenderTarget *) renderer->targets[SEHLE_SCENE_RENDERER_TARGET_FRAMEBUFFER]);
        }
#else
        SehleTexture2D *present_tex = (debug_slot == 6)
            ? (SehleTexture2D *) renderer->mirror[0]
            : renderer->textures[SEHLE_SCENE_RENDERER_FBUF_COLOR];

        sehle_render_context_set_target(&renderer->ctx_fb, tgt_viewport);
        sehle_render_context_set_viewport(&renderer->ctx_fb, 0, 0, width, height);
        sehle_render_context_set_program(&renderer->ctx_fb, prog_overlay);
        renderer->ctx_fb.render_state.flags = SEHLE_RENDER_STATE_DEFAULT;
        sehle_render_flags_clear(&renderer->ctx_fb.render_state.flags, SEHLE_DEPTH_TEST | SEHLE_DEPTH_WRITE | SEHLE_BLEND);
        sehle_render_context_set_texture_to_channel(&renderer->ctx_fb, (SehleTexture *) present_tex, 0);
        sehle_render_context_bind(&renderer->ctx_fb);
        sehle_program_setUniform1i(prog_overlay, SEHLE_PROGRAM_OVERLAY_TEXTURE, 0);
        sehle_render_context_draw_overlay_rect_2d(&renderer->ctx_fb, 0, 0, width, height, 0, 0, 1, 1);
        SDL_GL_SwapWindow(window);
#endif
    }

#ifdef SEHLE_VULKAN
    sehle_engine_wait_idle(engine);
#endif

    sehle_renderable_list_clear(&list);
    sehle_renderable_list_release(&list);
    az_instance_finalize_by_type(&floor, SEHLE_TYPE_STATIC_MESH);
    sehle_material_dns_delete(floor_mat);
    for (int i = 0; i < 4; i++) az_instance_finalize_by_type(&shapes[i], SEHLE_TYPE_STATIC_MESH);
    az_instance_finalize_by_type(&mirror, SEHLE_TYPE_STATIC_MESH);
    sehle_material_mirror_delete(mirror_mat);
    az_instance_finalize_by_type(&sky, SEHLE_TYPE_STATIC_MESH);
    sehle_material_control_delete(sky_mat);
    az_instance_finalize_by_type(&shape_mat, SEHLE_TYPE_MATERIAL_DNS);
    sehle_light_release(&dirl_inst.light_inst);
    az_instance_finalize((AZImplementation *) &dirl_impl, &dirl_inst);
    az_object_unref((AZObject *) ui);
    az_object_unref((AZObject *) font.texture);
    az_object_unref((AZObject *) prog_ui);
    az_object_unref((AZObject *) prog_ui_tex);
    az_object_unref((AZObject *) renderer);

    sehle_engine_delete(engine);
    SDL_DestroyWindow(window);
#ifndef SEHLE_VULKAN
    SDL_GL_DeleteContext(gl_context);
#endif
    SDL_Quit();
    return 0;
}