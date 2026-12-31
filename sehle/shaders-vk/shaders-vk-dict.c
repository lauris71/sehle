#define __SHADERS_VK_DICT_C__

#include <stdlib.h>
#include <string.h>

#include <zlib.h>

#include "shaders-vk-code.c"

struct StringData {
    const char *cdata;
    uint64_t csize;
};

static struct StringData strings[] = {
    { control_fragment_txt_0_data, sizeof (control_fragment_txt_0_data) - 1 },
    { control_vertex_txt_0_data, sizeof (control_vertex_txt_0_data) - 1 },
    { decodegbuffer_txt_0_data, sizeof (decodegbuffer_txt_0_data) - 1 },
    { depth_fragment_txt_0_data, sizeof (depth_fragment_txt_0_data) - 1 },
    { depth_vertex_txt_0_data, sizeof (depth_vertex_txt_0_data) - 1 },
    { dns_fragment_glsl_0_data, sizeof (dns_fragment_glsl_0_data) - 1 },
    { dns_vertex_txt_0_data, sizeof (dns_vertex_txt_0_data) - 1 },
    { encodegbuffer_txt_0_data, sizeof (encodegbuffer_txt_0_data) - 1 },
    { exposure_txt_0_data, sizeof (exposure_txt_0_data) - 1 },
    { findtangentspace_txt_0_data, sizeof (findtangentspace_txt_0_data) - 1 },
    { foliage_gbuf_fragment_txt_0_data, sizeof (foliage_gbuf_fragment_txt_0_data) - 1 },
    { foliage_gbuf_vertex_txt_0_data, sizeof (foliage_gbuf_vertex_txt_0_data) - 1 },
    { frame_params_glsl_0_data, sizeof (frame_params_glsl_0_data) - 1 },
    { fullscreen_triangle_txt_0_data, sizeof (fullscreen_triangle_txt_0_data) - 1 },
    { light_fragment_glsl_0_data, sizeof (light_fragment_glsl_0_data) - 1 },
    { light_params_glsl_0_data, sizeof (light_params_glsl_0_data) - 1 },
    { light_vertex_glsl_0_data, sizeof (light_vertex_glsl_0_data) - 1 },
    { lightvolume_fragment_txt_0_data, sizeof (lightvolume_fragment_txt_0_data) - 1 },
    { mirror_fragment_txt_0_data, sizeof (mirror_fragment_txt_0_data) - 1 },
    { mirror_vertex_txt_0_data, sizeof (mirror_vertex_txt_0_data) - 1 },
    { object_params_glsl_0_data, sizeof (object_params_glsl_0_data) - 1 },
    { occlusion_fragment_txt_0_data, sizeof (occlusion_fragment_txt_0_data) - 1 },
    { occlusion_vertex_txt_0_data, sizeof (occlusion_vertex_txt_0_data) - 1 },
    { overlay_fragment_glsl_0_data, sizeof (overlay_fragment_glsl_0_data) - 1 },
    { overlay_vertex_glsl_0_data, sizeof (overlay_vertex_glsl_0_data) - 1 },
    { particles_fragment_txt_0_data, sizeof (particles_fragment_txt_0_data) - 1 },
    { particles_vertex_txt_0_data, sizeof (particles_vertex_txt_0_data) - 1 },
    { postprocess_color_fragment_txt_0_data, sizeof (postprocess_color_fragment_txt_0_data) - 1 },
    { postprocess_depth_fragment_txt_0_data, sizeof (postprocess_depth_fragment_txt_0_data) - 1 },
    { push_object_glsl_0_data, sizeof (push_object_glsl_0_data) - 1 },
    { sky_fragment_txt_0_data, sizeof (sky_fragment_txt_0_data) - 1 },
    { sky_vertex_txt_0_data, sizeof (sky_vertex_txt_0_data) - 1 },
    { stars_fragment_txt_0_data, sizeof (stars_fragment_txt_0_data) - 1 },
    { stars_vertex_txt_0_data, sizeof (stars_vertex_txt_0_data) - 1 },
    { terrain_gbuf_fragment_txt_0_data, sizeof (terrain_gbuf_fragment_txt_0_data) - 1 },
    { terrain_gbuf_vertex_txt_0_data, sizeof (terrain_gbuf_vertex_txt_0_data) - 1 },
    { water_fragment_txt_0_data, sizeof (water_fragment_txt_0_data) - 1 },
    { water_vertex_txt_0_data, sizeof (water_vertex_txt_0_data) - 1 },
};

struct MapData {
    const char *mapname;
    int firststring;
    int numstrings;
    unsigned int zsize;
    unsigned int size;
    char *data;
};

