/*********************************************************************
 * File Name          : mesh.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : Mesh407 mesh renderer implementation: model parsing, projection and lighting,
 *                      strip rasterization, edge AA and glass glow.
 *********************************************************************
 * Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 ********************************************************************/
#define MESH_TOUCH_DATA
#include "mesh.h"
#undef MESH_TOUCH_DATA
#ifdef MESH_TOUCH_W
static int use_pressed_texture;
#endif

/*
 * Mesh407 rasterizer (binary model v1-v4).
 * The header is read byte-by-byte without alignment; glass materials enable bloom glow.
 */

#ifndef MESH_MODEL_VERTICES
#define MESH_MODEL_VERTICES MESH_VERTICES
#define MESH_MODEL_FACES MESH_FACES
#endif
#if MESH_MODEL_VERTICES > MESH_VERTICES || MESH_MODEL_FACES > MESH_FACES
#error Model exceeds Mesh407 capacity
#endif

/* ---------- Model binding (Flash pointers, byte-wise reads) ---------- */
static const uint8_t *vertices;
static const uint8_t *faces;
static const uint8_t *materials;
static const uint8_t *face_uvs; /* 3 UV byte pairs per face, may be NULL */
static const uint8_t *atlas;    /* 256x256 texture indices or direct color */
static int view_width = MESH_WIDTH;
static int view_height = MESH_HEIGHT;
static int view_ox;          /* Viewport top-left LCD X */
static int view_oy;          /* Viewport top-left LCD Y */
static int home_cx;          /* Model rest center LCD X (when center_y = 120) */
static int home_cy;          /* Model rest center LCD Y */
static int anchor_set;       /* Whether home_* has been initialized */
static int layout_dirty;     /* Viewport position/size just changed: anchor may shift by the safe margin */
static int is_centered;
static int vertex_count;
static int face_count;
static int model_flags;
static int model_radius;
static int start_yaw_tenth;
static int start_pitch_tenth;

/* Projected screen vertices (Q4 coordinates + depth + lighting) */
typedef struct {
    int16_t x, y, z, shade;
} MeshVertex;

static MeshVertex projected_points[MESH_MODEL_VERTICES];
#define WORDS ((MESH_MODEL_FACES + 63) / 64)
#if MESH_MAX_HEIGHT > 320
#define BAND_ROWS 32
#else
#define BAND_ROWS 16
#endif
static uint32_t strip_masks[(MESH_MAX_HEIGHT + BAND_ROWS - 1) / BAND_ROWS][WORDS];
static uint8_t face_shade[MESH_MODEL_FACES]; /* bit7 = hidden; otherwise face lighting */
static int aa_flags;
/* Up to 128 colors use 64 brightness levels; larger palettes share a 32-level buffer */
static uint16_t palette[256 * 32];
static int ramp_bits;
#define HALO 4
#define TILE_ROWS (MESH_ROWS + 2 * HALO)
static uint16_t depth[MESH_MAX_WIDTH * TILE_ROWS];
static uint16_t tile[MESH_MAX_WIDTH * TILE_ROWS];
static int use_bloom;    /* Model contains glass material */
static int bloom_active; /* Whether bloom is applied this frame (disabled during fast motion) */
static int edge_margin;  /* Strip top/bottom margin (bloom/edge AA) */

/*********************************************************************
 * @fn      read_u16
 *
 * @brief   Read a 16-bit unsigned integer in little-endian order.
 *
 * @param   p - Byte pointer
 *
 * @return  16-bit value
 */
static int read_u16(const uint8_t *p)
{
    return p[0] + 256 * p[1];
}

/*********************************************************************
 * @fn      read_i16
 *
 * @brief   Read a 16-bit signed integer in little-endian order.
 *
 * @param   p - Byte pointer
 *
 * @return  16-bit signed value
 */
static int read_i16(const uint8_t *p)
{
    return (int16_t)read_u16(p);
}

/*********************************************************************
 * @fn      imin
 *
 * @brief   Return the smaller of two integers.
 *
 * @param   a - Integer a
 * @param   b - Integer b
 *
 * @return  Smaller value
 */
static int imin(int a, int b)
{
    if(a < b)
    {
        return a;
    }
    return b;
}

/*********************************************************************
 * @fn      imax
 *
 * @brief   Return the larger of two integers.
 *
 * @param   a - Integer a
 * @param   b - Integer b
 *
 * @return  Larger value
 */
static int imax(int a, int b)
{
    if(a > b)
    {
        return a;
    }
    return b;
}

/*********************************************************************
 * @fn      iclamp
 *
 * @brief   Clamp an integer to the [lo, hi] range.
 *
 * @param   a - Input integer
 * @param   lo - Lower bound
 * @param   hi - Upper bound
 *
 * @return  Clamped integer
 */
static int iclamp(int a, int lo, int hi)
{
    return imin(hi, imax(lo, a));
}

/*********************************************************************
 * @fn      pack_rgb565
 *
 * @brief   Quantize RGB888 to host-order RGB565.
 *
 * @param   r - Red component 0-255
 * @param   g - Green component 0-255
 * @param   b - Blue component 0-255
 *
 * @return  RGB565 color value
 */
static int pack_rgb565(int r, int g, int b)
{
    return (iclamp(r, 0, 255) >> 3) * 2048 + (iclamp(g, 0, 255) >> 2) * 32 + (iclamp(b, 0, 255) >> 3);
}

/*********************************************************************
 * @fn      isin_tenth
 *
 * @brief   Compute sin(t) by fixed-point table lookup; t is in 0.1 degree units, result is x16384.
 *
 * @param   t - Angle (0.1 degree)
 *
 * @return  sin value (x16384)
 */
static int isin_tenth(int t)
{
    static const int16_t table[91] = {0, 286, 572, 857, 1143, 1428, 1713, 1997, 2280, 2563, 2845, 3126, 3406, 3686, 3964, 4240, 4516, 4790, 5063, 5334, 5604, 5872, 6138, 6402, 6664, 6924, 7182, 7438, 7692, 7943, 8192, 8438, 8682, 8923, 9162, 9397, 9630, 9860, 10087, 10311, 10531, 10749, 10963, 11174, 11381, 11585, 11786, 11982, 12176, 12365, 12551, 12733, 12911, 13085, 13255, 13421, 13583, 13741, 13894, 14044, 14189, 14330, 14466, 14598, 14726, 14849, 14968, 15082, 15191, 15296, 15396, 15491, 15582, 15668, 15749, 15826, 15897, 15964, 16026, 16083, 16135, 16182, 16225, 16262, 16294, 16322, 16344, 16362, 16374, 16382, 16384};
    t %= 3600;
    if(t < 0)
    {
        t += 3600;
    }
    int sign;
    if(t < 1800)
    {
        sign = 1;
    }
    else
    {
        sign = -1;
    }
    t %= 1800;
    if(t > 900)
    {
        t = 1800 - t;
    }
    int n = t / 10, d = t % 10;
    int delta = 0;
    if(d)
    {
        delta = (table[n + 1] - table[n]) * d / 10;
    }
    return sign * (table[n] + delta);
}

/*********************************************************************
 * @fn      build_material_ramp
 *
 * @brief   Build a RAM lighting ramp for the given material; the model stores only base color and surface/visibility flags.
 *
 * @param   material_index - Material index
 * @param   material - Raw 4-byte material data
 *
 * @return  none
 */
