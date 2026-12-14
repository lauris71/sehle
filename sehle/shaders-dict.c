#define __SHADERS_DICT_C__

#include <stdlib.h>
#include <string.h>

#include <zlib.h>

#include "shaders-code.c"

struct StringData {
    const char *cdata;
    uint64_t csize;
};

static struct StringData strings[] = {
    { shaders_control_fragment_txt_0_data, sizeof (shaders_control_fragment_txt_0_data) - 1 },
    { shaders_control_vertex_txt_0_data, sizeof (shaders_control_vertex_txt_0_data) - 1 },
    { shaders_decodegbuffer_txt_0_data, sizeof (shaders_decodegbuffer_txt_0_data) - 1 },
    { shaders_depth_fragment_txt_0_data, sizeof (shaders_depth_fragment_txt_0_data) - 1 },
    { shaders_depth_vertex_txt_0_data, sizeof (shaders_depth_vertex_txt_0_data) - 1 },
    { shaders_dns_vertex_txt_0_data, sizeof (shaders_dns_vertex_txt_0_data) - 1 },
    { shaders_encodegbuffer_txt_0_data, sizeof (shaders_encodegbuffer_txt_0_data) - 1 },
    { shaders_exposure_txt_0_data, sizeof (shaders_exposure_txt_0_data) - 1 },
    { shaders_findtangentspace_txt_0_data, sizeof (shaders_findtangentspace_txt_0_data) - 1 },
    { shaders_foliage_gbuf_fragment_txt_0_data, sizeof (shaders_foliage_gbuf_fragment_txt_0_data) - 1 },
    { shaders_foliage_gbuf_vertex_txt_0_data, sizeof (shaders_foliage_gbuf_vertex_txt_0_data) - 1 },
    { shaders_lightvolume_fragment_txt_0_data, sizeof (shaders_lightvolume_fragment_txt_0_data) - 1 },
    { shaders_occlusion_fragment_txt_0_data, sizeof (shaders_occlusion_fragment_txt_0_data) - 1 },
    { shaders_occlusion_vertex_txt_0_data, sizeof (shaders_occlusion_vertex_txt_0_data) - 1 },
    { shaders_particles_fragment_txt_0_data, sizeof (shaders_particles_fragment_txt_0_data) - 1 },
    { shaders_particles_vertex_txt_0_data, sizeof (shaders_particles_vertex_txt_0_data) - 1 },
    { shaders_plain_fragment_txt_0_data, sizeof (shaders_plain_fragment_txt_0_data) - 1 },
    { shaders_plain_vertex_txt_0_data, sizeof (shaders_plain_vertex_txt_0_data) - 1 },
    { shaders_postprocess_blur4x4_fragment_txt_0_data, sizeof (shaders_postprocess_blur4x4_fragment_txt_0_data) - 1 },
    { shaders_postprocess_tonemap_fragment_txt_0_data, sizeof (shaders_postprocess_tonemap_fragment_txt_0_data) - 1 },
    { shaders_postprocess_vertex_txt_0_data, sizeof (shaders_postprocess_vertex_txt_0_data) - 1 },
    { shaders_sky_fragment_txt_0_data, sizeof (shaders_sky_fragment_txt_0_data) - 1 },
    { shaders_sky_vertex_txt_0_data, sizeof (shaders_sky_vertex_txt_0_data) - 1 },
    { shaders_smaa_txt_0_data, sizeof (shaders_smaa_txt_0_data) - 1 },
    { shaders_stars_fragment_txt_0_data, sizeof (shaders_stars_fragment_txt_0_data) - 1 },
    { shaders_stars_vertex_txt_0_data, sizeof (shaders_stars_vertex_txt_0_data) - 1 },
    { shaders_terrain_gbuf_fragment_txt_0_data, sizeof (shaders_terrain_gbuf_fragment_txt_0_data) - 1 },
    { shaders_terrain_gbuf_vertex_txt_0_data, sizeof (shaders_terrain_gbuf_vertex_txt_0_data) - 1 },
    { shaders_water_fragment_txt_0_data, sizeof (shaders_water_fragment_txt_0_data) - 1 },
    { shaders_water_vertex_txt_0_data, sizeof (shaders_water_vertex_txt_0_data) - 1 },
    { shaders_dns_fragment_glsl_0_data, sizeof (shaders_dns_fragment_glsl_0_data) - 1 },
    { shaders_light_fragment_glsl_0_data, sizeof (shaders_light_fragment_glsl_0_data) - 1 },
    { shaders_light_vertex_glsl_0_data, sizeof (shaders_light_vertex_glsl_0_data) - 1 },
    { shaders_overlay_fragment_glsl_0_data, sizeof (shaders_overlay_fragment_glsl_0_data) - 1 },
    { shaders_overlay_vertex_glsl_0_data, sizeof (shaders_overlay_vertex_glsl_0_data) - 1 },
    { shaders_point_attenuation_glsl_0_data, sizeof (shaders_point_attenuation_glsl_0_data) - 1 },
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
    { "shaders/control-fragment.txt", 0, 1, 664, 2011, 0 },
    { "shaders/control-vertex.txt", 1, 1, 313, 830, 0 },
    { "shaders/decodeGBuffer.txt", 2, 1, 675, 1478, 0 },
    { "shaders/depth-fragment.txt", 3, 1, 381, 969, 0 },
    { "shaders/depth-vertex.txt", 4, 1, 465, 1275, 0 },
    { "shaders/dns-vertex.txt", 5, 1, 582, 2110, 0 },
    { "shaders/encodeGBuffer.txt", 6, 1, 683, 1399, 0 },
    { "shaders/exposure.txt", 7, 1, 272, 504, 0 },
    { "shaders/findTangentSpace.txt", 8, 1, 243, 467, 0 },
    { "shaders/foliage-gbuf-fragment.txt", 9, 1, 398, 929, 0 },
    { "shaders/foliage-gbuf-vertex.txt", 10, 1, 482, 1274, 0 },
    { "shaders/lightvolume-fragment.txt", 11, 1, 477, 1004, 0 },
    { "shaders/occlusion-fragment.txt", 12, 1, 530, 1116, 0 },
    { "shaders/occlusion-vertex.txt", 13, 1, 211, 350, 0 },
    { "shaders/particles-fragment.txt", 14, 1, 524, 1320, 0 },
    { "shaders/particles-vertex.txt", 15, 1, 240, 476, 0 },
    { "shaders/plain-fragment.txt", 16, 1, 97, 131, 0 },
    { "shaders/plain-vertex.txt", 17, 1, 186, 375, 0 },
    { "shaders/postprocess-blur4x4-fragment.txt", 18, 1, 419, 995, 0 },
    { "shaders/postprocess-tonemap-fragment.txt", 19, 1, 212, 348, 0 },
    { "shaders/postprocess-vertex.txt", 20, 1, 124, 171, 0 },
    { "shaders/sky-fragment.txt", 21, 1, 838, 1991, 0 },
    { "shaders/sky-vertex.txt", 22, 1, 814, 1860, 0 },
    { "shaders/SMAA.txt", 23, 1, 13703, 55800, 0 },
    { "shaders/stars-fragment.txt", 24, 1, 132, 167, 0 },
    { "shaders/stars-vertex.txt", 25, 1, 383, 777, 0 },
    { "shaders/terrain-gbuf-fragment.txt", 26, 1, 728, 2005, 0 },
    { "shaders/terrain-gbuf-vertex.txt", 27, 1, 214, 500, 0 },
    { "shaders/water-fragment.txt", 28, 1, 1546, 4685, 0 },
    { "shaders/water-vertex.txt", 29, 1, 248, 505, 0 },
    { "shaders/dns-fragment.glsl", 30, 1, 1490, 5307, 0 },
    { "shaders/light-fragment.glsl", 31, 1, 1789, 6036, 0 },
    { "shaders/light-vertex.glsl", 32, 1, 195, 299, 0 },
    { "shaders/overlay-fragment.glsl", 33, 1, 460, 1362, 0 },
    { "shaders/overlay-vertex.glsl", 34, 1, 359, 924, 0 },
    { "shaders/point-attenuation.glsl", 35, 1, 265, 508, 0 },
};

const unsigned char *
sehle_get_map (const unsigned char *name, unsigned int *csize)
{
    unsigned int i;
    for (i = 0; i < 36; i++) {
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
sehle_free_map (const unsigned char *data)
{
    unsigned int i;
    for (i = 0; i < 36; i++) {
        if (maps[i].data == (char *) data) {
            free ((void *) maps[i].data);
            maps[i].data = NULL;
        }
    }
}