static struct MapData maps[] = {
    { "control-fragment.txt", 0, 1, 760, 2274, 0 },
    { "control-vertex.txt", 1, 1, 345, 960, 0 },
    { "decodeGBuffer.txt", 2, 1, 754, 1583, 0 },
    { "depth-fragment.txt", 3, 1, 461, 1141, 0 },
    { "depth-vertex.txt", 4, 1, 597, 1570, 0 },
    { "dns-fragment.glsl", 5, 1, 1479, 5172, 0 },
    { "dns-vertex.txt", 6, 1, 625, 2321, 0 },
    { "encodeGBuffer.txt", 7, 1, 902, 1824, 0 },
    { "exposure.txt", 8, 1, 278, 420, 0 },
    { "findTangentSpace.txt", 9, 1, 355, 644, 0 },
    { "foliage-gbuf-fragment.txt", 10, 1, 431, 988, 0 },
    { "foliage-gbuf-vertex.txt", 11, 1, 548, 1486, 0 },
    { "frame-params.glsl", 12, 1, 334, 541, 0 },
    { "fullscreen-triangle.txt", 13, 1, 336, 611, 0 },
    { "light-fragment.glsl", 14, 1, 2239, 6918, 0 },
    { "light-params.glsl", 15, 1, 409, 976, 0 },
    { "light-vertex.glsl", 16, 1, 499, 1011, 0 },
    { "lightvolume-fragment.txt", 17, 1, 495, 1043, 0 },
    { "mirror-fragment.txt", 18, 1, 724, 1596, 0 },
    { "mirror-vertex.txt", 19, 1, 274, 451, 0 },
    { "object-params.glsl", 20, 1, 404, 726, 0 },
    { "occlusion-fragment.txt", 21, 1, 719, 1472, 0 },
    { "occlusion-vertex.txt", 22, 1, 578, 1082, 0 },
    { "overlay-fragment.glsl", 23, 1, 589, 1501, 0 },
    { "overlay-vertex.glsl", 24, 1, 524, 1237, 0 },
    { "particles-fragment.txt", 25, 1, 587, 1497, 0 },
    { "particles-vertex.txt", 26, 1, 294, 633, 0 },
    { "postprocess-color-fragment.txt", 27, 1, 152, 230, 0 },
    { "postprocess-depth-fragment.txt", 28, 1, 255, 406, 0 },
    { "push-object.glsl", 29, 1, 257, 368, 0 },
    { "sky-fragment.txt", 30, 1, 865, 2064, 0 },
    { "sky-vertex.txt", 31, 1, 873, 1983, 0 },
    { "stars-fragment.txt", 32, 1, 146, 204, 0 },
    { "stars-vertex.txt", 33, 1, 426, 865, 0 },
    { "terrain-gbuf-fragment.txt", 34, 1, 766, 2102, 0 },
    { "terrain-gbuf-vertex.txt", 35, 1, 274, 676, 0 },
    { "water-fragment.txt", 36, 1, 1382, 3873, 0 },
    { "water-vertex.txt", 37, 1, 302, 653, 0 },
};

const unsigned char *
sehle_get_vk_map (const unsigned char *name, unsigned int *csize)
{
    unsigned int i;
    for (i = 0; i < 38; i++) {
        if (!strcmp (maps[i].mapname, (const char *) name)) {
            if (!maps[i].data) {;
                maps[i].data = (char *) malloc (maps[i].size + 1);
                if (maps[i].zsize != 0) {
                    unsigned char *zdata;
                    uint64_t pos;
                    int j, zresult;
                    unsigned long dlen = (unsigned long) maps[i].size;
                    zdata = (unsigned char *) malloc (maps[i].zsize);
                    pos = 0;
                    for (j = 0; j < maps[i].numstrings; j++) {
                        memcpy (zdata + pos, strings[maps[i].firststring + j].cdata, strings[maps[i].firststring + j].csize);
                        pos += strings[maps[i].firststring + j].csize;
                    }
                    zresult = uncompress ((unsigned char *) maps[i].data, &dlen, zdata, (unsigned long) maps[i].zsize);
                    free (zdata);
                } else {
                    uint64_t pos;
                    int j;
                    pos = 0;
                    for (j = 0; j < maps[i].numstrings; j++) {
                        memcpy (maps[i].data + pos, strings[maps[i].firststring + j].cdata, strings[maps[i].firststring + j].csize);
                        pos += strings[maps[i].firststring + j].csize;
                    }
                }
                maps[i].data[maps[i].size] = 0;
            }
            if (csize) *csize = maps[i].size;
            return (const unsigned char *) maps[i].data;
        }
    }
    return NULL;
}
void
sehle_free_vk_map (const unsigned char *data)
{
    unsigned int i;
    for (i = 0; i < 38; i++) {
        if (maps[i].data == (char *) data) {
            free ((void *) maps[i].data);
            maps[i].data = NULL;
        }
    }
}