static void build_material_ramp(int material_index, const uint8_t *material)
{
    const int step_count = 1 << ramp_bits;
    for(int step = 0; step < step_count; step++)
    {
        int level;
        if(step_count == 64)
        {
            level = step;
        }
        else
        {
            level = (step * 63 + 15) / 31;
        }
        int r = material[0], g = material[1], b = material[2];
        int kind = material[3] & 3;
        int index = (material_index << ramp_bits) + step;

        if((model_flags & MESH_FLAG_UNLIT) ||
           ((model_flags & MESH_FLAG_SOFT) && kind != 1))
        {
            /* Preserve channel ratios and quantize to RGB565 in one step */
            int light;
            if((model_flags & MESH_FLAG_UNLIT) || kind == 2)
            {
                light = 256;
            }
            else
            {
                light = 184 + (72 * level + 31) / 63;
            }
            int rr = (r * light * 31 + 32640) / 65280;
            int gg = (g * light * 63 + 32640) / 65280;
            int bb = (b * light * 31 + 32640) / 65280;
            palette[index] = (uint16_t)((rr << 11) | (gg << 5) | bb);
            continue;
        }

        if(kind == 1)
        {
            /* Dark glass + Fresnel rim */
            int falloff = 63 - level;
            int rim = falloff * falloff * 282 / 3969;
            int inner = falloff * falloff * 75 / 3969;
            r = 12 + inner / 2 + (r * rim >> 8);
            g = 18 + inner + (g * rim >> 8);
            b = 33 + inner + (b * rim >> 8);
        }
        else if(kind != 2)
        {
            int base_light;
            if(atlas)
            {
                base_light = 119;
            }
            else
            {
                base_light = 86;
            }
            int light = base_light + 2 * level;
            int gloss = imax(0, level - 53);
            int spec = gloss * gloss / 5;
            if(atlas)
            {
                int gloss_mode = (material[3] >> 2) & 3;
                if(gloss_mode == 1)
                {
                    spec = 0;
                }
                if(gloss_mode == 2)
                {
                    int hot = imax(0, level - 40);
                    spec = hot * hot / 8;
                }
                if(gloss_mode == 3)
                {
                    int hot = imax(0, level - 55);
                    spec = hot * hot;
                }
            }
            int lit_r = r * light >> 8, lit_g = g * light >> 8, lit_b = b * light >> 8;
            r = lit_r + (spec * (255 - lit_r) >> 8);
            g = lit_g + (spec * (255 - lit_g) >> 8);
            b = lit_b + (spec * (255 - lit_b) >> 8);
        }
        palette[index] = (uint16_t)pack_rgb565(r, g, b);
    }
}

/* Direct colour uses Flash in place. v3 = little-endian RGB565, v4 = RGB888.
 * A uniform lighting mode occupies header byte 16. 255 means two lighting
 * codes per byte following the image. No second texture is copied into RAM. */
static int texel_bytes, uniform_fx;
static const uint8_t *effect_map;

/*********************************************************************
 * @fn      quant565
 *
 * @brief   Round and quantize RGB888 to RGB565.
 *
 * @param   r - Red component 0-255
 * @param   g - Green component 0-255
 * @param   b - Blue component 0-255
 *
 * @return  RGB565 color value
 */
static inline unsigned quant565(unsigned r, unsigned g, unsigned b)
{
    return (((r * 249 + 1014) >> 11) << 11) | (((g * 253 + 505) >> 10) << 5) | ((b * 249 + 1014) >> 11);
}

/*********************************************************************
 * @fn      shade_rgb
 *
 * @brief   Shade RGB888 according to the lighting mode and effect code, then quantize the output.
 *
 * @param   r - Red component 0-255
 * @param   g - Green component 0-255
 * @param   b - Blue component 0-255
 * @param   fx - Lighting effect code
 * @param   j - Lighting level 0-63
 *
 * @return  RGB565 color value
 */
static inline uint16_t shade_rgb(unsigned r, unsigned g, unsigned b, int fx, int j)
{
    if((model_flags & MESH_FLAG_UNLIT) || fx == 2)
    {
        return (uint16_t)quant565(r, g, b);
    }
    if(model_flags & MESH_FLAG_SOFT)
    {
        unsigned light = 184 + (72 * j + 31) / 63;
        r = (r * light + 128) >> 8;
        g = (g * light + 128) >> 8;
        b = (b * light + 128) >> 8;
    }
    else
    {
        unsigned light = 119 + 2 * j;
        int cut;
        if(fx == 8)
        {
            cut = 40;
        }
        else if(fx == 12)
        {
            cut = 55;
        }
        else
        {
            cut = 53;
        }
        int h = imax(0, j - cut);
        unsigned spec;
        if(fx == 4)
        {
            spec = 0;
        }
        else if(fx == 8)
        {
            spec = h * h / 8;
        }
        else if(fx == 12)
        {
            spec = h * h;
        }
        else
        {
            spec = h * h / 5;
        }
        r = r * light >> 8;
        g = g * light >> 8;
        b = b * light >> 8;
        r += spec * (255 - r) >> 8;
        g += spec * (255 - g) >> 8;
        b += spec * (255 - b) >> 8;
    }
    return (uint16_t)quant565(r, g, b);
}

/*********************************************************************
 * @fn      shade565
 *
 * @brief   Shade an RGB565 color by effect code and lighting level.
 *
 * @param   c - Original RGB565 color
 * @param   fx - Lighting effect code
 * @param   j - Lighting level 0-63
 *
 * @return  Shaded RGB565 color
 */
static inline uint16_t shade565(unsigned c, int fx, int j)
{
    unsigned r = c >> 11, g = (c >> 5) & 63, b = c & 31;
    return shade_rgb((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2), fx, j);
}

/*********************************************************************
 * @fn      build_direct_table
 *
 * @brief   Build the direct-color shading lookup table, reusing palette storage for separate R5/G6/B5 contributions.
 *
 * @return  none
 */
static void build_direct_table(void)
{
    /* Reuse all 8192 ramp entries for independent R5/G6/B5 contributions. */
    for(int j = 0; j < 64; j++)
    {
        uint16_t *row = palette + 128 * j;
        for(unsigned i = 0; i < 32; i++)
        {
            row[i] = shade565(i << 11, uniform_fx, j) & 0xf800;
            row[96 + i] = shade565(i, uniform_fx, j) & 31;
        }
        for(unsigned i = 0; i < 64; i++)
        {
            row[32 + i] = shade565(i << 5, uniform_fx, j) & 0x7e0;
        }
    }
}

/*********************************************************************
 * @fn      direct_pixel
 *
 * @brief   Fetch a texel and shade it by effect and lighting level.
 *
 * @param   i - Texel index (y<<8|x)
 * @param   j - Lighting level 0-63
 *
 * @return  RGB565 color value
 */
static inline uint16_t direct_pixel(int i, int j)
{
    int fx;
    if(effect_map)
    {
        fx = (effect_map[i >> 1] >> ((i & 1) * 4)) & 15;
    }
    else
    {
        fx = uniform_fx;
    }
    if(texel_bytes == 2)
    {
        unsigned c;
#ifdef MESH_TOUCH_W
        unsigned x = (i & 255) - MESH_TOUCH_X, y = (i >> 8) - MESH_TOUCH_Y;
        if(use_pressed_texture && x < MESH_TOUCH_W && y < MESH_TOUCH_H)
        {
            c = mesh_pressed_pixels[y][x];
        }
        else
        {
            c = read_u16(atlas + 2 * i);
        }
#else
        c = read_u16(atlas + 2 * i);
#endif
        if(fx == 2)
        {
            return (uint16_t)c;
        }
        if(effect_map)
        {
            return shade565(c, fx, j);
        }
        const uint16_t *row = palette + 128 * j;
        return row[c >> 11] | row[32 + ((c >> 5) & 63)] | row[96 + (c & 31)];
    }
    const uint8_t *p = atlas + 3 * i;
    return shade_rgb(p[0], p[1], p[2], fx, j);
}

/*********************************************************************
 * @fn      mesh_load
 *
 * @brief   Validate and bind the binary model; returns 1 on success.
 *          The first four header bytes are reserved and ignored.
 *
 * @param   bytes - Model data pointer (must remain valid)
 * @param   length - Model byte count
 *
 * @return  1 on success, 0 if format or length is invalid
 */
int mesh_load(const uint8_t *bytes, unsigned length)
{
    if(!bytes || length < 20 ||
       bytes[4] < 1 || bytes[4] > 4)
    {
        return 0;
    }

    int vert_n = read_u16(bytes + 6);
    int face_n = read_u16(bytes + 8);
    int material_n = bytes[10];
    int texel_stride = bytes[4] - 1; /* 0 = no texture, 1 = indexed, 2 = RGB565, 3 = RGB888 */
    int has_mixed_fx = texel_stride >= 2 && bytes[16] == 255;
    unsigned extra = 0;
    if(texel_stride)
    {
        extra = 6 * face_n + 65536u * (unsigned)texel_stride;
        if(has_mixed_fx)
        {
            extra += 32768u;
        }
    }

    if(texel_stride >= 2 && (length < 24 || material_n != 1 || bytes[23] != 0))
    {
        return 0;
    }
    if(!vert_n || !face_n || !material_n ||
       vert_n > MESH_MODEL_VERTICES || face_n > MESH_MODEL_FACES ||
       bytes[11] < 30 || bytes[11] > 98 ||
       length != (unsigned)(20 + 4 * material_n + 10 * (vert_n + face_n) + extra))
    {
        return 0;
    }

    const uint8_t *vert_data = bytes + 20 + material_n * 4;
    const uint8_t *face_data = vert_data + 10 * vert_n;
    for(int i = 0; i < vert_n; i++)
    {
        const uint8_t *vert = vert_data + 10 * i;
        int x = read_i16(vert), y = read_i16(vert + 2), z = read_i16(vert + 4);
        if((uint32_t)(x * x) + (uint32_t)(y * y) + (uint32_t)(z * z) > 16400u * 16400u)
        {
            return 0;
        }
    }
    for(int i = 0; i < face_n; i++)
    {
        const uint8_t *face = face_data + 10 * i;
        if(read_u16(face) >= vert_n || read_u16(face + 2) >= vert_n ||
           read_u16(face + 4) >= vert_n || face[9] >= material_n)
        {
            return 0;
        }
    }

    const uint8_t *uv_block = 0;
    if(texel_stride)
    {
        uv_block = face_data + 10 * face_n;
    }
    if(texel_stride == 1)
    {
        for(int i = 0; i < 65536; i++)
        {
            if(uv_block[6 * face_n + i] >= material_n)
            {
                return 0;
            }
        }
    }

    face_uvs = uv_block;
    if(uv_block)
    {
        atlas = uv_block + 6 * face_n;
    }
    else
    {
        atlas = 0;
    }
    texel_bytes = texel_stride;
    uniform_fx = bytes[16];
    if(has_mixed_fx)
    {
        effect_map = atlas + 65536 * texel_stride;
    }
    else
    {
        effect_map = 0;
    }
    view_width = MESH_WIDTH;
    view_height = MESH_HEIGHT;
    view_ox = 0;
    view_oy = 0;
    anchor_set = 0;
    layout_dirty = 0;
    is_centered = 0;
    vertex_count = vert_n;
    face_count = face_n;
    model_flags = bytes[5];
    model_radius = bytes[11];
    start_yaw_tenth = read_i16(bytes + 12);
    start_pitch_tenth = read_i16(bytes + 14);
    vertices = vert_data;
    faces = face_data;
    materials = bytes + 20;
    if(material_n <= 128)
    {
        ramp_bits = 6;
    }
    else
    {
        ramp_bits = 5;
    }
    use_bloom = 0;
    for(int i = 0; i < material_n; i++)
    {
        build_material_ramp(i, materials + 4 * i);
        if(!(model_flags & (MESH_FLAG_SOFT | MESH_FLAG_UNLIT)) &&
           (materials[4 * i + 3] & 3) == 1)
        {
            use_bloom = 1;
        }
    }
    if(texel_stride == 2 && !has_mixed_fx)
    {
        build_direct_table();
    }
    mesh_set_fast(0);
    return 1;
}

/*********************************************************************
 * @fn      mesh_set_fast
 *
 * @brief   Disable expensive edge AA / SSAA during fast motion to reduce load.
 *
 * @param   active - Non-zero indicates fast motion
 *
 * @return  none
 */
void mesh_set_fast(int active)
{
    /* Fast motion only disables edge AA / SSAA to reduce load; bloom stays on to avoid ghosting from glow switching */
    if(active)
    {
        aa_flags = 0;
    }
    else
    {
        aa_flags = model_flags & (MESH_FLAG_EDGE | MESH_FLAG_SSAA | MESH_FLAG_SSAA4);
    }
    bloom_active = use_bloom;
    if(bloom_active)
    {
        edge_margin = HALO;
    }
    else if(aa_flags & MESH_FLAG_EDGE)
    {
        edge_margin = 1;
    }
    else
    {
        edge_margin = 0;
    }
}

/*********************************************************************
 * @fn      mesh_get_flags
 *
 * @brief   Get the feature flags of the most recent successful model load.
 *
 * @return  Feature flag bits
 */
int mesh_get_flags(void)
{
    return model_flags;
}

/*********************************************************************
 * @fn      mesh_viewport
 *
 * @brief   Set the raster viewport size; returns 0 if out of range.
 *
 * @param   width - Viewport width (pixels)
 * @param   height - Viewport height (pixels)
 *
 * @return  1 on success, 0 if out of range
 */
int mesh_viewport(int width, int height)
{
    if(width < 1 || width > MESH_MAX_WIDTH || height < 1 || height > MESH_MAX_HEIGHT)
    {
        return 0;
    }
    if(view_width != width || view_height != height)
    {
        layout_dirty = 1;
    }
    view_width = width;
    view_height = height;
    is_centered = 1;
    return 1;
}

/*********************************************************************
 * @fn      mesh_view_origin
 *
 * @brief   Set the viewport top-left position on the LCD (the model projects from an LCD anchor).
 *
 * @param   x - Viewport top-left LCD X
 * @param   y - Viewport top-left LCD Y
 *
 * @return  none
 */
void mesh_view_origin(int x, int y)
{
    if(view_ox == x && view_oy == y)
    {
        return;
    }
    view_ox = x;
    view_oy = y;
    layout_dirty = 1;
}

/*********************************************************************
 * @fn      mesh_get_scale
 *
 * @brief   Get the model radius / scale hint.
 *
 * @return  Model radius
 */
int mesh_get_scale(void)
{
    return model_radius;
}

/*********************************************************************
 * @fn      mesh_get_start_yaw
 *
 * @brief   Get the default starting yaw from the model header (0.1 degree).
 *
 * @return  Starting yaw
 */
int mesh_get_start_yaw(void)
{
    return start_yaw_tenth;
}

/*********************************************************************
 * @fn      mesh_get_start_pitch
 *
 * @brief   Get the default starting pitch from the model header (0.1 degree).
 *
 * @return  Starting pitch
 */
int mesh_get_start_pitch(void)
{
    return start_pitch_tenth;
}

/* Yaw/pitch trig values used for the current projection (0.1 degree, fixed point) */
static int sin_yaw, cos_yaw, sin_pitch, cos_pitch;

/*********************************************************************
 * @fn      light_grade
 *
 * @brief   Vertex normal -> lighting level; non-zero glass uses the glass specular response.
 *
 * @param   n - Normal as 3 signed bytes
 * @param   glass - Non-zero for glass material
 *
 * @return  Lighting level
 */
static int light_grade(const uint8_t *n, int glass)
{
    if(model_flags & MESH_FLAG_UNLIT)
    {
        return 0;
    }
    int x = (int8_t)n[0], y = (int8_t)n[1], z = (int8_t)n[2];
    int rx = (x * cos_yaw + z * sin_yaw) >> 14, rz = (z * cos_yaw - x * sin_yaw) >> 14;
    int ry = (y * cos_pitch - rz * sin_pitch) >> 14, nz = (rz * cos_pitch + y * sin_pitch) >> 14;
    if(nz < 0)
    {
        nz = -nz;
        rx = -rx;
        ry = -ry;
    }
    if(glass)
    {
        if(model_flags & MESH_FLAG_SOFT)
        {
            return iclamp(nz / 2, 0, 63);
        }
        int spec = rx * (-53) + ry * 91 + nz * 71;
        return iclamp(nz / 2 - imax(0, (spec - 15100) / 47), 0, 63);
    }
    /* A broad sky/front fill, with no screen-left specular lobe. */
    if(model_flags & MESH_FLAG_SOFT)
    {
        int value = iclamp(236 + 3 * ry + 5 * nz, 0, 1008);
        if(atlas)
        {
            return value;
        }
        return (value + 8) >> 4;
    }
    /* Retain four fractional bits through Gouraud interpolation. */
    if(atlas)
    {
        return iclamp(192 + ((-rx * 49 + ry * 68 + nz * 117) * 816 / 18288), 0, 1008);
    }
    return iclamp(16 + ((-rx * 44 + ry * 82 + nz * 87) >> 8), 0, 63);
}

static MeshRect bounds_rect;

/*********************************************************************
 * @fn      mesh_bounds
 *
 * @brief   Return the viewport bounding box from the latest mesh_prepare.
 *
 * @return  Viewport bounding box (viewport pixels)
 */
MeshRect mesh_bounds(void)
{
    return bounds_rect;
}

/*********************************************************************
 * @fn      mesh_prepare
 *
 * @brief   Project the loaded mesh into the current viewport and prebuild per-strip triangle masks.
 *
 * @param   yaw - Horizontal angle (0.1 degree)
 * @param   pitch - Pitch angle (0.1 degree)
 * @param   scale_x - Horizontal scale (1024 = 1.0)
 * @param   scale_y - Vertical scale (1024 = 1.0)
 * @param   center_y - Model center LCD Y
 * @param   state - Material visibility state 0-3
 *
 * @return  none
 */
void mesh_prepare(int yaw, int pitch, int scale_x, int scale_y, int center_y, int state)
{
    int sx = scale_x;
    int sy_scale = scale_y;
    int center = center_y;
#ifdef MESH_TOUCH_W
    use_pressed_texture = state == MESH_STATE_PRESSED;
#endif

    sin_yaw = isin_tenth(yaw);
    cos_yaw = isin_tenth(yaw + 900);
    sin_pitch = isin_tenth(pitch);
    cos_pitch = isin_tenth(pitch + 900);

    /*
     * Layout strategy:
     * - The model is anchored in LCD coordinates (home_cx/cy); the yellow box is only a clip/raster window.
     * - Moving the box leaves the model in place; the anchor shifts only when the safe margin is touched.
     * - If the box cannot fit (content + 2*margin), scale down uniformly.
     */
    enum { MESH_FIT_MARGIN = 5 };
    int box_left = view_width, box_right = 0, box_top = view_height, box_bottom = 0;
    int side_ref = MESH_WIDTH;
    int scale_kx = model_radius * iclamp(sx, 640, 1280) * side_ref / (16 * MESH_WIDTH);
    int scale_ky = model_radius * iclamp(sy_scale, 640, 1280) * side_ref / (16 * MESH_WIDTH);
    center = iclamp(center, 84, 148);

    if(is_centered && !anchor_set)
    {
        home_cx = view_ox + view_width / 2;
        home_cy = view_oy + view_height / 2;
        anchor_set = 1;
    }

    int mid_x;
    int mid_y;
    if(is_centered)
    {
        mid_x = (home_cx - view_ox) * 16;
        mid_y = (home_cy - view_oy) * 16 + (center - 120) * 16 * side_ref / MESH_WIDTH;
    }
    else
    {
        mid_x = view_width * 8;
        mid_y = center * 16;
    }

    for(int i = 0; i < vertex_count; i++)
    {
        const uint8_t *vert = vertices + 10 * i;
        int x = read_i16(vert), y = read_i16(vert + 2), z = read_i16(vert + 4);
        int rx = (x * cos_yaw + z * sin_yaw) >> 14;
        int rz = (z * cos_yaw - x * sin_yaw) >> 14;
        int ry = (y * cos_pitch - rz * sin_pitch) >> 14;
        MeshVertex *out = projected_points + i;
        out->x = mid_x + ((rx * scale_kx) >> 16);
        out->y = mid_y - ((ry * scale_ky) >> 16);
        out->z = (rz * cos_pitch + y * sin_pitch) >> 14;
        int px = out->x >> 4, py = out->y >> 4;
        box_left = imin(box_left, px);
        box_right = imax(box_right, px);
        box_top = imin(box_top, py);
        box_bottom = imax(box_bottom, py);
        int shade = light_grade(vert + 6, vert[9] & 1);
        if(!atlas)
        {
            shade *= 16;
        }
        out->shade = shade;
    }

    {
        int content_w = box_right - box_left + 1;
        int content_h = box_bottom - box_top + 1;
        int need_w = content_w + 2 * MESH_FIT_MARGIN;
        int need_h = content_h + 2 * MESH_FIT_MARGIN;
        int resized = 0;
        if(need_w > view_width || need_h > view_height)
        {
            int fit_w = 256;
            if(need_w > 0)
            {
                fit_w = (view_width * 256) / need_w;
            }
            int fit_h = 256;
            if(need_h > 0)
            {
                fit_h = (view_height * 256) / need_h;
            }
            int fit = imin(fit_w, fit_h);
            if(fit < 256)
            {
                scale_kx = (scale_kx * fit) / 256;
                scale_ky = (scale_ky * fit) / 256;
                resized = 1;
            }
        }

        /* Viewport just changed: shift the LCD anchor by the safe margin (animation frames keep the anchor fixed, avoiding drift) */
        int shift_x = 0, shift_y = 0;
        if(is_centered && (layout_dirty || resized))
        {
            if(resized)
            {
                box_left = view_width;
                box_right = 0;
                box_top = view_height;
                box_bottom = 0;
                for(int i = 0; i < vertex_count; i++)
                {
                    const uint8_t *vert = vertices + 10 * i;
                    int x = read_i16(vert), y = read_i16(vert + 2), z = read_i16(vert + 4);
                    int rx = (x * cos_yaw + z * sin_yaw) >> 14;
                    int rz = (z * cos_yaw - x * sin_yaw) >> 14;
                    int ry = (y * cos_pitch - rz * sin_pitch) >> 14;
                    MeshVertex *out = projected_points + i;
                    out->x = mid_x + ((rx * scale_kx) >> 16);
                    out->y = mid_y - ((ry * scale_ky) >> 16);
                    out->z = (rz * cos_pitch + y * sin_pitch) >> 14;
                    int px = out->x >> 4, py = out->y >> 4;
                    box_left = imin(box_left, px);
                    box_right = imax(box_right, px);
                    box_top = imin(box_top, py);
                    box_bottom = imax(box_bottom, py);
                }
            }

            if(box_left < MESH_FIT_MARGIN)
            {
                shift_x = MESH_FIT_MARGIN - box_left;
            }
            if(box_right + shift_x > view_width - 1 - MESH_FIT_MARGIN)
            {
                shift_x = (view_width - 1 - MESH_FIT_MARGIN) - box_right;
            }
            if(box_top < MESH_FIT_MARGIN)
            {
                shift_y = MESH_FIT_MARGIN - box_top;
            }
            if(box_bottom + shift_y > view_height - 1 - MESH_FIT_MARGIN)
            {
                shift_y = (view_height - 1 - MESH_FIT_MARGIN) - box_bottom;
            }

            if(shift_x || shift_y)
            {
                home_cx += shift_x;
                home_cy += shift_y;
                mid_x += shift_x * 16;
                mid_y += shift_y * 16;
                for(int i = 0; i < vertex_count; i++)
                {
                    projected_points[i].x += (int16_t)(shift_x * 16);
                    projected_points[i].y += (int16_t)(shift_y * 16);
                }
                box_left += shift_x;
                box_right += shift_x;
                box_top += shift_y;
                box_bottom += shift_y;
            }
            layout_dirty = 0;
        }
        else if(resized)
        {
            box_left = view_width;
            box_right = 0;
            box_top = view_height;
            box_bottom = 0;
            for(int i = 0; i < vertex_count; i++)
            {
                const uint8_t *vert = vertices + 10 * i;
                int x = read_i16(vert), y = read_i16(vert + 2), z = read_i16(vert + 4);
                int rx = (x * cos_yaw + z * sin_yaw) >> 14;
                int rz = (z * cos_yaw - x * sin_yaw) >> 14;
                int ry = (y * cos_pitch - rz * sin_pitch) >> 14;
                MeshVertex *out = projected_points + i;
                out->x = mid_x + ((rx * scale_kx) >> 16);
                out->y = mid_y - ((ry * scale_ky) >> 16);
                out->z = (rz * cos_pitch + y * sin_pitch) >> 14;
                int px = out->x >> 4, py = out->y >> 4;
                box_left = imin(box_left, px);
                box_right = imax(box_right, px);
                box_top = imin(box_top, py);
                box_bottom = imax(box_bottom, py);
            }
        }
    }

    /* +2: extra margin for clearing ghosting when bloom/AA toggles with fast motion */
    int pad = edge_margin + 2;
    box_left = imax(box_left - pad, 0);
    box_top = imax(box_top - pad, 0);
    bounds_rect = (MeshRect){
        box_left, box_top,
        imin(box_right + 1 + pad, view_width) - box_left,
        imin(box_bottom + 1 + pad, view_height) - box_top
    };

    /* Prebuild per-strip face masks to avoid scanning the whole table on every DMA strip */
    int band_count = (view_height + BAND_ROWS - 1) / BAND_ROWS;
    for(int j = 0; j < band_count; j++)
    {
        for(int k = 0; k < (face_count + 63) / 64; k++)
        {
            strip_masks[j][k] = 0;
        }
    }
    for(int i = 0; i < face_count; i++)
    {
        const uint8_t *face = faces + 10 * i;
        const MeshVertex *a = projected_points + read_u16(face);
        const MeshVertex *b = projected_points + read_u16(face + 2);
        const MeshVertex *c = projected_points + read_u16(face + 4);
        unsigned mat = materials[face[9] * 4 + 3];
        int y_lo = imin(a->y, imin(b->y, c->y));
        int y_hi = imax(a->y, imax(b->y, c->y));

        face_shade[i] = 128; /* Hidden by default */
        if((mat >> 4) && !((mat >> 4) & (1u << iclamp(state, 0, 3))))
        {
            continue;
        }
        y_lo -= 16 * edge_margin;
        y_hi += 16 * edge_margin;
        if(y_hi < 0 || y_lo >= view_height * 16)
        {
            continue;
        }
        for(int j = imax(0, y_lo / (16 * BAND_ROWS));
            j <= imin(band_count - 1, y_hi / (16 * BAND_ROWS)); j++)
        {
            strip_masks[j][i >> 6] |= 1u << ((i >> 1) & 31);
        }
        face_shade[i] = 0;
        if(model_flags & MESH_FLAG_FLAT)
        {
            int shade = light_grade(face + 6, (mat & 3) == 1);
            if(atlas)
            {
                shade >>= 4;
            }
            face_shade[i] = shade;
        }
    }
}

/* Soft-light color band dithering: anchored to LCD pixels, stable across strip seams */
static const int8_t soft_dither[16] = {
    -3, 0, -2, 1,
     2, -1, 3, 0,
    -2, 1, -3, 0,
     3, 0, 2, -1
};

/* Shared geometry for triangle rasterization (Q4 edge functions) */
typedef struct {
    const MeshVertex *va;
    const MeshVertex *vb;
    const MeshVertex *vc;
    int ab_x, ab_y, ac_x, ac_y;
    int area;
    int area_shift;
    int area_q;
    int x0, x1, y0, y1;
    int edge_s_step;
    int edge_t_step;
    int sample_ox;
    int sample_oy;
    int top;
    int uv_b;
    int uv_c;
} RasterTri;

/*********************************************************************
 * @fn      raster_setup
 *
 * @brief   Prepare Q4 edge-function geometry and clip range for a single triangle; returns 0 for degenerate triangles.
 *
 * @param   tri - Output raster triangle info
 * @param   top - Current strip top viewport row
 * @param   face_bytes - Raw 10-byte face data
 * @param   sample_ox - Subpixel sample offset X (Q4)
 * @param   sample_oy - Subpixel sample offset Y (Q4)
 *
 * @return  1 valid, 0 degenerate or outside the strip
 */
static int raster_setup(RasterTri *tri, int top, const uint8_t *face_bytes,
                        int sample_ox, int sample_oy)
{
    const MeshVertex *va = projected_points + read_u16(face_bytes);
    const MeshVertex *vb = projected_points + read_u16(face_bytes + 2);
    const MeshVertex *vc = projected_points + read_u16(face_bytes + 4);
    int ab_x = vb->x - va->x;
    int ab_y = vb->y - va->y;
    int ac_x = vc->x - va->x;
    int ac_y = vc->y - va->y;
    int area = ab_x * ac_y - ab_y * ac_x;
    int uv_b = 2;
    int uv_c = 4;
    int min_x, max_x, min_y, max_y;
    int strip_bottom;
    int area_shift;

    if(area == 0)
    {
        return 0;
    }
    if(area < 0)
    {
        const MeshVertex *swap_v = vb;
        int swap_i;

        vb = vc;
        vc = swap_v;
        swap_i = ab_x;
        ab_x = ac_x;
        ac_x = swap_i;
        swap_i = ab_y;
        ab_y = ac_y;
        ac_y = swap_i;
        area = -area;
        uv_b = 4;
        uv_c = 2;
    }

    min_x = imin(va->x, imin(vb->x, vc->x));
    max_x = imax(va->x, imax(vb->x, vc->x));
    min_y = imin(va->y, imin(vb->y, vc->y));
    max_y = imax(va->y, imax(vb->y, vc->y));
    strip_bottom = top + MESH_ROWS + 2 * edge_margin - 1;
    tri->x0 = imax(0, (min_x + 15 - sample_ox) >> 4);
    tri->x1 = imin(view_width - 1, (max_x - sample_ox) >> 4);
    tri->y0 = imax(top, (min_y + 15 - sample_oy) >> 4);
    tri->y1 = imin(strip_bottom, (max_y - sample_oy) >> 4);
    if(tri->x0 > tri->x1 || tri->y0 > tri->y1)
    {
        return 0;
    }

    area_shift = 0;
    while((area >> area_shift) > 16383)
    {
        area_shift++;
    }

    tri->va = va;
    tri->vb = vb;
    tri->vc = vc;
    tri->ab_x = ab_x;
    tri->ab_y = ab_y;
    tri->ac_x = ac_x;
    tri->ac_y = ac_y;
    tri->area = area;
    tri->area_shift = area_shift;
    tri->area_q = area >> area_shift;
    tri->edge_s_step = ac_y * 16;
    tri->edge_t_step = -ab_y * 16;
    tri->sample_ox = sample_ox;
    tri->sample_oy = sample_oy;
    tri->top = top;
    tri->uv_b = uv_b;
    tri->uv_c = uv_c;
    return 1;
}

/*********************************************************************
 * @fn      raster_solid_gouraud
 *
 * @brief   No UV + Gouraud lighting: scanlines find left/right bounds and barycentrically interpolate depth and lighting within the span.
 *
 * @param   tri - Triangle geometry info
 * @param   out - Output RGB565 strip buffer
 * @param   face - Face index (unused)
 * @param   color_ramp - Material color ramp
 * @param   ramp_shift - Lighting level shift
 * @param   use_dither - Non-zero enables soft-light dithering
 *
 * @return  none
 */
static void raster_solid_gouraud(const RasterTri *tri, uint16_t *out, int face,
                                 const uint16_t *color_ramp, int ramp_shift,
                                 int use_dither)
{
    int dz_ab = tri->vb->z - tri->va->z;
    int dz_ac = tri->vc->z - tri->va->z;
    int ds_ab = tri->vb->shade - tri->va->shade;
    int ds_ac = tri->vc->shade - tri->va->shade;
    int z_base = 20000 + tri->va->z;
    int shade_base = tri->va->shade;
    int area = tri->area;
    int area_q = tri->area_q;
    int area_shift = tri->area_shift;
    int step_s = tri->edge_s_step;
    int step_t = tri->edge_t_step;
    int row_pitch = view_width;

    (void)face;
    for(int y = tri->y0; y <= tri->y1; y++)
    {
        int px = tri->x0 * 16 + tri->sample_ox - tri->va->x;
        int py = y * 16 + tri->sample_oy - tri->va->y;
        int edge_s = px * tri->ac_y - py * tri->ac_x;
        int edge_t = py * tri->ab_x - px * tri->ab_y;
        int x_left = tri->x0;
        int x_right;
        int left_s;
        int left_t;
        int row_base = (y - tri->top) * row_pitch;

        while(x_left <= tri->x1 &&
              (edge_s < 0 || edge_t < 0 || edge_s + edge_t > area))
        {
            edge_s += step_s;
            edge_t += step_t;
            x_left++;
        }
        if(x_left > tri->x1)
        {
            continue;
        }

        left_s = edge_s;
        left_t = edge_t;
        x_right = x_left;
        while(x_right <= tri->x1 &&
              edge_s >= 0 && edge_t >= 0 && edge_s + edge_t <= area)
        {
            edge_s += step_s;
            edge_t += step_t;
            x_right++;
        }
        x_right--;

        /* Use the same barycentric depth/lighting as the previous version within the span, avoiding DDA approximation breaking coplanar blush details */
        edge_s = left_s;
        edge_t = left_t;
        for(int x = x_left; x <= x_right; x++)
        {
            int pix = row_base + x;
            int bary_b = edge_s >> area_shift;
            int bary_c = edge_t >> area_shift;
            int z = z_base + (dz_ab * bary_b + dz_ac * bary_c) / area_q;

            if(z > depth[pix])
            {
                int shade =
                    (shade_base + (ds_ab * bary_b + ds_ac * bary_c) / area_q + 8) >> 4;
                depth[pix] = (uint16_t)z;
                if(use_dither)
                {
                    shade = iclamp(shade + soft_dither[(y & 3) * 4 + (x & 3)], 0, 63);
                }
                out[pix] = color_ramp[shade >> ramp_shift];
            }
            edge_s += step_s;
            edge_t += step_t;
        }
    }
}

/*********************************************************************
 * @fn      raster_solid_flat
 *
 * @brief   No UV + flat lighting: the whole face uses a single lighting color.
 *
 * @param   tri - Triangle geometry info
 * @param   out - Output RGB565 strip buffer
 * @param   face - Face index
 * @param   color_ramp - Material color ramp
 * @param   ramp_shift - Lighting level shift
 *
 * @return  none
 */
static void raster_solid_flat(const RasterTri *tri, uint16_t *out, int face,
                              const uint16_t *color_ramp, int ramp_shift)
{
    int dz_ab = tri->vb->z - tri->va->z;
    int dz_ac = tri->vc->z - tri->va->z;
    int z_base = 20000 + tri->va->z;
    int area = tri->area;
    int area_q = tri->area_q;
    int area_shift = tri->area_shift;
    int step_s = tri->edge_s_step;
    int step_t = tri->edge_t_step;
    uint16_t color = color_ramp[face_shade[face] >> ramp_shift];

    for(int y = tri->y0; y <= tri->y1; y++)
    {
        int px = tri->x0 * 16 + tri->sample_ox - tri->va->x;
        int py = y * 16 + tri->sample_oy - tri->va->y;
        int edge_s = px * tri->ac_y - py * tri->ac_x;
        int edge_t = py * tri->ab_x - px * tri->ab_y;
        int x_left = tri->x0;
        int x_right;
        int row_base = (y - tri->top) * view_width;

        while(x_left <= tri->x1 &&
              (edge_s < 0 || edge_t < 0 || edge_s + edge_t > area))
        {
            edge_s += step_s;
            edge_t += step_t;
            x_left++;
        }
        x_right = x_left;
        while(x_right <= tri->x1 &&
              edge_s >= 0 && edge_t >= 0 && edge_s + edge_t <= area)
        {
            edge_s += step_s;
            edge_t += step_t;
            x_right++;
        }
        x_right--;

        edge_s = px * tri->ac_y - py * tri->ac_x;
        edge_t = py * tri->ab_x - px * tri->ab_y;
        edge_s += step_s * (x_left - tri->x0);
        edge_t += step_t * (x_left - tri->x0);

        for(int x = x_left; x <= x_right; x++)
        {
            int pix = row_base + x;
            int bary_b = edge_s >> area_shift;
            int bary_c = edge_t >> area_shift;
            int z = z_base + (dz_ab * bary_b + dz_ac * bary_c) / area_q;

            if(z > depth[pix])
            {
                depth[pix] = (uint16_t)z;
                out[pix] = color;
            }
            edge_s += step_s;
            edge_t += step_t;
        }
    }
}

/*********************************************************************
 * @fn      raster_textured
 *
 * @brief   General textured raster path with UV: barycentrically interpolate depth, lighting and UV, then sample the texture.
 *
 * @param   tri - Triangle geometry info
 * @param   out - Output RGB565 strip buffer
 * @param   face - Face index
 * @param   flat_lit - Non-zero uses face lighting
 * @param   use_dither - Non-zero enables soft-light dithering
 * @param   ramp_shift - Lighting level shift
 *
 * @return  none
 */
static void raster_textured(const RasterTri *tri, uint16_t *out, int face,
                            int flat_lit, int use_dither, int ramp_shift)
{
    const uint8_t *uv = face_uvs + 6 * face;
    int dz_ab = tri->vb->z - tri->va->z;
    int dz_ac = tri->vc->z - tri->va->z;
    int ds_ab = tri->vb->shade - tri->va->shade;
    int ds_ac = tri->vc->shade - tri->va->shade;
    int z_base = 20000 + tri->va->z;
    int shade_base = tri->va->shade;
    int area = tri->area;
    int area_q = tri->area_q;
    int area_shift = tri->area_shift;
    int step_s = tri->edge_s_step;
    int step_t = tri->edge_t_step;
    int uv_b = tri->uv_b;
    int uv_c = tri->uv_c;

    for(int y = tri->y0; y <= tri->y1; y++)
    {
        int px = tri->x0 * 16 + tri->sample_ox - tri->va->x;
        int py = y * 16 + tri->sample_oy - tri->va->y;
        int edge_s = px * tri->ac_y - py * tri->ac_x;
        int edge_t = py * tri->ab_x - px * tri->ab_y;
        int row_base = (y - tri->top) * view_width;

        for(int x = tri->x0; x <= tri->x1; x++)
        {
            int pix = row_base + x;

            if(edge_s >= 0 && edge_t >= 0 && edge_s + edge_t <= area)
            {
                int bary_b = edge_s >> area_shift;
                int bary_c = edge_t >> area_shift;
                int z = z_base + (dz_ab * bary_b + dz_ac * bary_c) / area_q;

                if(z > depth[pix])
                {
                    int shade;
                    int bary_a;
                    int tex_x;
                    int tex_y;
                    int texel;

                    depth[pix] = (uint16_t)z;
                    if(flat_lit)
                    {
                        shade = face_shade[face];
                    }
                    else
                    {
                        shade =
                            (shade_base + (ds_ab * bary_b + ds_ac * bary_c) / area_q + 8) >> 4;
                    }
                    if(use_dither)
                    {
                        shade = iclamp(shade + soft_dither[(y & 3) * 4 + (x & 3)], 0, 63);
                    }

                    bary_a = area_q - bary_b - bary_c;
                    tex_x = (uv[0] * bary_a + uv[uv_b] * bary_b + uv[uv_c] * bary_c +
                             area_q / 2) /
                            area_q;
                    tex_y = (uv[1] * bary_a + uv[uv_b + 1] * bary_b + uv[uv_c + 1] * bary_c +
                             area_q / 2) /
                            area_q;
                    texel = tex_y * 256 + tex_x;
                    if(texel_bytes > 1)
                    {
                        out[pix] = direct_pixel(texel, shade);
                    }
                    else
                    {
                        const uint16_t *tex_ramp =
                            palette + ((unsigned)atlas[texel] << ramp_bits);
                        out[pix] = tex_ramp[shade >> ramp_shift];
                    }
                }
            }
            edge_s += step_s;
            edge_t += step_t;
        }
    }
}

/*********************************************************************
 * @fn      raster_face
 *
 * @brief   Rasterize one triangle into the current strip; vertex coordinates are Q4, non-UV uses scanline paths and textured uses the general path.
 *
 * @param   top - Current strip top viewport row
 * @param   out - Output RGB565 strip buffer
 * @param   face_bytes - Raw 10-byte face data
 * @param   face - Face index
 * @param   sample_ox - Subpixel sample offset X (Q4)
 * @param   sample_oy - Subpixel sample offset Y (Q4)
 *
 * @return  none
 */
static void raster_face(int top, uint16_t *out, const uint8_t *face_bytes,
                        int face, int sample_ox, int sample_oy)
{
    RasterTri tri;
    int material;
    int flat_lit;
    int use_dither;
    int ramp_shift;
    const uint16_t *color_ramp;

    if(!raster_setup(&tri, top, face_bytes, sample_ox, sample_oy))
    {
        return;
    }

    material = face_bytes[9];
    flat_lit = (model_flags & MESH_FLAG_FLAT) != 0;
    use_dither = (model_flags & MESH_FLAG_SOFT) && !flat_lit &&
                 (atlas || !(materials[4 * material + 3] & 3));
    ramp_shift = 6 - ramp_bits;
    color_ramp = palette + ((unsigned)material << ramp_bits);

    if(face_uvs)
    {
        raster_textured(&tri, out, face, flat_lit, use_dither, ramp_shift);
        return;
    }
    if(flat_lit)
    {
        raster_solid_flat(&tri, out, face, color_ramp, ramp_shift);
        return;
    }
    raster_solid_gouraud(&tri, out, face, color_ramp, ramp_shift, use_dither);
}

/*********************************************************************
 * @fn      unpack
 *
 * @brief   Split RGB565 into a wide integer with three channels for averaging-filter accumulation.
 *
 * @param   c - RGB565 color
 *
 * @return  Packed three-channel value (low 10 bits per channel hold the valid bits)
 */
static inline uint32_t unpack(uint16_t c)
{
    return (c & 31u) | ((uint32_t)(c & 2016u) << 5) | ((uint32_t)(c & 63488u) << 9);
}

/*********************************************************************
 * @fn      average
 *
 * @brief   Divide each accumulated channel by 9 and recombine into RGB565.
 *
 * @param   v - Three-channel accumulated value packed by unpack
 *
 * @return  RGB565 color
 */
static inline uint16_t average(uint32_t v)
{
    return (uint16_t)(((v & 1023) / 9) | ((((v >> 10) & 1023) / 9) << 5) | (((v >> 20) / 9) << 11));
}

/*********************************************************************
 * @fn      half_mix
 *
 * @brief   Per-channel midpoint blend of two RGB565 colors.
 *
 * @param   a - Color a
 * @param   b - Color b
 *
 * @return  Blended RGB565 color
 */
static inline uint16_t half_mix(uint16_t a, uint16_t b)
{
    return (a & b) + (((a ^ b) & 0xf7deu) >> 1);
}

/*********************************************************************
 * @fn      luma
 *
 * @brief   Estimate RGB565 luminance (weighted sum).
 *
 * @param   c - RGB565 color
 *
 * @return  Luminance value
 */
static inline int luma(uint16_t c)
{
    return 2 * (c >> 11) + 3 * ((c >> 5) & 63) + (c & 31);
}

/*********************************************************************
 * @fn      smooth_edge
 *
 * @brief   Blend only corners that have high-contrast neighbors on both sides, preserving horizontal/vertical edges and isolated details.
 *
 * @param   p - Current pixel pointer
 * @param   x - Viewport column
 *
 * @return  Blended RGB565 color
 */
static inline uint16_t smooth_edge(const uint16_t *p, int x)
{
    uint16_t c = *p;
    if(x == 0 || x == view_width - 1)
    {
        return c;
    }
    uint16_t a = p[-1], b = p[1], d = p[-view_width], e = p[view_width];
    if((a == c && b == c) || (d == c && e == c))
    {
        return c;
    }
    int y = luma(c), l = luma(a) - y, r = luma(b) - y, u = luma(d) - y, v = luma(e) - y;
    if((__builtin_abs(l) > 35) == (__builtin_abs(r) > 35) ||
       (__builtin_abs(u) > 35) == (__builtin_abs(v) > 35))
    {
        return c;
    }
    int left = __builtin_abs(l) > 35, up = __builtin_abs(u) > 35;
    int h = r;
    if(left)
    {
        h = l;
    }
    int k = v;
    if(up)
    {
        k = u;
    }
    if((h < 0) != (k < 0))
    {
        return c;
    }
    uint16_t horizontal = b;
    if(left)
    {
        horizontal = a;
    }
    uint16_t vertical = e;
    if(up)
    {
        vertical = d;
    }
    return half_mix(c, half_mix(c, half_mix(horizontal, vertical)));
}

/*********************************************************************
 * @fn      put_pixel
 *
 * @brief   Write or accumulate a pixel: pass=0 writes directly; pass>0 averages equally with existing samples (2x/4x SSAA).
 *
 * @param   dst - Destination pixel pointer
 * @param   c - Color to write
 * @param   pass - SSAA pass index
 *
 * @return  none
 */
static inline void put_pixel(uint16_t *dst, uint16_t c, int pass)
{
    if(pass <= 0)
    {
        *dst = c;
        return;
    }
    int n = pass + 1;
    int r = ((*dst >> 11) * pass + (c >> 11)) / n;
    int g = (((*dst >> 5) & 63) * pass + ((c >> 5) & 63)) / n;
    int b = ((*dst & 31) * pass + (c & 31)) / n;
    *dst = (uint16_t)((r << 11) | (g << 5) | b);
}

/*********************************************************************
 * @fn      apply_glass_glow
 *
 * @brief   Glass glow: separable 9x9 blur plus edge smoothing; reuses the depth buffer,
 *          expanding HALO on both strip edges to prevent seams.
 *
 * @param   out - Output RGB565 strip buffer
 * @param   blend - SSAA blend pass (0 writes directly)
 * @param   top - Strip top viewport row
 * @param   background - Background fill callback, may be NULL
 * @param   context - Background callback context
 *
 * @return  none
 */
static void apply_glass_glow(uint16_t *out, int blend, int top, MeshFill background, void *context)
{
    /* Blur only the object; save the covered row before writing back to depth */
    static uint16_t row[MESH_MAX_WIDTH];
    static uint8_t covered[MESH_MAX_WIDTH * TILE_ROWS / 8];
    if(background && (aa_flags & MESH_FLAG_EDGE))
    {
        for(int i = 0; i < view_width * TILE_ROWS; i += 8)
        {
            unsigned mask = 0;
            for(int j = 0; j < 8; j++)
            {
                if(depth[i + j])
                {
                    mask |= 1u << j;
                }
            }
            covered[i / 8] = (uint8_t)mask;
        }
    }
    for(int y = 0; y < TILE_ROWS; y++)
    {
        int p = y * view_width;
        if(background)
        {
            background(context, 0, top + y - HALO, row, view_width);
            for(int i = 0; i < view_width; i++)
            {
                if(depth[p + i])
                {
                    row[i] = tile[p + i];
                }
            }
        }
        uint32_t sum = 0;
        for(int i = 0; i < HALO && i < view_width; i++)
        {
            sum += unpack(tile[p + i]);
        }
        for(int x = 0; x < view_width; x++)
        {
            if(x + HALO < view_width)
            {
                sum += unpack(tile[p + x + HALO]);
            }
            if(x > HALO)
            {
                sum -= unpack(tile[p + x - HALO - 1]);
            }
            depth[p + x] = average(sum);
        }
        if(background)
        {
            for(int i = 0; i < view_width; i++)
            {
                tile[p + i] = row[i];
            }
        }
    }
    for(int x = 0; x < view_width; x++)
    {
        uint32_t sum = 0;
        for(int y = 0; y < 2 * HALO; y++)
        {
            sum += unpack(depth[x + y * view_width]);
        }
        for(int y = 0; y < MESH_ROWS; y++)
        {
            int i = x + y * view_width;
            sum += unpack(depth[i + 2 * HALO * view_width]);
            const uint16_t *p = tile + i + HALO * view_width;
            int at = i + HALO * view_width;
            int filter = (aa_flags & MESH_FLAG_EDGE) && (!background || (covered[at / 8] & (1u << (at & 7))));
            uint16_t c;
            if(filter)
            {
                c = smooth_edge(p, x);
            }
            else
            {
                c = *p;
            }
            uint16_t l = average(sum);
            sum -= unpack(depth[i]);
            int shift = 1;
            if((c >> 11) > 20 || ((c >> 5) & 63) > 41)
            {
                shift = 2;
            }
            int r = imin(31, (c >> 11) + ((l >> 11) >> shift));
            int g = imin(63, ((c >> 5) & 63) + (((l >> 5) & 63) >> shift));
            int b = imin(31, (c & 31) + ((l & 31) >> shift));
            put_pixel(out + i, (uint16_t)(r * 2048 + g * 32 + b), blend);
        }
    }
}

/*********************************************************************
 * @fn      mesh_layer
 *
 * @brief   Rasterize a MESH_ROWS-high strip, writing into dst from viewport row y.
 *
 * @param   y - Strip top viewport row
 * @param   dst - Output RGB565 strip buffer
 * @param   background - Background fill callback, may be NULL
 * @param   context - Background callback context
 *
 * @return  none
 */
void mesh_layer(int y, uint16_t *dst, MeshFill background, void *context)
{
    int band = y / BAND_ROWS;
    int passes = 1;
    if(aa_flags & MESH_FLAG_SSAA4)
    {
        passes = 4;
    }
    else if(aa_flags & MESH_FLAG_SSAA)
    {
        passes = 2;
    }
    int count = view_width * (MESH_ROWS + 2 * edge_margin);
    int mask_words = (face_count + 63) / 64;
    int band_empty = 1;
    int x_lo = bounds_rect.x;
    int x_hi = bounds_rect.x + bounds_rect.width; /* exclusive */
    if(x_lo < 0)
    {
        x_lo = 0;
    }
    if(x_hi > view_width)
    {
        x_hi = view_width;
    }
    if(x_lo >= x_hi)
    {
        x_lo = 0;
        x_hi = view_width;
    }

    for(int k = 0; k < mask_words; k++)
    {
        if(strip_masks[band][k])
        {
            band_empty = 0;
            break;
        }
    }

    /* Empty strip falling in bounding-box top/bottom padding: fill background only, no SSAA/depth/stroke */
    if(band_empty)
    {
        for(int row = 0; row < MESH_ROWS; row++)
        {
            if(background)
            {
                background(context, 0, y + row, dst + row * view_width, view_width);
            }
            else
            {
                for(int i = 0; i < view_width; i++)
                {
                    dst[row * view_width + i] = 0;
                }
            }
        }
        return;
    }

    for(int pass = 0; pass < passes; pass++)
    {
        /* SSAA subpixels: 1x center; 2x diagonal; 4x 2x2 grid (Q4, 0..15 within a pixel) */
        int ox, oy;
        if(passes == 1)
        {
            ox = oy = 8;
        }
        else if(passes == 2)
        {
            if(pass)
            {
                ox = 12;
                oy = 11;
            }
            else
            {
                ox = 4;
                oy = 5;
            }
        }
        else
        {
            static const int ox4[4] = {4, 12, 4, 12};
            static const int oy4[4] = {4, 4, 12, 12};
            ox = ox4[pass];
            oy = oy4[pass];
        }
        uint16_t *pixels = dst;
        if(edge_margin || pass)
        {
            pixels = tile;
        }

        if(background && !bloom_active)
        {
            for(int i = 0; i < count; i++)
            {
                depth[i] = 0;
            }
            for(int j = 0; j < MESH_ROWS + 2 * edge_margin; j++)
            {
                background(context, 0, y + j - edge_margin, pixels + j * view_width, view_width);
            }
        }
        else
        {
            for(int i = 0; i < count; i++)
            {
                depth[i] = 0;
                pixels[i] = 0;
            }
        }

        for(int k = 0; k < mask_words; k++)
        {
            uint32_t mask = strip_masks[band][k];
            while(mask)
            {
                /* One mask bit covers two consecutive faces; face_shade high bit = hidden */
                int i = k * 64 + 2 * __builtin_ctz(mask);
                if(face_shade[i] < 128)
                {
                    raster_face(y - edge_margin, pixels, faces + 10 * i, i, ox, oy);
                }
                i++;
                if(i < face_count && face_shade[i] < 128)
                {
                    raster_face(y - edge_margin, pixels, faces + 10 * i, i, ox, oy);
                }
                mask &= mask - 1;
            }
        }
        if(bloom_active)
        {
            apply_glass_glow(dst, pass, y, background, context);
            continue;
        }
        if(edge_margin)
        {
            for(int row = 0; row < MESH_ROWS; row++)
            {
                /* Skip edge AA outside the content bounding box (still goes through put_pixel for SSAA blending) */
                for(int x = 0; x < x_lo; x++)
                {
                    int i = row * view_width + x;
                    put_pixel(dst + i, pixels[(row + edge_margin) * view_width + x], pass);
                }
                for(int x = x_lo; x < x_hi; x++)
                {
                    int i = row * view_width + x;
                    const uint16_t *d = depth + i + view_width;
                    const uint16_t *p = tile + i + view_width;
                    int filter = !background || *d || d[-view_width] || d[view_width] ||
                                 (x > 0 && d[-1]) || (x < view_width - 1 && d[1]);
                    uint16_t c = *p;
                    if(filter)
                    {
                        c = smooth_edge(p, x);
                    }
                    put_pixel(dst + i, c, pass);
                }
                for(int x = x_hi; x < view_width; x++)
                {
                    int i = row * view_width + x;
                    put_pixel(dst + i, pixels[(row + edge_margin) * view_width + x], pass);
                }
            }
        }
        else if(pass)
        {
            for(int i = 0; i < view_width * MESH_ROWS; i++)
            {
                put_pixel(dst + i, pixels[i], 1);
            }
        }
    }
}

/*********************************************************************
 * @fn      mesh_strip
 *
 * @brief   Convenience strip on a black background, output as big-endian RGB565 (for legacy callers).
 *
 * @param   y - Strip top viewport row
 * @param   out - Output RGB565 strip buffer
 *
 * @return  none
 */
void mesh_strip(int y, uint16_t *out)
{
    mesh_layer(y, out, 0, 0);
    for(int i = 0; i < view_width * MESH_ROWS; i++)
    {
        out[i] = __builtin_bswap16(out[i]);
    }
}
