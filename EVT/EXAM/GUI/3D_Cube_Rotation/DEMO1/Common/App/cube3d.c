/********************************** (C) COPYRIGHT *******************************
* File Name          : cube3d.c
* Author             : WCH
* Version            : V1.0.0
* Date               : 2026/12/29
* Description        : Fixed point 3D textured cube renderer for the ST7789 panel.
*********************************************************************************
* Copyright (c) 2021 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#include "cube3d.h"
#include "LCD.h"
#include "cube_sin_table.h"
#include "cube_textures.h"
#include "system_ch32h417.h"
#include <stdio.h>
#include <string.h>



typedef char cube_sin_table_size_check[
    (sizeof(cube_sin_q15) / sizeof(cube_sin_q15[0]) == 1024U) ? 1 : -1];

#define CUBE_BAND_H         16U
#define CUBE_BAND_MIN_H     15U  /* rows in the shorter tail bands */
#define CUBE_BAND_COUNT     ((LCD_H + CUBE_BAND_H - 1U) / CUBE_BAND_H)
#define CUBE_BAND_EXTRA     (LCD_H - CUBE_BAND_COUNT * CUBE_BAND_MIN_H)
#define CUBE_BAND_PIXELS    (LCD_W * CUBE_BAND_H)      /* max band pixels */

/*********************************************************************
 * @fn      cube_band_y0
 *
 * @brief   Return the first scanline of a render band.
 *
 * @param   band - band index
 *
 * @return  first row index
 */
static inline uint32_t cube_band_y0(uint32_t band)
{
    return band * CUBE_BAND_MIN_H + ((band < CUBE_BAND_EXTRA) ? band : CUBE_BAND_EXTRA);
}

/*********************************************************************
 * @fn      cube_band_rows
 *
 * @brief   Return the number of scanlines in a render band.
 *
 * @param   band - band index
 *
 * @return  row count
 */
static inline uint32_t cube_band_rows(uint32_t band)
{
    return CUBE_BAND_MIN_H + ((band < CUBE_BAND_EXTRA) ? 1U : 0U);
}

#define CUBE_S              1024    /* cube half edge, Q10 (1.0) */
#define CUBE_CAM_D          4500    /* camera distance, Q10 */
#define CUBE_FOCAL          195     /* focal length, pixels (larger cube view) */
#define CUBE_CX             (LCD_W / 2)         /* visible centre x, pixels */
#define CUBE_CY             ((LCD_H - 1) / 2)   /* visible centre y, pixels */
#define CUBE_DEG(d)         ((int32_t)((d) * 182))

#define CUBE_VEL_MAX_Q16    (28L << 16) /* clamp fling speed          */
#define CUBE_FRICTION_Q15   31850L      /* velocity * ~0.972 per frame */
#define CUBE_VEL_LIN_Q16    32L         /* constant bleed per coast frame
                                         * (0.0005 px/frame^2)        */
#define CUBE_VEL_STOP_Q16   1024L       /* release jitter deadband
                                         * (~0.016 px/frame)          */
#define CUBE_DRAG_CLAMP     32          /* max drag delta counted per frame */
#define CUBE_HOLD_STILL     6U

/* View-space light vectors, Q15, derived from CUBE_LIGHT_POS in cube3d_init. */
static int32_t cube_light_x, cube_light_y, cube_light_z;
static int32_t cube_half_x, cube_half_y, cube_half_z;
static int32_t cube_fill_x, cube_fill_y, cube_fill_z;

/* WCH GUI texture set lighting constants. */
#define CUBE_AMB_R          7000    /* ~0.21, cool shadow */
#define CUBE_AMB_G          8000    /* ~0.24 */
#define CUBE_AMB_B          9400    /* ~0.29 */
#define CUBE_DIF_R          23200   /* ~0.71, warm key light */
#define CUBE_DIF_G          22500   /* ~0.69 */
#define CUBE_DIF_B          21300   /* ~0.65 */
#define CUBE_FIL_R          3200    /* ~0.10, cool fill from lower right */
#define CUBE_FIL_G          3900    /* ~0.12 */
#define CUBE_FIL_B          4700    /* ~0.14 */
#define CUBE_SPE_R          14500   /* ~0.44, warm glint, exponent 16 */
#define CUBE_SPE_G          13500   /* ~0.41 */
#define CUBE_SPE_B          12500   /* ~0.38 */
#define CUBE_FRE_R          2300    /* grazing sheen gain, red */
#define CUBE_FRE_G          3500    /* grazing sheen gain, green */
#define CUBE_FRE_B          5200    /* grazing sheen gain, blue */
#define CUBE_SHADE_MAX      46000   /* < 1.5, keeps LUT multiply in int32 */
#define CUBE_DEPTH_GAIN     3       /* Q10 depth -> Q15 shade, ~9% at 1 cube */
#define CUBE_OUTLINE_SHADE_MIN 13000

#define CUBE_BEVEL_W        4U
#define CUBE_BEVEL_T8_SHIFT 10U  
#if CUBE_BEVEL_ENABLE
static uint8_t cube_bevel_on = 1U;

#define CUBE_BEV_W_MAX      40   
#define CUBE_BEV_DARK_MAX   (-28)  
#define CUBE_BEV_SUBTLE_Q8  104U

static uint8_t cube_bev_prof[256];
#endif

#define CUBE_EXPOSURE_Q15   29100L

#define CUBE_RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | \
                             (((g) & 0xFC) << 3) | \
                             (((b) & 0xF8) >> 3)))
#define CUBE_BG_COLOR        CUBE_RGB565(6U, 10U, 20U) 

static const int16_t cube_v[8][3] = {
    {-CUBE_S, -CUBE_S, -CUBE_S},
    { CUBE_S, -CUBE_S, -CUBE_S},
    { CUBE_S,  CUBE_S, -CUBE_S},
    {-CUBE_S,  CUBE_S, -CUBE_S},
    {-CUBE_S, -CUBE_S,  CUBE_S},
    { CUBE_S, -CUBE_S,  CUBE_S},
    { CUBE_S,  CUBE_S,  CUBE_S},
    {-CUBE_S,  CUBE_S,  CUBE_S},
};

typedef struct
{
    uint8_t v[4];      
    int8_t  nx, ny, nz;  
    uint8_t tex;       
} cube_face_t;

static const cube_face_t cube_faces[6] = {
    {{4, 5, 6, 7},  0,  0,  1, 5}, /* +Z slot 5 */
    {{1, 0, 3, 2},  0,  0, -1, 3}, /* -Z slot 3 */
    {{5, 1, 2, 6},  1,  0,  0, 0}, /* +X slot 0 */
    {{0, 4, 7, 3}, -1,  0,  0, 4}, /* -X slot 4 */
    {{7, 6, 2, 3},  0,  1,  0, 2}, /* +Y slot 2 */
    {{0, 1, 5, 4},  0, -1,  0, 1}, /* -Y slot 1 */
};

static const uint16_t *const cube_textures[6] = {
    cube_tex_blue,      /* slot 0: +X face */
    cube_tex_cyan,      /* slot 1: -Y face */
    cube_tex_green,     /* slot 2: +Y face */
    cube_tex_origin,    /* slot 3: -Z face */
    cube_tex_purple,    /* slot 4: -X face */
    cube_tex_yellow,    /* slot 5: +Z face */
};

static const int32_t cube_uv_u[6][4] = {
    {65535, 0, 0, 65535}, /* +Z */
    {65535, 0, 0, 65535}, /* -Z */
    {65535, 0, 0, 65535}, /* +X */
    {65535, 0, 0, 65535}, /* -X */
    {0, 65535, 65535, 0}, /* +Y */
    {65535, 0, 0, 65535}, /* -Y */
};
static const int32_t cube_uv_v[6][4] = {
    {65535, 65535, 0, 0}, /* +Z */
    {65535, 65535, 0, 0}, /* -Z */
    {65535, 65535, 0, 0}, /* +X */
    {65535, 65535, 0, 0}, /* -X */
    {0, 0, 65535, 65535}, /* +Y */
    {65535, 65535, 0, 0}, /* -Y */
};

#define CUBE_MAX_VISIBLE    3U  

static int32_t  cube_rot[3][3];                 /* Q15 object -> view */
static uint8_t  cube_first_frame;               /* 1 before the first frame is prepared */

static int32_t  drag_vx, drag_vy;
static int32_t  spin_vx, spin_vy;
static int32_t  spin_acc_x, spin_acc_y;
static uint8_t  drag_still;
#if CUBE_IDLE_SPIN_ENABLE
static uint8_t  cube_touch_down;
static uint32_t idle_frames;
#endif

#define CUBE_BAND_BUFS      4U
static uint16_t band_buf[CUBE_BAND_BUFS][CUBE_BAND_PIXELS] __attribute__((aligned(4)));
typedef char cube_band_buf_size_check[(sizeof(band_buf) ==
    (CUBE_BAND_BUFS * CUBE_BAND_PIXELS * sizeof(uint16_t))) ? 1 : -1];
typedef char cube_band_pixel_fit_check[(CUBE_BAND_PIXELS >= (LCD_W * CUBE_BAND_H)) ? 1 : -1];

static uint32_t pipe_send;      /* next job index to arm                */
static uint32_t pipe_prod;      /* next job index to render             */
static uint8_t  pipe_dma;       /* a job DMA is currently active        */
static uint8_t  pipe_pump;      /* pump allowed (inside job pipeline)    */

typedef struct
{
    uint16_t band;
    int16_t  x0;
    int16_t  x1;
} cube_job_t;

static cube_job_t cube_jobs[CUBE_BAND_COUNT];
static uint32_t cube_job_count;
static uint8_t cube_full_refresh;
static uint8_t cube_bg_patch_dirty;
static uint8_t cube_last_sweep;
static uint32_t cube_frames_since_full;

#if CUBE_DEBUG_PIPELINE
#if defined(__riscv)
#ifdef Core_V3F
#define CUBE_PIPE_SYSTICK  SysTick0
#else
#define CUBE_PIPE_SYSTICK  SysTick1
#endif
#define CUBE_PIPE_NOW()  ((uint32_t)CUBE_PIPE_SYSTICK->CNT)
#else
#define CUBE_PIPE_NOW()  0U
#endif
static cube3d_pipe_stats_t pipe_stats;
static uint32_t pipe_dma_t0;
static uint8_t pipe_dma_timing;

/*********************************************************************
 * @fn      pipe_flush_start
 *
 * @brief   Start timing one screen flush DMA transfer.
 *
 * @return  none
 */
static inline void pipe_flush_start(void)
{
    pipe_dma_t0 = CUBE_PIPE_NOW();
    pipe_dma_timing = 1U;
}

/*********************************************************************
 * @fn      pipe_flush_stop
 *
 * @brief   Accumulate the elapsed time of the active screen flush DMA.
 *
 * @return  none
 */
static inline void pipe_flush_stop(void)
{
    if (pipe_dma_timing != 0U)
    {
        pipe_stats.flush_ticks += CUBE_PIPE_NOW() - pipe_dma_t0;
        pipe_dma_timing = 0U;
    }
}

/*********************************************************************
 * @fn      cube3d_pipe_stats_read
 *
 * @brief   Read or reset the pipeline timing statistics structure.
 *
 * @param   out - destination statistics structure
 * @param   reset - non-zero to clear statistics after copying
 *
 * @return  none
 */
void cube3d_pipe_stats_read(cube3d_pipe_stats_t *out, uint8_t reset)
{
    if (out != 0)
    {
        *out = pipe_stats;
    }
    if (reset != 0U)
    {
        pipe_stats.frames = 0U;
        pipe_stats.render_ticks = 0U;
        pipe_stats.flush_ticks = 0U;
    }
}

/*********************************************************************
 * @fn      pipe_print
 *
 * @brief   Print the collected frame pipeline statistics over the serial port.
 *
 * @param   s - pipeline statistics snapshot
 * @param   elapsed_ms - elapsed time for the statistics window in ms
 *
 * @return  none
 */
static void pipe_print(const cube3d_pipe_stats_t *s, uint32_t elapsed_ms)
{
    /* SysTick counts at HCLK (100 MHz), not at the V5F core clock (400 MHz). */
    uint32_t div = HCLKClock / 10000U;   /* ticks per 0.1 ms */
    uint32_t f = (s->frames != 0U) ? s->frames : 1U;
    uint32_t fps10 = (elapsed_ms != 0U) ? ((s->frames * 10000U) / elapsed_ms) : 0U;
    uint32_t r = (s->render_ticks / f) / div;
    uint32_t fl = (s->flush_ticks / f) / div;

    printf("FPS=%lu.%lu render=%lu.%lu ms flush=%lu.%lu ms\r\n",
           (unsigned long)(fps10 / 10U), (unsigned long)(fps10 % 10U),
           (unsigned long)(r / 10U), (unsigned long)(r % 10U),
           (unsigned long)(fl / 10U), (unsigned long)(fl % 10U));
}

/*********************************************************************
 * @fn      cube3d_pipe_stats_poll
 *
 * @brief   Print the collected pipeline statistics once every 500 ms.
 *
 * @return  none
 */
void cube3d_pipe_stats_poll(void)
{
    static uint32_t dbg_last;
    static uint8_t dbg_started;
    uint32_t now = CUBE_PIPE_NOW();
    uint32_t ticks_per_ms = HCLKClock / 1000U;  /* SysTick runs on HCLK */

    if (dbg_started == 0U)
    {
        dbg_started = 1U;
        dbg_last = now;
        return;
    }
    if ((ticks_per_ms != 0U) &&
        ((uint32_t)(now - dbg_last) >= (500U * ticks_per_ms)))
    {
        cube3d_pipe_stats_t st;
        uint32_t elapsed_ms = (now - dbg_last) / ticks_per_ms;

        if (elapsed_ms == 0U)
        {
            elapsed_ms = 1U;
        }
        cube3d_pipe_stats_read(&st, 1U);
        pipe_print(&st, elapsed_ms);
        dbg_last = now;
    }
}
#else
#define CUBE_PIPE_NOW()  0U
#define pipe_flush_start() ((void)0)
#define pipe_flush_stop() ((void)0)
#endif

/*********************************************************************
 * @fn      pipe_arm_job
 *
 * @brief   Start DMA transmission of one ready dirty rectangle job.
 *
 * @param   j - job index
 *
 * @return  none
 */
static inline void pipe_arm_job(uint32_t j)
{
    const cube_job_t *job = &cube_jobs[j];
    uint16_t *buf = band_buf[j % CUBE_BAND_BUFS];
    uint32_t rows = cube_band_rows(job->band);
    uint32_t w = (uint32_t)(job->x1 - job->x0);

    LCD_RectStreamStart((uint16_t)job->x0, (uint16_t)cube_band_y0(job->band),
                        (uint16_t)w, (uint16_t)rows, buf, w * rows);
    pipe_flush_start();
    pipe_dma = 1U;
}

/*********************************************************************
 * @fn      cube_dma_pump
 *
 * @brief   Poll DMA completion and arm the next ready job.
 *
 * @return  none
 */
static inline void cube_dma_pump(void)
{
    if ((pipe_pump == 0U) || (pipe_dma == 0U))
    {
        return;
    }
    if (LCD_RectStreamDone() != 0U)
    {
        pipe_flush_stop();
        pipe_dma = 0U;
        if (pipe_send < pipe_prod)
        {
            uint32_t j = pipe_send++;

            pipe_arm_job(j);
        }
    }
}

static int16_t  proj_x[8];                      /* projected x, pixels */
static int16_t  proj_y[8];                      /* projected y, pixels */
static int32_t  proj_x4[8];                     /* projected x, Q12.4 px */
static int32_t  proj_y4[8];                     /* projected y, Q12.4 px */
static int32_t  proj_depth[8];                  /* view z + D, Q10 */
static int32_t  view_x[8];                      /* view space x, Q10 */
static int32_t  view_y[8];                      /* view space y, Q10 */

static uint8_t  vis_face[CUBE_MAX_VISIBLE];    /* visible face index by slot */
static uint32_t vis_count;                     /* number of visible faces */

typedef struct
{
    uint8_t valid;      /* 0 for horizontal edges (skipped) */
    int16_t ya, yb;     /* screen y range, ya < yb */
    int32_t xa16;       /* x at ya, Q16.16 pixels */
    int32_t sx;         /* dx / dy, Q16.16 per row */
    int32_t ssu;        /* d(u/z) / dy, Q16.24 units per row */
    int32_t ssv;        /* d(v/z) / dy, Q16.24 units per row */
    int32_t ssw;        /* d(1/z) / dy, Q16.24 units per row */
    int32_t su0, sv0, sw0; /* u/z, v/z, 1/z at ya, Q16.16 */
} cube_edge_t;

static cube_edge_t vis_edge[CUBE_MAX_VISIBLE][4];    /* projected edges */
static const uint16_t *vis_tex[CUBE_MAX_VISIBLE];     /* texture base pointer */
static const uint16_t *vis_tex_ram[CUBE_MAX_VISIBLE]; /* mip 0..6 copy in DTCM */

#define CUBE_TEX_RAM_BASE    (CUBE_TEX_STRIDE0 + 1U)
typedef char cube_tex_ram_fit_check[
    ((CUBE_TEX_PIXELS > CUBE_TEX_RAM_BASE) &&
     ((uint32_t)CUBE_TEX_W * CUBE_TEX_STRIDE0 <=
      (CUBE_TEX_PIXELS - CUBE_TEX_RAM_BASE))) ? 1 : -1];

static uint16_t vis_rlut[CUBE_MAX_VISIBLE][32];       /* red shade LUT, Q8 code */
static uint16_t vis_glut[CUBE_MAX_VISIBLE][64];       /* green shade LUT, Q8 code */
static uint16_t vis_blut[CUBE_MAX_VISIBLE][32];       /* blue shade LUT, Q8 code */

static const uint8_t cube_bayer16[16][16] = {
    { 90, 240, 128,  92, 253,  26, 223,  44,  86, 211, 109, 147,  70, 182, 113, 153},
    {206,  49, 193,   6, 140, 175,  82, 192, 142,  40, 251,   5, 217,  41, 237,  11},
    {102, 174,  81, 233, 117,  67, 212,  10, 112, 186,  80, 169, 107, 144,  79, 164},
    {249,  20, 137,  43, 204,  24, 136, 246, 159,  29, 199,  47, 232,  19, 215,  45},
    {125,  64, 216, 166,  83, 181, 106,  36,  73, 234, 121, 150,  87, 168, 119, 180},
    {224, 161, 101,  13, 250,  58, 205, 126, 179,  98,   8, 220,  34, 247,  62,   3},
    { 88,  31, 235, 131,  95, 158,   2, 239,  53, 198, 129,  60, 190, 135, 114, 196},
    {139, 187,  72, 201,  51, 222, 134,  75, 173,  28, 230, 160,  91,  16, 226,  38},
    {255,  56, 154,  21, 170, 116,  32, 228, 103, 151,  74,  37, 242, 176, 130, 100},
    {  9, 120, 208,  94, 248,  59, 191, 141,  14, 254, 122, 202, 104,  33,  65, 200},
    {155, 231,  63, 146,   7, 210, 123,  68, 207,  55, 188,   4, 138, 213, 167,  85},
    { 42, 133,  27, 189, 110, 163,  25, 177,  99, 162, 115,  69, 238,  77,  18, 243},
    {197,  96, 225,  76, 244,  66, 218,  52, 245,  17, 221, 178,  35, 127, 185, 105},
    {  1, 171,  46, 156,  15, 143, 108, 184,  71, 149,  50, 118, 157, 209,  48, 148},
    {229,  84, 219, 111, 214,  54, 236,   0, 124, 227,  89, 241,  12,  93, 252,  78},
    { 39, 145,  23, 183,  61, 165,  97, 152, 195,  22, 172,  57, 203, 132,  30, 194},
};
static uint32_t cube_dith32[16][16];                  /* replicated Bayer th|th<<16 */
#define CUBE_DITH_ROW(y)  (cube_dith32[(uint32_t)(y) & 15U])
static uint16_t vis_white_dith[CUBE_MAX_VISIBLE][256]; /* white dither table */

typedef struct
{
    int32_t ax, ay;      /* d(su_q8)/dx, d(su_q8)/dy */
    int32_t bx, by;      /* d(sv_q8)/dx, d(sv_q8)/dy */
    int32_t cx, cy;      /* d(sw_q8)/dx, d(sw_q8)/dy */
    int32_t x0, y0;      /* reference corner (projected pixels) */
    int32_t su0, sv0, sw0; /* Q8 values at (x0, y0) */
    uint8_t valid;
} cube_map_t;

static cube_map_t vis_map[CUBE_MAX_VISIBLE];   /* AA texture coordinate map */
static uint8_t vis_aa[CUBE_MAX_VISIBLE][4];    /* edge is silhouette */

typedef struct
{
    int32_t xa, ya, xb, yb;   /* Q12.4 screen endpoints */
    int32_t ex, ey;           /* edge vector, Q12.4 */
    int32_t adx, ady;         /* |ex|, |ey| */
    int32_t len, len2, recip; /* Q4 length, Q8 length^2, Q24 2^24/len */
    int32_t sign;
    int32_t rim;              /* rim tint weight (0 with bevel off) */
    uint32_t k;               /* visible face slot */
} cube_aa_line_t;

typedef struct
{
    int32_t xa, ya, xb, yb;
    int32_t ex, ey;
    int32_t adx, ady;
    int32_t len, len2, recip;
    int32_t sign_a;
    uint32_t ka, kb, ea, eb;
} cube_seam_line_t;

static cube_aa_line_t   aa_lines[24];       
static uint32_t         aa_line_n;          
static cube_seam_line_t seam_lines[12];
static uint32_t         seam_line_n;

#if CUBE_OUTLINE_ENABLE
#define CUBE_OUTLINE_EDGES 12U
typedef struct
{
    uint8_t valid;
    int32_t xa, ya, xb, yb;
    int32_t ex, ey;
    int32_t adx, ady;
    int32_t len, len2, recip;
    int32_t gray;
    int32_t alpha;
} cube_outline_edge_t;

static cube_outline_edge_t outline_lines[CUBE_OUTLINE_EDGES];
static uint16_t outline_alpha[CUBE_OUTLINE_EDGES];
static uint16_t outline_gray[CUBE_OUTLINE_EDGES];
static const uint8_t cube_edge_v[CUBE_OUTLINE_EDGES][2] = {
    {0, 1}, {1, 2}, {2, 3}, {3, 0},
    {4, 5}, {5, 6}, {6, 7}, {7, 4},
    {0, 4}, {1, 5}, {2, 6}, {3, 7},
};
static const uint8_t cube_edge_f[CUBE_OUTLINE_EDGES][2] = {
    {1, 5}, {1, 2}, {1, 4}, {1, 3},
    {0, 5}, {0, 2}, {0, 4}, {0, 3},
    {3, 5}, {2, 5}, {2, 4}, {3, 4},
};
#endif
static uint8_t face_vis[6];                 
static uint8_t face_adj[6][4];              
static uint8_t face_adj_edge[6][4];          
static uint8_t face_slot[6];                
static int32_t face_nx[6], face_ny[6], face_nz[6];

#if CUBE_BEVEL_ENABLE
typedef struct
{
    int32_t ymin, ymax;
    int32_t x0;           /* x at ymin */
    int32_t slope;        /* dx/dy, Q16 */
    uint8_t valid;
} cube_line_t;

typedef struct
{
    int32_t xa4, ya4;    
    int32_t nx16, ny16;  
    int32_t dconst;      
    int32_t ymin, ymax;  
    cube_line_t line[4]; 
    uint8_t valid;
} cube_bevel_t;

static cube_bevel_t vis_bevel[CUBE_MAX_VISIBLE][4]; 
#endif
static int32_t vis_shade[CUBE_MAX_VISIBLE];         

static int32_t vis_sg[CUBE_MAX_VISIBLE];

static int32_t vis_er[CUBE_MAX_VISIBLE], vis_eg[CUBE_MAX_VISIBLE], vis_eb[CUBE_MAX_VISIBLE];
#if CUBE_BEVEL_ENABLE
static int8_t bevel_acc[CUBE_BAND_H * LCD_W] __attribute__((aligned(4)));

static int16_t  vis_bev_scale[CUBE_MAX_VISIBLE][4][16];
#endif

static uint16_t bg_phase;                      /* 0..65535 per full turn */

#define CUBE_INV_TAB_SIZE   2048U
static uint16_t cube_inv_tab[CUBE_INV_TAB_SIZE];
#define CUBE_SW_INV_N       1600U
static uint32_t cube_sw_inv[CUBE_SW_INV_N];

#define BG_PHASE_SPEED      40    
#define BG_FLAT_RGB565      0x0021U

static uint16_t bg_flat_row[LCD_W] __attribute__((aligned(4)));

#define BG_GRID_LUT_N       32U
#define BG_GRID_CHUNK_W     20U
#define BG_GRID_MAX_X       ((LCD_W + BG_GRID_CHUNK_W - 1U) / BG_GRID_CHUNK_W)
static uint8_t  bg_grid_row[LCD_H];           
static uint8_t  bg_grid_col[LCD_W];            
static uint8_t  bg_grid_xs[BG_GRID_MAX_X];    
static uint32_t bg_grid_nx;                    
static uint16_t bg_grid_lut[BG_GRID_LUT_N];    
static uint16_t bg_grid_h[64];                  
static uint16_t bg_grid_v[64];                 
static uint16_t bg_grid_i[64];                

static uint16_t bg_grid_chunk[64][BG_GRID_CHUNK_W] __attribute__((aligned(4)));
static uint16_t bg_grid_colval[64][BG_GRID_MAX_X] __attribute__((aligned(4)));
static uint8_t  bg_col_split[(LCD_W / 4U) + 1U];

static int16_t bg_skip_l[LCD_H];
static int16_t bg_skip_r[LCD_H];

static int16_t cube_span_l[LCD_H];
static int16_t cube_span_r[LCD_H];
static int16_t cube_cur_l[LCD_H];
static int16_t cube_cur_r[LCD_H];
static int16_t cube_prev_l[LCD_H];
static int16_t cube_prev_r[LCD_H];
#define CUBE_BG_PATCH_LEN   ((LCD_W > LCD_H) ? (LCD_W) : (LCD_H))
static uint16_t cube_bg_patch[CUBE_BG_PATCH_LEN] __attribute__((aligned(4)));
typedef char cube_bg_patch_fit_check[((CUBE_BG_PATCH_LEN >= LCD_W) && (CUBE_BG_PATCH_LEN >= LCD_H)) ? 1 : -1];
static uint8_t  cube_bg_col_need[LCD_H];

#if CUBE_BG_DOUBLE_TAP
#define BG_STYLE_HOLO        0U
#define BG_STYLE_NONE        1U
#define BG_STYLE_COUNT       2U
#define BG_NONE_RGB565       0x0000U   /* no background: solid black RGB565 */
static uint8_t bg_style;            /* active background style */
static uint8_t bg_style_pending;    /* requested style, applied in prepare */
#endif

/*********************************************************************
 * @fn      bg_row_segments
 *
 * @brief   Compute the visible left and right background spans of one scanline.
 *
 * @param   y - scanline index
 * @param   out_x1 - left visible span end
 * @param   out_x0 - right visible span start
 *
 * @return  none
 */
static inline void bg_row_segments(uint32_t y, uint32_t *out_x1, uint32_t *out_x0)
{
    int32_t l = (int32_t)bg_skip_l[y];
    int32_t rr = (int32_t)bg_skip_r[y];
    uint32_t x1, x0;

    if ((l <= 0) || (rr >= (int32_t)LCD_W) || (rr <= l))
    {
        x1 = LCD_W;
        x0 = LCD_W;
    }
    else
    {
        x1 = ((uint32_t)l + 3U) & ~3U;
        if (x1 > LCD_W) x1 = LCD_W;
        x0 = ((uint32_t)rr) & ~3U;
        if (x0 < x1) x0 = x1;
    }
    *out_x1 = x1;
    *out_x0 = x0;
}

/*********************************************************************
 * @fn      bg_tech_init
 *
 * @brief   Initialize the holo background palette and pixel lookup tables.
 *
 * @return  none
 */
static void bg_tech_init(void)
{
    uint32_t i, n = 0U;

    for (i = 0U; i < LCD_W; i++)
    {
        if (((i + 10U) % 20U) == 0U)
        {
            bg_grid_col[i] = 1U;
            bg_grid_xs[n] = (uint8_t)i;
            n++;
        }
        else
        {
            bg_grid_col[i] = 0U;
        }
    }
    bg_grid_nx = n;

    for (i = 0U; i < LCD_H; i++)
    {
        bg_grid_row[i] = ((i % 20U) == 10U) ? 1U : 0U;
    }

    for (i = 0U; i < BG_GRID_LUT_N; i++)
    {
        uint32_t r = 8U + ((88U - 8U) * i + 15U) / 31U;
        uint32_t g = 34U + ((228U - 34U) * i + 15U) / 31U;
        uint32_t b = 44U + ((244U - 44U) * i + 15U) / 31U;

        bg_grid_lut[i] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }

    for (i = 0U; i < 64U; i++)
    {
        int32_t dd = (int32_t)i - 32;
        uint32_t f;

        if (dd < 0) dd = -dd;
        f = (dd < 16) ? (uint32_t)(16 - dd) : 0U;
        f = (f * 3U) >> 1;                    
        bg_grid_h[i] = bg_grid_lut[f];        
        bg_grid_v[i] = bg_grid_lut[2U + f];   
        f = 8U + f;
        if (f > 31U) f = 31U;
        bg_grid_i[i] = bg_grid_lut[f];        
    }

    for (i = 0U; i < 64U; i++)
    {
        uint32_t j, k;

        for (j = 0U; j < BG_GRID_CHUNK_W; j++)
        {
            uint32_t q = (i + (j >> 2)) & 63U;

            bg_grid_chunk[i][j] = (j == 10U) ? bg_grid_i[q] : bg_grid_v[q];
        }
        for (k = 0U; k < bg_grid_nx; k++)
        {
            bg_grid_colval[i][k] =
                bg_grid_h[(i + (uint32_t)(bg_grid_xs[k] >> 2)) & 63U];
        }
    }
    for (i = 0U; i <= (LCD_W / 4U); i++)
    {
        uint32_t lim = i * 4U, cnt = 0U, k;

        for (k = 0U; k < bg_grid_nx; k++)
        {
            if ((uint32_t)bg_grid_xs[k] < lim) cnt++;
        }
        bg_col_split[i] = (uint8_t)cnt;
    }
    for (i = 0U; i < LCD_W; i++)
    {
        bg_flat_row[i] = (uint16_t)BG_FLAT_RGB565;
    }
}

/*********************************************************************
 * @fn      bg_copy16
 *
 * @brief   Copy 16-bit pixels (RVV when enabled, otherwise memcpy).
 *
 * @param   dst - destination buffer
 * @param   src - source buffer
 * @param   n - number of 16-bit pixels
 *
 * @return  none
 */
static __attribute__((always_inline)) inline void bg_copy16(
    uint16_t * restrict dst, const uint16_t * restrict src, uint32_t n)
    {
    if (n != 0U)
    {
        memcpy(dst, src, (size_t)n * sizeof(uint16_t));
    }
}

#if CUBE_BG_DOUBLE_TAP

/*********************************************************************
 * @fn      bg_none_pixel
 *
 * @brief   Return the no-background pixel color.
 *
 * @param   x - screen x coordinate
 * @param   y - screen y coordinate
 *
 * @return  RGB565 pixel color
 */
static inline uint16_t bg_none_pixel(uint32_t x, uint32_t y)
{
    (void)x;
    (void)y;
    return (uint16_t)BG_NONE_RGB565;
}

/*********************************************************************
 * @fn      bg_fill_none
 *
 * @brief   Fill a band with the no-background color.
 *
 * @param   dst - band destination buffer
 * @param   y0 - first row
 * @param   rows - row count
 *
 * @return  none
 */
static void bg_fill_none(uint16_t *dst, uint32_t y0, uint32_t rows)
{
    uint32_t pair = (uint32_t)BG_NONE_RGB565;
    uint32_t r;

    (void)y0;
    pair |= pair << 16;

    for (r = 0U; r < rows; r++)
    {
        uint32_t *p = (uint32_t *)(dst + r * LCD_W);
        uint32_t words = LCD_W >> 1;

        while (words-- > 0U)
        {
            *p++ = pair;
        }
    }
}
#endif

/*********************************************************************
 * @fn      bg_fill_band
 *
 * @brief   Render the complete background for one band.
 *
 * @param   dst - band destination buffer
 * @param   y0 - first row
 * @param   rows - row count
 *
 * @return  none
 */
static void bg_fill_band(uint16_t *dst, uint32_t y0, uint32_t rows)
{
    uint32_t sweep, r;

#if CUBE_BG_DOUBLE_TAP
    if(bg_style == BG_STYLE_NONE)
    {
        bg_fill_none(dst, y0, rows);
        return;
    }
#endif

    sweep = (uint32_t)(bg_phase >> 7) & 63U;

    for(r = 0U; r < rows; r++)
    {
        uint32_t y = y0 + r;
        uint16_t *restrict row = dst + r * LCD_W;
        uint32_t rowbase = ((y >> 1) + sweep) & 63U;

        if(bg_grid_row[y] != 0U)
        {
            uint32_t c;

            for(c = 0U; c < (LCD_W / BG_GRID_CHUNK_W); c++)
            {
                bg_copy16(row + c * BG_GRID_CHUNK_W,
                          &bg_grid_chunk[(rowbase + 5U * c) & 63U][0],
                          BG_GRID_CHUNK_W);
            }
        }
        else
        {
            const uint16_t *restrict src = &bg_flat_row[0];
            const uint16_t *restrict cv = &bg_grid_colval[rowbase][0];
            uint32_t x1, x0, k, k1, k0;

            bg_row_segments(y, &x1, &x0);
            if(x1 != 0U)
            {
                bg_copy16(row, src, x1);
            }
            if(x0 < LCD_W)
            {
                bg_copy16(row + x0, src + x0, LCD_W - x0);
            }
            k1 = (uint32_t)bg_col_split[x1 >> 2];
            k0 = (uint32_t)bg_col_split[x0 >> 2];
            for(k = 0U; k < k1; k++)
            {
                row[bg_grid_xs[k]] = cv[k];
            }
            for(k = k0; k < bg_grid_nx; k++)
            {
                row[bg_grid_xs[k]] = cv[k];
            }
        }
    }
}

/*********************************************************************
 * @fn      cube_bg_color_at
 *
 * @brief   Sample the background color at a screen coordinate.
 *
 * @param   x - screen x coordinate
 * @param   y - screen y coordinate
 *
 * @return  RGB565 background color
 */
static inline uint16_t cube_bg_color_at(int32_t x, int32_t y)
{
    uint32_t ux = (uint32_t)x;
    uint32_t uy = (uint32_t)y;

#if CUBE_BG_DOUBLE_TAP
    if (bg_style == BG_STYLE_NONE)
    {
        return bg_none_pixel(ux, uy);
    }
#endif
    if ((bg_grid_row[uy] != 0U) || (bg_grid_col[ux] != 0U))
    {
        uint32_t p = ((uy >> 1) + (ux >> 2) +
                      ((uint32_t)(bg_phase >> 7) & 63U)) & 63U;

        if (bg_grid_row[uy] != 0U)
        {
            return (bg_grid_col[ux] != 0U) ? bg_grid_i[p] : bg_grid_v[p];
        }
        return bg_grid_h[p];
    }
    return (uint16_t)BG_FLAT_RGB565;
}

/*********************************************************************
 * @fn      cube_bg_send_rect
 *
 * @brief   Send one packed background patch rectangle.
 *
 * @param   pixels - packed RGB565 pixels
 * @param   x - rectangle x
 * @param   y - rectangle y
 * @param   w - rectangle width
 * @param   h - rectangle height
 *
 * @return  none
 */
static void cube_bg_send_rect(const uint16_t *pixels,
                              uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    pipe_flush_start();
    LCD_RectStreamStart((uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h,
                        pixels, w * h);
    LCD_RectStreamWait();
    pipe_flush_stop();
}

/*********************************************************************
 * @fn      cube_send_bg_patches
 *
 * @brief   Update animated background grid rows and columns outside cube jobs.
 *
 * @return  none
 */
static void cube_send_bg_patches(void)
{
    uint32_t sweep = (uint32_t)(bg_phase >> 7) & 63U;
    int32_t y;
    uint32_t k, j;

    for (y = 0; y < (int32_t)LCD_H; y++)
    {
        if (bg_grid_row[y] != 0U)
        {
            uint32_t rowbase = (((uint32_t)y >> 1) + sweep) & 63U;
            uint32_t c;
            int32_t x0 = 0, x1 = 0;
            uint8_t covered = 0U;

            for (c = 0U; c < (LCD_W / BG_GRID_CHUNK_W); c++)
            {
                bg_copy16(cube_bg_patch + c * BG_GRID_CHUNK_W,
                          &bg_grid_chunk[(rowbase + 5U * c) & 63U][0],
                          BG_GRID_CHUNK_W);
            }

            for (j = 0U; j < cube_job_count; j++)
            {
                uint32_t b = cube_jobs[j].band;
                int32_t by0 = (int32_t)cube_band_y0(b);
                int32_t by1 = by0 + (int32_t)cube_band_rows(b) - 1;

                if ((y >= by0) && (y <= by1))
                {
                    x0 = (int32_t)cube_jobs[j].x0;
                    x1 = (int32_t)cube_jobs[j].x1;
                    covered = 1U;
                    break;
                }
            }

            if (covered == 0U)
            {
                cube_bg_send_rect(cube_bg_patch, 0U, (uint32_t)y,
                                  (uint32_t)LCD_W, 1U);
            }
            else
            {
                if (x0 > 0)
                {
                    cube_bg_send_rect(cube_bg_patch, 0U, (uint32_t)y,
                                      (uint32_t)x0, 1U);
                }
                if (x1 < (int32_t)LCD_W)
                {
                    cube_bg_send_rect(cube_bg_patch + x1, (uint32_t)x1,
                                      (uint32_t)y,
                                      (uint32_t)(LCD_W - x1), 1U);
                }
            }
        }
    }

    for (k = 0U; k < bg_grid_nx; k++)
    {
        uint32_t x = (uint32_t)bg_grid_xs[k];
        int32_t y0;

        for (y = 0; y < (int32_t)LCD_H; y++)
        {
            uint32_t p = (((uint32_t)y >> 1) + (x >> 2) + sweep) & 63U;

            cube_bg_patch[y] = (bg_grid_row[y] != 0U) ?
                               bg_grid_i[p] : bg_grid_h[p];
            cube_bg_col_need[y] = 1U;
        }
        for (j = 0U; j < cube_job_count; j++)
        {
            const cube_job_t *job = &cube_jobs[j];
            int32_t by0, by1;

            if ((x < (uint32_t)job->x0) || (x >= (uint32_t)job->x1))
            {
                continue;
            }
            by0 = (int32_t)cube_band_y0(job->band);
            by1 = by0 + (int32_t)cube_band_rows(job->band);

            for (y = by0; y < by1; y++)
            {
                cube_bg_col_need[y] = 0U;
            }
        }

        y0 = 0;
        while (y0 < (int32_t)LCD_H)
        {
            int32_t y1;

            while ((y0 < (int32_t)LCD_H) && (cube_bg_col_need[y0] == 0U))
            {
                y0++;
            }
            y1 = y0;
            while ((y1 < (int32_t)LCD_H) && (cube_bg_col_need[y1] != 0U))
            {
                y1++;
            }
            if (y1 > y0)
            {
                cube_bg_send_rect(&cube_bg_patch[y0], x, (uint32_t)y0,
                                  1U, (uint32_t)(y1 - y0));
            }
            y0 = y1;
        }
    }
}

/*********************************************************************
 * @fn      sin_table_q15
 *
 * @brief   Look up the Q15 sine table value for an angle.
 *
 * @param   angle - angle in 1/65536 turn units
 *
 * @return  Q15 sine value
 */
static inline int32_t sin_table_q15(uint32_t angle)
{
    uint32_t i = (angle >> 6) & 1023U;
    int32_t frac = (int32_t)(angle & 63U);
    int32_t s0 = (int32_t)cube_sin_q15[i];
    int32_t s1 = (int32_t)cube_sin_q15[(i + 1U) & 1023U];

    return s0 + (((s1 - s0) * frac + 32) >> 6);
}

/*********************************************************************
 * @fn      sin_q15
 *
 * @brief   Return the Q15 sine of an angle with quadrant folding.
 *
 * @param   angle - angle in 1/65536 turn units
 *
 * @return  Q15 sine value
 */
static inline int32_t sin_q15(uint32_t angle)
{
    return sin_table_q15(angle);
}

/*********************************************************************
 * @fn      cos_q15
 *
 * @brief   Return the Q15 cosine of an angle.
 *
 * @param   angle - angle in 1/65536 turn units
 *
 * @return  Q15 cosine value
 */
static inline int32_t cos_q15(uint32_t angle)
{
    return sin_table_q15(angle + 16384U);
}

/*********************************************************************
 * @fn      isqrt32
 *
 * @brief   Compute the integer square root of an unsigned 32-bit value.
 *
 * @param   x - input value
 *
 * @return  integer square root
 */
static uint32_t isqrt32(uint32_t x)
{
    uint32_t res = 0U;
    uint32_t bit = 1U << 30;

    while (bit > x)
    {
        bit >>= 2;
    }
    while (bit != 0U)
    {
        if (x >= (res + bit))
        {
            x -= res + bit;
            res = (res >> 1) + bit;
        }
        else
        {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

/*********************************************************************
 * @fn      cube_light_setup
 *
 * @brief   Configure light, highlight and fill directions from CUBE_LIGHT_POS.
 *
 * @return  none
 */
static void cube_light_setup(void)
{
    int32_t lx = 11500;
    int32_t ly = -18000;
    int32_t lz = -24900;
    int32_t fx = -17998;
    int32_t fy = 11453;
    int32_t fz = -24870;
    int64_t hx, hy, hz, hlen;

    switch (CUBE_LIGHT_POS)
    {
    case CUBE_LIGHT_POS_TOP_RIGHT:
        lx = -11500;
        ly = -18000;
        fx = 17998;
        fy = 11453;
        break;
    case CUBE_LIGHT_POS_BOTTOM_LEFT:
        lx = 11500;
        ly = 18000;
        fx = -17998;
        fy = -11453;
        break;
    case CUBE_LIGHT_POS_BOTTOM_RIGHT:
        lx = -11500;
        ly = 18000;
        fx = 17998;
        fy = -11453;
        break;
    case CUBE_LIGHT_POS_TOP:
        lx = 0;
        ly = -21361;
        fx = 0;
        fy = 21333;
        break;
    case CUBE_LIGHT_POS_BOTTOM:
        lx = 0;
        ly = 21361;
        fx = 0;
        fy = -21333;
        break;
    case CUBE_LIGHT_POS_LEFT:
        lx = 21361;
        ly = 0;
        fx = -21333;
        fy = 0;
        break;
    case CUBE_LIGHT_POS_RIGHT:
        lx = -21361;
        ly = 0;
        fx = 21333;
        fy = 0;
        break;
    case CUBE_LIGHT_POS_TOP_LEFT:
    default:
        break;
    }

    cube_light_x = lx;
    cube_light_y = ly;
    cube_light_z = lz;
    cube_fill_x = fx;
    cube_fill_y = fy;
    cube_fill_z = fz;

    hx = (int64_t)lx;
    hy = (int64_t)ly;
    hz = (int64_t)lz - 32768LL;
    hlen = (int64_t)isqrt32((uint32_t)(hx * hx + hy * hy + hz * hz));
    if (hlen <= 0)
    {
        hlen = 1;
    }
    cube_half_x = (int32_t)((hx * 32768LL) / hlen);
    cube_half_y = (int32_t)((hy * 32768LL) / hlen);
    cube_half_z = (int32_t)((hz * 32768LL) / hlen);
}

/*********************************************************************
 * @fn      mat_normalize_row
 *
 * @brief   Normalize one rotation matrix row to Q15 unit length.
 *
 * @param   r - row vector to normalize
 *
 * @return  none
 */
static void mat_normalize_row(int32_t *r)
{
    int64_t ss = (int64_t)r[0] * r[0] + (int64_t)r[1] * r[1] +
                 (int64_t)r[2] * r[2];
    uint32_t root;
    int32_t i;

    if (ss <= 0)
    {
        return;
    }
    if (ss > 0xFFFFFFFFLL)
    {
        ss = 0xFFFFFFFFLL;
    }
    root = isqrt32((uint32_t)ss);
    if (root == 0U)
    {
        return;
    }
    for (i = 0; i < 3; i++)
    {
        int64_t v = (int64_t)r[i] * 32768LL;
        int64_t half = (int64_t)root >> 1;

        r[i] = (int32_t)((v >= 0) ? ((v + half) / (int64_t)root) :
                                    ((v - half) / (int64_t)root));
    }
}

/*********************************************************************
 * @fn      mat_orthonormalize
 *
 * @brief   Re-orthonormalize the cube rotation matrix to remove rounding drift.
 *
 * @return  none
 */
static void mat_orthonormalize(void)
{
    int32_t *r0 = cube_rot[0];
    int32_t *r1 = cube_rot[1];
    int32_t *r2 = cube_rot[2];
    int64_t d;
    int32_t i;

    mat_normalize_row(r0);
    d = (int64_t)r0[0] * r1[0] + (int64_t)r0[1] * r1[1] +
        (int64_t)r0[2] * r1[2];
    for (i = 0; i < 3; i++)
    {
        int64_t proj = (d * (int64_t)r0[i] + (1LL << 29)) >> 30;

        r1[i] = (int32_t)((int64_t)r1[i] - proj);
    }
    mat_normalize_row(r1);
    r2[0] = (int32_t)(((int64_t)r0[1] * r1[2] -
                       (int64_t)r0[2] * r1[1] + 16384) >> 15);
    r2[1] = (int32_t)(((int64_t)r0[2] * r1[0] -
                       (int64_t)r0[0] * r1[2] + 16384) >> 15);
    r2[2] = (int32_t)(((int64_t)r0[0] * r1[1] -
                       (int64_t)r0[1] * r1[0] + 16384) >> 15);
    mat_normalize_row(r2);
}

/*********************************************************************
 * @fn      mat_pre_x
 *
 * @brief   Pre-multiply the cube rotation matrix by an X-axis rotation.
 *
 * @param   angle - rotation angle in 1/65536 turn units
 *
 * @return  none
 */
static void mat_pre_x(int32_t angle)
{
    int32_t c = cos_q15((uint32_t)angle);
    int32_t s = sin_q15((uint32_t)angle);
    int32_t t[3][3];
    uint32_t j;

    for (j = 0U; j < 3U; j++)
    {
        t[0][j] = cube_rot[0][j];
        t[1][j] = (c * cube_rot[1][j] - s * cube_rot[2][j] + 16384) >> 15;
        t[2][j] = (s * cube_rot[1][j] + c * cube_rot[2][j] + 16384) >> 15;
    }

    for (j = 0U; j < 3U; j++)
    {
        cube_rot[0][j] = t[0][j];
        cube_rot[1][j] = t[1][j];
        cube_rot[2][j] = t[2][j];
    }
    mat_orthonormalize();
}

/* cube_rot = Ry(angle) * cube_rot */
/*********************************************************************
 * @fn      mat_pre_y
 *
 * @brief   Pre-multiply the cube rotation matrix by a Y-axis rotation.
 *
 * @param   angle - rotation angle in 1/65536 turn units
 *
 * @return  none
 */
static void mat_pre_y(int32_t angle)
{
    int32_t c = cos_q15((uint32_t)angle);
    int32_t s = sin_q15((uint32_t)angle);
    int32_t t[3][3];
    uint32_t j;

    for (j = 0U; j < 3U; j++)
    {
        t[0][j] = (c * cube_rot[0][j] + s * cube_rot[2][j] + 16384) >> 15;
        t[1][j] = cube_rot[1][j];
        t[2][j] = (-s * cube_rot[0][j] + c * cube_rot[2][j] + 16384) >> 15;
    }

    for (j = 0U; j < 3U; j++)
    {
        cube_rot[0][j] = t[0][j];
        cube_rot[1][j] = t[1][j];
        cube_rot[2][j] = t[2][j];
    }
    mat_orthonormalize();
}

/*********************************************************************
 * @fn      mat_pre_z
 *
 * @brief   Pre-multiply the cube rotation matrix by a Z-axis rotation.
 *
 * @param   angle - rotation angle in 1/65536 turn units
 *
 * @return  none
 */
static void mat_pre_z(int32_t angle)
{
    int32_t c = cos_q15((uint32_t)angle);
    int32_t s = sin_q15((uint32_t)angle);
    int32_t t[3][3];
    uint32_t j;

    for (j = 0U; j < 3U; j++)
    {
        t[0][j] = (c * cube_rot[0][j] - s * cube_rot[1][j] + 16384) >> 15;
        t[1][j] = (s * cube_rot[0][j] + c * cube_rot[1][j] + 16384) >> 15;
        t[2][j] = cube_rot[2][j];
    }

    for (j = 0U; j < 3U; j++)
    {
        cube_rot[0][j] = t[0][j];
        cube_rot[1][j] = t[1][j];
        cube_rot[2][j] = t[2][j];
    }
    mat_orthonormalize();
}

/*********************************************************************
 * @fn      cube_shade_normal
 *
 * @brief   Compute per-channel light factors and luminance for a face normal.
 *
 * @param   nx - normal x, Q15
 * @param   ny - normal y, Q15
 * @param   nz - normal z, Q15
 * @param   out_r - resulting red light factor
 * @param   out_g - resulting green light factor
 * @param   out_b - resulting blue light factor
 *
 * @return  face luminance
 */
static int32_t cube_shade_normal(int32_t nx, int32_t ny, int32_t nz,
                                 int32_t *out_r, int32_t *out_g, int32_t *out_b)
{
    int32_t ldot = (nx * cube_light_x + ny * cube_light_y + nz * cube_light_z) >> 15;
    int32_t hdot = (nx * cube_half_x + ny * cube_half_y + nz * cube_half_z) >> 15;
    int32_t fdot = (nx * cube_fill_x + ny * cube_fill_y + nz * cube_fill_z) >> 15;
    int32_t sr, sg, sb;

    if (ldot < 0)
    {
        ldot = 0;
    }
    if (hdot < 0)
    {
        hdot = 0;
    }
    if (fdot < 0)
    {
        fdot = 0;
    }
    /* (N.H)^16 */
    hdot = (hdot * hdot) >> 15;
    hdot = (hdot * hdot) >> 15;
    hdot = (hdot * hdot) >> 15;
    hdot = (hdot * hdot) >> 15;

    {
        int32_t nv = -nz;
        int32_t edge, ef;

        if (nv < 0)
        {
            nv = 0;
        }
        else if (nv > 32767)
        {
            nv = 32767;
        }
        edge = 32768 - nv;
        ef = (edge * edge) >> 15;

        sr = CUBE_AMB_R + ((ldot * CUBE_DIF_R) >> 15) + ((fdot * CUBE_FIL_R) >> 15)
           + ((hdot * CUBE_SPE_R) >> 15) + ((ef * CUBE_FRE_R) >> 15);
        sg = CUBE_AMB_G + ((ldot * CUBE_DIF_G) >> 15) + ((fdot * CUBE_FIL_G) >> 15)
           + ((hdot * CUBE_SPE_G) >> 15) + ((ef * CUBE_FRE_G) >> 15);
        sb = CUBE_AMB_B + ((ldot * CUBE_DIF_B) >> 15) + ((fdot * CUBE_FIL_B) >> 15)
           + ((hdot * CUBE_SPE_B) >> 15) + ((ef * CUBE_FRE_B) >> 15);
    }
    if (sr > CUBE_SHADE_MAX) sr = CUBE_SHADE_MAX;
    if (sg > CUBE_SHADE_MAX) sg = CUBE_SHADE_MAX;
    if (sb > CUBE_SHADE_MAX) sb = CUBE_SHADE_MAX;
    sr = (int32_t)((sr * CUBE_EXPOSURE_Q15) >> 15);
    sg = (int32_t)((sg * CUBE_EXPOSURE_Q15) >> 15);
    sb = (int32_t)((sb * CUBE_EXPOSURE_Q15) >> 15);

    *out_r = sr;
    *out_g = sg;
    *out_b = sb;
    return (sr * 77 + sg * 150 + sb * 29) >> 8;
}

static const uint16_t cube_gamma5[32] = {
    0, 2, 10, 24, 45, 74, 110, 155, 208, 270, 340, 419, 508, 605, 713, 829,
    956, 1092, 1239, 1395, 1562, 1739, 1926, 2124, 2333, 2552, 2782, 3022, 3274, 3537, 3811, 4096
};
static const uint16_t cube_gamma6[64] = {
    0, 0, 2, 5, 10, 16, 23, 33, 44, 57, 71, 88, 107, 127, 150, 174,
    201, 230, 260, 293, 328, 365, 405, 446, 490, 536, 584, 635, 688, 743, 801, 861,
    923, 988, 1055, 1124, 1196, 1270, 1347, 1426, 1508, 1592, 1679, 1768, 1860, 1954, 2051, 2150,
    2252, 2356, 2463, 2573, 2685, 2800, 2918, 3038, 3161, 3287, 3415, 3546, 3679, 3815, 3954, 4096,
};

#define CUBE_ENV_F0_Q15     1310    /* ~0.04 dielectric F0 */
#define CUBE_ENV_GAIN_Q8    208U    /* ~0.81 overall reflection gain */

/*********************************************************************
 * @fn      cube_bg_lowpass
 *
 * @brief   Sample a low-pass background color for a view direction.
 *
 * @param   vx - view direction x
 * @param   vy - view direction y
 *
 * @return  background RGB565 color
 */
static uint16_t cube_bg_lowpass(int32_t vx, int32_t vy)
{
    static const int8_t off[8] = {-14, -10, -6, -2, 2, 6, 10, 14};
    uint32_t sr = 0U, sg = 0U, sb = 0U;
    uint32_t iy, ix;

    for (iy = 0U; iy < 8U; iy++)
    {
        int32_t sy = vy + (int32_t)off[iy];

        if (sy < 0) sy = 0;
        else if (sy > (int32_t)LCD_W - 1) sy = (int32_t)LCD_W - 1;
        for (ix = 0U; ix < 8U; ix++)
        {
            int32_t sx = vx + (int32_t)off[ix];
            uint16_t c;

            if (sx < 0) sx = 0;
            else if (sx > (int32_t)LCD_H - 1) sx = (int32_t)LCD_H - 1;
            c = cube_bg_color_at(sy, ((int32_t)LCD_H - 1) - sx);
            sr += (uint32_t)(c >> 11) & 31U;
            sg += (uint32_t)(c >> 5) & 63U;
            sb += (uint32_t)c & 31U;
        }
    }
    sr = (sr + 32U) >> 6;
    sg = (sg + 32U) >> 6;
    sb = (sb + 32U) >> 6;
    return (uint16_t)((sr << 11) | (sg << 5) | sb);
}

/*********************************************************************
 * @fn      cube_env_reflect
 *
 * @brief   Compute the environment reflection color for a face normal.
 *
 * @param   nx - normal x, Q15
 * @param   ny - normal y, Q15
 * @param   nz - normal z, Q15
 * @param   er - red reflection factor
 * @param   eg - green reflection factor
 * @param   eb - blue reflection factor
 *
 * @return  none
 */
static void cube_env_reflect(int32_t nx, int32_t ny, int32_t nz,
                             int32_t *er, int32_t *eg, int32_t *eb)
{
    int32_t nv = -nz;
    int32_t rx, ry, m, m2, m3, m5, f, vx, vy;
    uint16_t ec;

    if (nv < 0) nv = 0;
    if (nv > 32767) nv = 32767;
    
    rx = (int32_t)(-2 * (((int64_t)nz * nx) >> 15));
    ry = (int32_t)(-2 * (((int64_t)nz * ny) >> 15));

    m = 32768 - nv;
    m2 = (int32_t)(((int64_t)m * m) >> 15);
    m3 = (int32_t)(((int64_t)m2 * m) >> 15);
    m5 = (int32_t)(((int64_t)m3 * m2) >> 15);
    f = CUBE_ENV_F0_Q15 + (int32_t)(((int64_t)(32768 - CUBE_ENV_F0_Q15) * m5) >> 15);
    f = (f * (int32_t)CUBE_ENV_GAIN_Q8) >> 8;

    vx = (int32_t)(LCD_H / 2) + (int32_t)(((int64_t)rx * 90) >> 15);
    vy = (int32_t)(LCD_W / 2) - (int32_t)(((int64_t)ry * 90) >> 15);
    if (vx < 0) vx = 0; else if (vx > (int32_t)LCD_H - 1) vx = (int32_t)LCD_H - 1;
    if (vy < 0) vy = 0; else if (vy > (int32_t)LCD_W - 1) vy = (int32_t)LCD_W - 1;
    ec = cube_bg_lowpass(vx, vy);

    *er = (int32_t)(((uint32_t)cube_gamma5[(ec >> 11) & 31U] * (uint32_t)f) >> 15);
    *eg = (int32_t)(((uint32_t)cube_gamma6[(ec >> 5) & 63U] * (uint32_t)f) >> 15);
    *eb = (int32_t)(((uint32_t)cube_gamma5[ec & 31U] * (uint32_t)f) >> 15);
}

#define CUBE_TONE_KNEE      3072U

/*********************************************************************
 * @fn      shade_light_q16
 *
 * @brief   Combine diffuse, shade and environment light in linear Q16 space.
 *
 * @param   lin - linear Q12 texel reflectance
 * @param   shade - Q15 face light factor
 * @param   env - Q12 environment reflection factor
 *
 * @return  linear light value
 */
static inline uint32_t shade_light_q16(uint32_t lin, int32_t shade, int32_t env)
{
    uint32_t lit = (((lin << 4) * (uint32_t)shade) >> 15) +
                   (((uint32_t)env * lin) >> 8);
    const uint32_t knee = (uint32_t)CUBE_TONE_KNEE << 4;
    const uint32_t span = (uint32_t)(4096U - CUBE_TONE_KNEE) << 4;

    if (lit > knee)
    {
        uint32_t d;

        if (lit > 200000U)
        {
            lit = 200000U;
        }
        d = lit - knee;
        lit = knee + (span * d) / (d + span);
    }
    if (lit > 65536U)
    {
        lit = 65536U;
    }
    return lit;
}

/*********************************************************************
 * @fn      shade_code_q8
 *
 * @brief   Convert linear light to a gamma-corrected Q8 channel code.
 *
 * @param   lin - linear Q12 texel reflectance
 * @param   shade - Q15 face light factor
 * @param   env - Q12 environment reflection factor
 * @param   max_code - maximum channel code (31 or 63)
 *
 * @return  Q8 channel code
 */
static inline uint32_t shade_code_q8(uint32_t lin, int32_t shade, int32_t env,
                                     uint32_t max_code)
{
    uint32_t lit = shade_light_q16(lin, shade, env);

    return isqrt32(max_code * max_code * lit);
}

#if CUBE_SHADOW_ENABLE
/*********************************************************************
 * @fn      build_shade_lut
 *
 * @brief   Build shaded RGB channel lookup tables for a visible face.
 *
 * @param   k - visible face slot
 * @param   sr - red face light factor
 * @param   sg - green face light factor
 * @param   sb - blue face light factor
 * @param   er - red environment factor
 * @param   eg - green environment factor
 * @param   eb - blue environment factor
 *
 * @return  none
 */
static void build_shade_lut(uint32_t k, int32_t sr, int32_t sg, int32_t sb,
                            int32_t er, int32_t eg, int32_t eb)
{
    uint32_t i;

    for (i = 0U; i < 32U; i++)
    {
        vis_rlut[k][i] = (uint16_t)shade_code_q8(cube_gamma5[i], sr, er, 31U);
        vis_blut[k][i] = (uint16_t)shade_code_q8(cube_gamma5[i], sb, eb, 31U);
    }
    for (i = 0U; i < 64U; i++)
    {
        vis_glut[k][i] = (uint16_t)shade_code_q8(cube_gamma6[i], sg, eg, 63U);
    }
}

/*********************************************************************
 * @fn      white_code_q8
 *
 * @brief   Convert linear white light to a gamma Q8 channel code.
 *
 * @param   lit_q16 - linear light value
 * @param   max_code - maximum channel code (31 or 63)
 *
 * @return  Q8 channel code
 */
static uint32_t white_code_q8(uint32_t lit_q16, uint32_t max_code)
{
    return isqrt32(max_code * max_code * lit_q16);
}

/*********************************************************************
 * @fn      build_white_dither
 *
 * @brief   Build the dithered white color table for a visible face.
 *
 * @param   k - visible face slot
 * @param   sr - red face light factor
 * @param   sg - green face light factor
 * @param   sb - blue face light factor
 * @param   er - red environment factor
 * @param   eg - green environment factor
 * @param   eb - blue environment factor
 *
 * @return  none
 */
static __attribute__((noinline, optimize("Os")))
void build_white_dither(uint32_t k, int32_t sr, int32_t sg, int32_t sb,
                               int32_t er, int32_t eg, int32_t eb)
{
    uint32_t vr = white_code_q8(shade_light_q16(4096U, sr, er), 31U);
    uint32_t vg = white_code_q8(shade_light_q16(4096U, sg, eg), 63U);
    uint32_t vb = white_code_q8(shade_light_q16(4096U, sb, eb), 31U);
    uint32_t cr = vr >> 8, cg = vg >> 8, cb = vb >> 8;
    uint32_t pr = vr & 255U;
    uint32_t pg = vg & 255U;
    uint32_t pb = vb & 255U;
    uint32_t t;

    for (t = 0U; t < 256U; t++)
    {
        uint32_t r = cr + ((t < pr) ? 1U : 0U);
        uint32_t g = cg + ((t < pg) ? 1U : 0U);
        uint32_t b = cb + ((t < pb) ? 1U : 0U);

        if (r > 31U) r = 31U;
        if (g > 63U) g = 63U;
        if (b > 31U) b = 31U;
        vis_white_dith[k][t] = (uint16_t)((r << 11) | (g << 5) | b);
    }
}

#endif

/*********************************************************************
 * @fn      cube_blend565
 *
 * @brief   Blend two RGB565 colors using Q8 coverage.
 *
 * @param   bg - background color
 * @param   fg - foreground color
 * @param   cov - coverage 0..256
 *
 * @return  blended RGB565 color
 */
static inline uint16_t cube_blend565(uint16_t bg, uint16_t fg, int32_t cov)
{
    int32_t inv = 256 - cov;
    int32_t r = ((((int32_t)(bg >> 11) & 31) * inv + ((int32_t)(fg >> 11) & 31) * cov + 128) >> 8);
    int32_t g = ((((int32_t)(bg >> 5) & 63) * inv + ((int32_t)(fg >> 5) & 63) * cov + 128) >> 8);
    int32_t b = ((((int32_t)bg & 31) * inv + ((int32_t)fg & 31) * cov + 128) >> 8);

    return (uint16_t)((r << 11) | (g << 5) | b);
}

/*********************************************************************
 * @fn      cube_edge_dist8
 *
 * @brief   Compute the signed distance from a pixel to a projected edge in Q8 pixels.
 *
 * @param   px - pixel x
 * @param   py - pixel y
 * @param   xa4 - edge start x, Q4
 * @param   ya4 - edge start y, Q4
 * @param   ex4 - edge vector x, Q4
 * @param   ey4 - edge vector y, Q4
 * @param   recip4 - inverse edge length scale, Q24 (2^24 / len)
 * @param   sign - edge orientation sign
 *
 * @return  signed distance in Q8 pixels
 */
static inline int32_t cube_edge_dist8(int32_t px, int32_t py,
                                      int32_t xa4, int32_t ya4,
                                      int32_t ex4, int32_t ey4,
                                      int32_t recip4, int32_t sign)
{
    int32_t dx4 = (px << 4) - xa4;
    int32_t dy4 = (py << 4) - ya4;
    int32_t cross4 = ex4 * dy4 - ey4 * dx4;
    int32_t d8 = (int32_t)(((int64_t)cross4 * recip4 + (1 << 19)) >> 20);

    return (sign < 0) ? -d8 : d8;
}

/*********************************************************************
 * @fn      cube_edge_area_cov8
 *
 * @brief   Exact box-filter area coverage of a pixel square by an edge half-plane.
 *
 * @param   d8 - signed distance from pixel centre to edge, Q8 pixels
 * @param   ex4 - edge vector x, Q4
 * @param   ey4 - edge vector y, Q4
 * @param   recip4 - inverse edge length scale, Q24 (2^24 / len)
 *
 * @return  coverage 0..256
 */
static inline int32_t cube_edge_area_cov8(int32_t d8,
                                          int32_t ex4, int32_t ey4,
                                          int32_t recip4)
{
    uint32_t ax = (uint32_t)((ex4 < 0) ? -ex4 : ex4);
    uint32_t ay = (uint32_t)((ey4 < 0) ? -ey4 : ey4);
    uint32_t nx12 = (ay * (uint32_t)recip4 + 2048U) >> 12;
    uint32_t ny12 = (ax * (uint32_t)recip4 + 2048U) >> 12;
    uint32_t hi = (nx12 > ny12) ? nx12 : ny12;
    uint32_t lo = (nx12 > ny12) ? ny12 : nx12;
    int32_t h = d8 * 16;
    int32_t maxh = (int32_t)((hi + lo) >> 1);
    int32_t diffh = (int32_t)((hi - lo) >> 1);

    if (h <= -maxh)
    {
        return 0;
    }
    if (h >= maxh)
    {
        return 256;
    }
    if (h > diffh)
    {
        uint32_t t = (uint32_t)(maxh - h);
        uint32_t den = 2U * hi * lo;
        uint32_t q = (t * t * 256U + (den >> 1)) / den;

        return 256 - (int32_t)q;
    }
    if (h < -diffh)
    {
        uint32_t t = (uint32_t)(h + maxh);
        uint32_t den = 2U * hi * lo;
        uint32_t q = (t * t * 256U + (den >> 1)) / den;

        return (int32_t)q;
    }
    {
        int32_t v = (h * 256) / (int32_t)hi;

        return 128 + v;
    }
}

/*********************************************************************
 * @fn      cube_edge_cov8
 *
 * @brief   Compute the anti-alias coverage of a pixel near an edge.
 *
 * @param   px - pixel x
 * @param   py - pixel y
 * @param   xa4 - edge start x, Q4
 * @param   ya4 - edge start y, Q4
 * @param   ex4 - edge vector x, Q4
 * @param   ey4 - edge vector y, Q4
 * @param   recip4 - inverse edge length scale, Q24 (2^24 / len)
 * @param   sign - edge orientation sign
 *
 * @return  coverage 0..256
 */
static inline int32_t cube_edge_cov8(int32_t px, int32_t py,
                                     int32_t xa4, int32_t ya4,
                                     int32_t ex4, int32_t ey4,
                                     int32_t recip4, int32_t sign)
{
    int32_t d8 = cube_edge_dist8(px, py, xa4, ya4, ex4, ey4, recip4, sign);

    return cube_edge_area_cov8(d8, ex4, ey4, recip4);
}

#if CUBE_OUTLINE_ENABLE
#define CUBE_OUTLINE_RADIUS_Q8  256
#define CUBE_OUTLINE_PEAK       104
static uint8_t cube_outline_cov_tab[CUBE_OUTLINE_RADIUS_Q8 + 1];

/*********************************************************************
 * @fn      cube_outline_build_cov_tab
 *
 * @brief   Build the smooth radial coverage lookup table for the outline.
 *
 * @return  none
 */
static void cube_outline_build_cov_tab(void)
{
    uint32_t r = CUBE_OUTLINE_RADIUS_Q8;
    uint32_t i;

    for (i = 0U; i <= r; i++)
    {
        cube_outline_cov_tab[i] = (uint8_t)(((r - i) * CUBE_OUTLINE_PEAK) >> 8);
    }
}

/*********************************************************************
 * @fn      cube_outline_cov
 *
 * @brief   Return the coverage of a soft outline for a given distance.
 *
 * @param   d8 - distance in Q8 pixels
 *
 * @return  coverage 0..256
 */
static inline int32_t cube_outline_cov(int32_t d8)
{
    int32_t ad = (d8 < 0) ? -d8 : d8;

    if (ad >= CUBE_OUTLINE_RADIUS_Q8)
    {
        return 0;
    }
    return (int32_t)cube_outline_cov_tab[ad];
}

/*********************************************************************
 * @fn      cube_outline_px
 *
 * @brief   Draw one outline pixel with smooth profile, round caps and gradient.
 *
 * @param   dst - band destination buffer
 * @param   x - pixel x
 * @param   y - pixel y
 * @param   band_y0 - band first row
 * @param   d8 - edge distance in Q8 pixels
 * @param   dot - along-edge projection
 * @param   len - edge length, Q4 pixels
 * @param   len2 - squared edge length, Q8
 * @param   base_gray - base gray level
 * @param   alpha - opacity 0..256
 *
 * @return  none
 */
static inline void cube_outline_px(uint16_t *dst, int32_t x, int32_t y,
                                   int32_t band_y0, int32_t d8,
                                   int32_t dot, int32_t len, int32_t len2,
                                   int32_t base_gray, int32_t alpha)
{
    int32_t cov = cube_outline_cov(d8);

    if (cov > 0)
    {
        uint16_t *p = &dst[(uint32_t)(y - band_y0) * LCD_W + (uint32_t)x];
        int32_t g = base_gray + ((y - x - 27) >> 2);
        uint16_t col;
        int32_t cap_lo = -(len << 3);
        int32_t cap_hi = len2 + (len << 3);

        if ((dot < cap_lo) || (dot > cap_hi))
        {
            return;
        }
        {
            int32_t s_q8 = (dot * 16) / len;
            int32_t cs = s_q8 + 128;
            int32_t ce = (len << 4) - s_q8 + 128;
            int32_t cap;

            if (cs < 0) cs = 0; else if (cs > 256) cs = 256;
            if (ce < 0) ce = 0; else if (ce > 256) ce = 256;
            cap = (cs * ce) >> 8;
            cov = (cov * cap) >> 8;
            if (cov <= 0)
            {
                return;
            }
        }
        cov = (cov * alpha) >> 8;
        if (cov <= 0)
        {
            return;
        }
        if (g < 30) g = 30;
        if (g > 250) g = 250;
        col = (uint16_t)(((g >> 3) << 11) | ((g >> 2) << 5) | (g >> 3));
        *p = cube_blend565(*p, col, cov);
    }
}

/*********************************************************************
 * @fn      cube_outline_line
 *
 * @brief   Draw a projected outline edge clipped to the band and segment endpoints.
 *
 * @param   dst - band destination buffer
 * @param   xa - start x, Q4
 * @param   ya - start y, Q4
 * @param   xb - end x, Q4
 * @param   yb - end y, Q4
 * @param   ex - edge vector x, Q4
 * @param   ey - edge vector y, Q4
 * @param   adx - absolute edge dx
 * @param   ady - absolute edge dy
 * @param   len - edge length, Q4 pixels
 * @param   len2 - squared edge length
 * @param   recip - inverse edge length scale
 * @param   band_y0 - band first row
 * @param   band_y1 - band last row
 * @param   base_gray - base gray level
 * @param   alpha - opacity 0..256
 *
 * @return  none
 */
static void cube_outline_line(uint16_t *dst,
                              int32_t xa, int32_t ya,
                              int32_t xb, int32_t yb,
                              int32_t ex, int32_t ey,
                              int32_t adx, int32_t ady,
                              int32_t len, int32_t len2, int32_t recip,
                              int32_t band_y0, int32_t band_y1,
                              int32_t base_gray, int32_t alpha)
{
    int32_t cap_lo = -(len << 3);
    int32_t cap_hi = len2 + (len << 3);

    if (adx >= ady)
    {
        int32_t ytop, ybot, lo, hi, x;

        if (ey == 0)
        {
            int32_t ybase = ya >> 4;
            int32_t yy;

            for (yy = -1; yy <= 2; yy++)
            {
                int32_t y = ybase + yy;
                int32_t d8;

                if ((y < band_y0) || (y > band_y1))
                {
                    continue;
                }
                d8 = (y << 4) - ya;
                d8 = (d8 < 0) ? -d8 : d8;
                d8 <<= 4;
                for (x = ((xa < xb ? xa : xb) - 16) >> 4;
                     x <= (((xa > xb ? xa : xb) + 16) >> 4); x++)
                {
                    int32_t dot;

                    if ((x < 0) || (x >= (int32_t)LCD_W))
                    {
                        continue;
                    }
                    dot = ((x << 4) - xa) * ex + ((y << 4) - ya) * ey;
                    if ((dot < cap_lo) || (dot > cap_hi))
                    {
                        continue;
                    }
                    cube_outline_px(dst, x, y, band_y0, d8,
                                    dot, len, len2, base_gray, alpha);
                }
            }
            return;
        }

        ytop = (band_y0 - 2) << 4;
        ybot = (band_y1 + 2) << 4;
        {
            int32_t x1 = xa + (int32_t)(((int64_t)ex * (ytop - ya)) / ey);
            int32_t x2 = xa + (int32_t)(((int64_t)ex * (ybot - ya)) / ey);
            int32_t xmin = (((xa < xb) ? xa : xb) - 16) >> 4;
            int32_t xmax = (((xa > xb) ? xa : xb) + 16) >> 4;

            lo = ((x1 < x2) ? x1 : x2) >> 4;
            hi = ((x1 > x2) ? x1 : x2) >> 4;
            lo -= 2;
            hi += 2;
            if (lo < xmin) lo = xmin;
            if (hi > xmax) hi = xmax;
        }
        if (lo < 0) lo = 0;
        if (hi > (int32_t)LCD_W - 1) hi = (int32_t)LCD_W - 1;
        if (lo > hi)
        {
            return;
        }
        {
            int32_t dx4 = (lo << 4) - xa;
            int32_t y16 = (int32_t)((int64_t)ya * 4096 +
                                   (((int64_t)ey * dx4 * 4096) / ex));
            int32_t sy16 = (int32_t)(((int64_t)ey * 65536) / ex);

            for (x = lo; x <= hi; x++, y16 += sy16, dx4 += 16)
            {
                int32_t ybase = y16 >> 16;
                int32_t yy;

                for (yy = -1; yy <= 2; yy++)
                {
                    int32_t y = ybase + yy;
                    int32_t cross4, d8;

                    if ((y < band_y0) || (y > band_y1))
                    {
                        continue;
                    }
                    {
                        int32_t dot = ((x << 4) - xa) * ex + ((y << 4) - ya) * ey;

                        if ((dot < cap_lo) || (dot > cap_hi))
                        {
                            continue;
                        }
                        cross4 = ex * ((y << 4) - ya) - ey * ((x << 4) - xa);
                        d8 = (int32_t)(((int64_t)cross4 * recip + (1 << 19)) >> 20);
                        cube_outline_px(dst, x, y, band_y0, d8,
                                        dot, len, len2, base_gray, alpha);
                    }
                }
            }
        }
    }
    else
    {
        int32_t ymin = (((ya < yb) ? ya : yb) - 16) >> 4;
        int32_t ymax = (((ya > yb) ? ya : yb) + 16) >> 4;
        int32_t y, x16, sx16, dy4;

        if (ymin < band_y0 - 2) ymin = band_y0 - 2;
        if (ymax > band_y1 + 2) ymax = band_y1 + 2;
        if (ymin < band_y0) ymin = band_y0;
        if (ymax > band_y1) ymax = band_y1;
        if (ymin > ymax)
        {
            return;
        }
        dy4 = (ymin << 4) - ya;
        x16 = (int32_t)((int64_t)xa * 4096 +
                        (((int64_t)ex * dy4 * 4096) / ey));
        sx16 = (int32_t)(((int64_t)ex * 65536) / ey);
        for (y = ymin; y <= ymax; y++, x16 += sx16, dy4 += 16)
        {
            int32_t xbase = x16 >> 16;
            int32_t xx;

            for (xx = -1; xx <= 2; xx++)
            {
                int32_t x = xbase + xx;
                int32_t cross4, d8;

                if ((x < 0) || (x >= (int32_t)LCD_W))
                {
                    continue;
                }
                {
                    int32_t dot = ((x << 4) - xa) * ex + ((y << 4) - ya) * ey;

                    if ((dot < cap_lo) || (dot > cap_hi))
                    {
                        continue;
                    }
                    cross4 = ex * ((y << 4) - ya) - ey * ((x << 4) - xa);
                    d8 = (int32_t)(((int64_t)cross4 * recip + (1 << 19)) >> 20);
                    cube_outline_px(dst, x, y, band_y0, d8,
                                    dot, len, len2, base_gray, alpha);
                }
            }
        }
    }
}
#endif

/*********************************************************************
 * @fn      cube_sample_face
 *
 * @brief   Sample the shaded texture color of a face at a screen pixel.
 *
 * @param   k - visible face slot
 * @param   px - pixel x
 * @param   py - pixel y
 *
 * @return  RGB565 color
 */
static uint16_t cube_sample_face(uint32_t k, int32_t px, int32_t py)
{
    const cube_map_t *m = &vis_map[k];
    int32_t dx = px - m->x0;
    int32_t dy = py - m->y0;
    int32_t su = (int32_t)(((int64_t)m->su0 + (int64_t)m->ax * dx + (int64_t)m->ay * dy) >> 8);
    int32_t sv = (int32_t)(((int64_t)m->sv0 + (int64_t)m->bx * dx + (int64_t)m->by * dy) >> 8);
    int32_t sw = (int32_t)(((int64_t)m->sw0 + (int64_t)m->cx * dx + (int64_t)m->cy * dy) >> 8);
    int32_t ul, vl;
    uint32_t iu, iv;
    uint16_t c;
    uint32_t r, g, b;

    if (sw <= 0)
    {
        return CUBE_BG_COLOR;
    }
    ul = (su * 65535) / sw;
    vl = (sv * 65535) / sw;
    if (ul < 0) ul = 0; else if (ul > 65535) ul = 65535;
    if (vl < 0) vl = 0; else if (vl > 65535) vl = 65535;
    iu = ((uint32_t)ul * CUBE_TEX_W) >> 16;
    iv = ((uint32_t)vl * CUBE_TEX_W) >> 16;
    /* Sample mip 0 from DTCM. */
    c = vis_tex_ram[k][(uint32_t)iv * CUBE_TEX_STRIDE0 + iu];
    r = (((uint32_t)vis_rlut[k][c >> 11] + 128U) >> 8) & 0x1FU;
    g = (((uint32_t)vis_glut[k][(c >> 5) & 63U] + 128U) >> 8) & 0x3FU;
    b = (((uint32_t)vis_blut[k][c & 31U] + 128U) >> 8) & 0x1FU;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

/*********************************************************************
 * @fn      cube_rim565
 *
 * @brief   Scale an RGB565 color by a signed rim weight.
 *
 * @param   c - source color
 * @param   w - signed rim weight
 *
 * @return  adjusted RGB565 color
 */
static inline uint16_t cube_rim565(uint16_t c, int32_t w)
{
    int32_t r, g, b, f;

    f = 256 + w;
    if (f < 0)
    {
        f = 0;
    }
    r = ((int32_t)((c >> 11) & 31U) * f + 128) >> 8;
    g = ((int32_t)((c >> 5) & 63U) * f + 128) >> 8;
    b = ((int32_t)(c & 31U) * f + 128) >> 8;
    if (r > 31) r = 31;
    if (g > 63) g = 63;
    if (b > 31) b = 31;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

/*********************************************************************
 * @fn      cube_aa_pixel
 *
 * @brief   Blend an anti-aliased silhouette pixel with face texture color.
 *
 * @param   dst - band destination buffer
 * @param   k - visible face slot
 * @param   x - pixel x
 * @param   y - pixel y
 * @param   band_y0 - band first row
 * @param   cov - coverage 0..256
 * @param   rim_scale - bevel rim tint weight
 *
 * @return  none
 */
static inline void cube_aa_pixel(uint16_t *dst, uint32_t k,
                                 int32_t x, int32_t y, int32_t band_y0,
                                 int32_t cov, int32_t rim_scale)
{
    uint16_t *p = &dst[(uint32_t)(y - band_y0) * LCD_W + (uint32_t)x];
    uint16_t fg = cube_sample_face(k, x, y);

    if (rim_scale != 0)
    {
        fg = cube_rim565(fg, rim_scale);
    }
    *p = cube_blend565(cube_bg_color_at(x, y), fg, cov);
}

/*********************************************************************
 * @fn      cube_aa_edge
 *
 * @brief   Rasterize the anti-aliased silhouette of one edge within a band.
 *
 * @param   dst - band destination buffer
 * @param   ln - silhouette edge description
 * @param   band_y0 - band first row
 * @param   band_y1 - band last row
 *
 * @return  none
 */
static __attribute__((noinline)) void cube_aa_edge(uint16_t *dst,
                         const cube_aa_line_t *ln,
                         int32_t band_y0, int32_t band_y1)
{
    int32_t xa = ln->xa, ya = ln->ya, xb = ln->xb, yb = ln->yb;
    int32_t ex = ln->ex, ey = ln->ey;
    int32_t adx = ln->adx, ady = ln->ady;
    int32_t len2 = ln->len2, recip = ln->recip;
    int32_t k = (int32_t)ln->k;
    int32_t rim_scale = ln->rim;

    {
        int32_t ylo = (ya < yb) ? ya : yb;
        int32_t yhi = (ya < yb) ? yb : ya;
        int32_t ymin = (ylo - 32) >> 4;
        int32_t ymax = (yhi + 32) >> 4;

        if ((ymax < band_y0) || (ymin > band_y1))
        {
            return;
        }
    }

    if (adx >= ady)
    {
        int32_t xmin = (((xa < xb) ? xa : xb) - 32) >> 4;
        int32_t xmax = (((xa < xb) ? xb : xa) + 32) >> 4;
        int32_t x, ytol = 0;

        if (ex == 0)
        {
            return;
        }
        if (ey != 0)
        {
            int32_t ytop = (band_y0 - 5) << 4;
            int32_t ybot = (band_y1 + 5) << 4;
            int32_t x1 = xa + (ex * (ytop - ya)) / ey;
            int32_t x2 = xa + (ex * (ybot - ya)) / ey;
            int32_t lo = ((x1 < x2) ? x1 : x2) >> 4;
            int32_t hi = ((x1 < x2) ? x2 : x1) >> 4;

            lo -= 2;
            hi += 2;
            if (lo > xmin) xmin = lo;
            if (hi < xmax) xmax = hi;
        }
        else if ((ya < ((band_y0 - 2) << 4)) || (ya > ((band_y1 + 2) << 4)))
        {
            return;
        }
        if (xmin < 0) xmin = 0;
        if (xmax > (int32_t)LCD_W - 1) xmax = (int32_t)LCD_W - 1;
        {
            int32_t dx4 = (xmin << 4) - xa;
            int32_t y16 = (int32_t)((int64_t)ya * 4096 +
                                   (((int64_t)ey * dx4 * 4096) / ex));
            int32_t sy16 = (int32_t)(((int64_t)ey * 65536) / ex);

            for (x = xmin; x <= xmax; x++, y16 += sy16, dx4 += 16)
            {
                int32_t ybase = y16 >> 16;
                int32_t yy;

                for (yy = 0; yy <= 1; yy++)
                {
                    int32_t y = ybase + yy;
                    int32_t cov;
                    int32_t dot;

                    if ((y < band_y0) || (y > band_y1))
                    {
                        continue;
                    }
                    dot = dx4 * ex + ((y << 4) - ya) * ey;
                    if ((dot < -ytol) || (dot > len2 + ytol))
                    {
                        continue;
                    }
                    cov = cube_edge_cov8(x, y, xa, ya, ex, ey, recip, ln->sign);
                    if ((cov > 0) && (cov < 256))
                    {
                        cube_aa_pixel(dst, (uint32_t)k, x, y, band_y0, cov, rim_scale);
                    }
                }
            }
        }
    }
    else
    {
        int32_t ymin = (((ya < yb) ? ya : yb) - 32) >> 4;
        int32_t ymax = (((ya < yb) ? yb : ya) + 32) >> 4;
        int32_t y, x16, sx16, dy4, xtol = 0;

        if (ymin < band_y0) ymin = band_y0;
        if (ymax > band_y1) ymax = band_y1;
        dy4 = (ymin << 4) - ya;
        x16 = (int32_t)((int64_t)xa * 4096 +
                        (((int64_t)ex * dy4 * 4096) / ey));
        sx16 = (int32_t)(((int64_t)ex * 65536) / ey);
        for (y = ymin; y <= ymax; y++, x16 += sx16, dy4 += 16)
        {
            int32_t xbase = x16 >> 16;
            int32_t xx;

            for (xx = 0; xx <= 1; xx++)
            {
                int32_t x = xbase + xx;
                int32_t cov;
                int32_t dot;

                if ((x < 0) || (x > (int32_t)LCD_W - 1))
                {
                    continue;
                }
                dot = ((x << 4) - xa) * ex + dy4 * ey;
                if ((dot < -xtol) || (dot > len2 + xtol))
                {
                    continue;
                }
                cov = cube_edge_cov8(x, y, xa, ya, ex, ey, recip, ln->sign);
                if ((cov > 0) && (cov < 256))
                {
                    cube_aa_pixel(dst, (uint32_t)k, x, y, band_y0, cov, rim_scale);
                }
            }
        }
    }
}

/*********************************************************************
 * @fn      cube_seam_pixel
 *
 * @brief   Blend one pixel across a shared seam between two visible faces.
 *
 * @param   dst - band destination buffer
 * @param   ka - first face slot
 * @param   kb - second face slot
 * @param   ea - first face edge index
 * @param   eb - second face edge index
 * @param   band_y0 - band first row
 * @param   x - pixel x
 * @param   y - pixel y
 * @param   xa4 - edge start x, Q4
 * @param   ya4 - edge start y, Q4
 * @param   ex - edge vector x, Q4
 * @param   ey - edge vector y, Q4
 * @param   recip - inverse edge length scale
 * @param   len - edge length
 * @param   len2 - squared edge length
 * @param   sign_a - parameter
 *
 * @return  none
 */
static inline void cube_seam_pixel(uint16_t *dst, uint32_t ka, uint32_t kb,
                                   uint32_t ea, uint32_t eb,
                                   int32_t band_y0, int32_t x, int32_t y,
                                   int32_t xa4, int32_t ya4,
                                   int32_t ex, int32_t ey,
                                   int32_t recip, int32_t len, int32_t len2,
                                   int32_t sign_a)
{
    int32_t dx4 = (x << 4) - xa4;
    int32_t dy4 = (y << 4) - ya4;
    int32_t dot = dx4 * ex + dy4 * ey;
    int32_t tol = 0;
    int32_t d8, cov, alpha;
    uint32_t other, eo;
    uint16_t oc;
    uint16_t *p;

    if ((dot < -tol) || (dot > len2 + tol))
    {
        return;
    }
    d8 = cube_edge_dist8(x, y, xa4, ya4, ex, ey, recip, sign_a);
    cov = cube_edge_area_cov8(d8, ex, ey, recip);
    if ((cov <= 0) || (cov >= 256))
    {
        return;
    }
    alpha = (d8 >= 0) ? (256 - cov) : cov;
    if (d8 >= 0)
    {
        other = kb;
        eo = eb;
    }
    else
    {
        other = ka;
        eo = ea;
    }
    oc = cube_sample_face(other, x, y);
#if CUBE_BEVEL_ENABLE
    if ((cube_bevel_on != 0U) && (vis_bev_scale[other][eo][0] != 0))
    {
        oc = cube_rim565(oc, (int32_t)vis_bev_scale[other][eo][0]);
    }
#else
    (void)eo;
#endif
    p = &dst[(uint32_t)(y - band_y0) * LCD_W + (uint32_t)x];
    *p = cube_blend565(*p, oc, alpha);
}

/*********************************************************************
 * @fn      cube_seam_edge
 *
 * @brief   Rasterize the anti-aliased shared seam of one edge within a band.
 *
 * @param   dst - band destination buffer
 * @param   ln - seam edge description
 * @param   band_y0 - band first row
 * @param   band_y1 - band last row
 *
 * @return  none
 */
static __attribute__((noinline)) void cube_seam_edge(uint16_t *dst,
                           const cube_seam_line_t *ln,
                           int32_t band_y0, int32_t band_y1)
{
    int32_t xa = ln->xa, ya = ln->ya, xb = ln->xb, yb = ln->yb;
    int32_t ex = ln->ex, ey = ln->ey;
    int32_t adx = ln->adx, ady = ln->ady;
    int32_t len = ln->len, len2 = ln->len2, recip = ln->recip;
    uint32_t ka = ln->ka, kb = ln->kb, ea = ln->ea, eb = ln->eb;
    int32_t sign_a = ln->sign_a;

    {
        int32_t ylo = (ya < yb) ? ya : yb;
        int32_t yhi = (ya < yb) ? yb : ya;
        int32_t ymin = (ylo - 16) >> 4;
        int32_t ymax = (yhi + 16) >> 4;

        if ((ymax < band_y0) || (ymin > band_y1))
        {
            return;
        }
    }

    if (adx >= ady)
    {
        int32_t xmin = (((xa < xb) ? xa : xb) - 16) >> 4;
        int32_t xmax = (((xa < xb) ? xb : xa) + 16) >> 4;
        int32_t x, ytol = 0;

        if (ex == 0)
        {
            return;
        }
        if (ey != 0)
        {
            int32_t ytop = (band_y0 - 3) << 4;
            int32_t ybot = (band_y1 + 3) << 4;
            int32_t x1 = xa + (ex * (ytop - ya)) / ey;
            int32_t x2 = xa + (ex * (ybot - ya)) / ey;
            int32_t lo = ((x1 < x2) ? x1 : x2) >> 4;
            int32_t hi = ((x1 < x2) ? x2 : x1) >> 4;

            lo -= 1;
            hi += 1;
            if (lo > xmin) xmin = lo;
            if (hi < xmax) xmax = hi;
        }
        else if ((ya < ((band_y0 - 1) << 4)) || (ya > ((band_y1 + 1) << 4)))
        {
            return;
        }
        if (xmin < 0) xmin = 0;
        if (xmax > (int32_t)LCD_W - 1) xmax = (int32_t)LCD_W - 1;
        {
            int32_t dx4 = (xmin << 4) - xa;
            int32_t y16 = (int32_t)((int64_t)ya * 4096 +
                                   (((int64_t)ey * dx4 * 4096) / ex));
            int32_t sy16 = (int32_t)(((int64_t)ey * 65536) / ex);

            for (x = xmin; x <= xmax; x++, y16 += sy16, dx4 += 16)
            {
                int32_t ybase = y16 >> 16;
                int32_t yy;

                for (yy = 0; yy <= 1; yy++)
                {
                    int32_t y = ybase + yy;
                    int32_t dot;

                    if ((y < band_y0) || (y > band_y1))
                    {
                        continue;
                    }
                    dot = dx4 * ex + ((y << 4) - ya) * ey;
                    if ((dot < -ytol) || (dot > len2 + ytol))
                    {
                        continue;
                    }
                    cube_seam_pixel(dst, ka, kb, ea, eb, band_y0, x, y,
                                    xa, ya, ex, ey, recip, len, len2, sign_a);
                }
            }
        }
    }
    else
    {
        int32_t ymin = (((ya < yb) ? ya : yb) - 16) >> 4;
        int32_t ymax = (((ya < yb) ? yb : ya) + 16) >> 4;
        int32_t y, x16, sx16, dy4, xtol = 0;

        if (ymin < band_y0) ymin = band_y0;
        if (ymax > band_y1) ymax = band_y1;
        dy4 = (ymin << 4) - ya;
        x16 = (int32_t)((int64_t)xa * 4096 +
                        (((int64_t)ex * dy4 * 4096) / ey));
        sx16 = (int32_t)(((int64_t)ex * 65536) / ey);

        for (y = ymin; y <= ymax; y++, x16 += sx16, dy4 += 16)
        {
            int32_t xbase = x16 >> 16;
            int32_t xx;

            for (xx = 0; xx <= 1; xx++)
            {
                int32_t x = xbase + xx;
                int32_t dot;

                if ((x < 0) || (x > (int32_t)LCD_W - 1))
                {
                    continue;
                }
                dot = ((x << 4) - xa) * ex + dy4 * ey;
                if ((dot < -xtol) || (dot > len2 + xtol))
                {
                    continue;
                }
                cube_seam_pixel(dst, ka, kb, ea, eb, band_y0, x, y,
                                xa, ya, ex, ey, recip, len, len2, sign_a);
            }
        }
    }
}

/*********************************************************************
 * @fn      cube3d_init
 *
 * @brief   Initialize all cube renderer state, tables and background data.
 *
 * @return  none
 */
void cube3d_init(void)
{
    uint32_t i, j;
    uint32_t f, e, g, h;

    for (i = 0U; i < 3U; i++)
    {
        for (j = 0U; j < 3U; j++)
        {
            cube_rot[i][j] = (i == j) ? 32768 : 0;
        }
    }

#if CUBE_OUTLINE_ENABLE
    cube_outline_build_cov_tab();
    for (i = 0U; i < CUBE_OUTLINE_EDGES; i++)
    {
        outline_lines[i].valid = 0U;
        outline_alpha[i] = 0U;
        outline_gray[i] = 128U;
    }
#endif

    bg_tech_init();

    for (i = 0U; i < 16U; i++)
    {
        for (j = 0U; j < 16U; j++)
        {
            uint32_t th = (uint32_t)cube_bayer16[i][j];

            cube_dith32[i][j] = th | (th << 16);
        }
    }

    for (i = 0U; i < CUBE_INV_TAB_SIZE; i++)
    {
        uint32_t den = (i << 4) + 15U;
        uint32_t v = (uint32_t)(((uint64_t)65535U * 1024U * CUBE_TEX_W) /
                                ((uint64_t)den * 256U));

        cube_inv_tab[i] = (uint16_t)((v > 65535U) ? 65535U : v);
    }

    for (i = 0U; i < CUBE_SW_INV_N; i++)
    {
        uint32_t den = (i << 4) + 8U;

        cube_sw_inv[i] = (uint32_t)((65535ULL << 16) / den);
    }

#if CUBE_BEVEL_ENABLE
    for (i = 0U; i < 256U; i++)
    {
        int32_t cs = cos_q15((uint32_t)i << 7);
        int32_t v = (32768 + cs) >> 8;

        if (v > 255) v = 255;
        if (v < 0) v = 0;
        cube_bev_prof[i] = (uint8_t)v;
    }
#endif

    for (f = 0U; f < 6U; f++)
    {
        for (e = 0U; e < 4U; e++)
        {
            uint32_t va = cube_faces[f].v[e];
            uint32_t vb = cube_faces[f].v[(e + 1U) & 3U];

            face_adj[f][e] = 0xFF;
            face_adj_edge[f][e] = 0xFF;
            for (g = 0U; g < 6U; g++)
            {
                if (g == f)
                {
                    continue;
                }
                for (h = 0U; h < 4U; h++)
                {
                    uint32_t ga = cube_faces[g].v[h];
                    uint32_t gb = cube_faces[g].v[(h + 1U) & 3U];

                    if (((ga == va) && (gb == vb)) || ((ga == vb) && (gb == va)))
                    {
                        face_adj[f][e] = (uint8_t)g;
                        face_adj_edge[f][e] = (uint8_t)h;
                        break;
                    }
                }
                if (face_adj[f][e] != 0xFF)
                {
                    break;
                }
            }
        }
    }
    for (i = 0U; i < 6U; i++)
    {
        face_vis[i] = 0U;
    }

    cube_light_setup();

    mat_pre_x(CUBE_DEG(CUBE_INIT_X_DEG));
    mat_pre_y(CUBE_DEG(CUBE_INIT_Y_DEG));
    mat_pre_z(CUBE_DEG(CUBE_INIT_Z_DEG));

    cube_first_frame = 1U;
    cube_job_count = 0U;
    cube_full_refresh = 1U;
    cube_bg_patch_dirty = 0U;
    cube_last_sweep = 0U;
    cube_frames_since_full = 0U;
    for (i = 0U; i < (uint32_t)LCD_H; i++)
    {
        cube_prev_l[i] = (int16_t)LCD_W;
        cube_prev_r[i] = 0;
        cube_cur_l[i] = (int16_t)LCD_W;
        cube_cur_r[i] = 0;
    }
    vis_count = 0U;

    bg_phase = 0U;
#if CUBE_BG_DOUBLE_TAP
    bg_style = BG_STYLE_HOLO;
    bg_style_pending = BG_STYLE_HOLO;
#endif
    drag_vx = 0;
    drag_vy = 0;
    spin_vx = 0;
    spin_vy = 0;
    spin_acc_x = 0;
    spin_acc_y = 0;
    drag_still = 0U;
#if CUBE_IDLE_SPIN_ENABLE
    cube_touch_down = 0U;
    idle_frames = 0U;
#endif
}

/*********************************************************************
 * @fn      cube_vel_clamp
 *
 * @brief   Clamp an inertia velocity to the configured maximum.
 *
 * @param   v - current velocity
 *
 * @return  clamped velocity
 */
static inline int32_t cube_vel_clamp(int32_t v)
{
    if (v > CUBE_VEL_MAX_Q16)
    {
        return CUBE_VEL_MAX_Q16;
    }
    if (v < -CUBE_VEL_MAX_Q16)
    {
        return -CUBE_VEL_MAX_Q16;
    }
    return v;
}

/*********************************************************************
 * @fn      cube_abs32
 *
 * @brief   Return the absolute value of a signed 32-bit integer.
 *
 * @param   v - input value
 *
 * @return  absolute value
 */
static inline int32_t cube_abs32(int32_t v)
{
    return (v < 0) ? -v : v;
}

/*********************************************************************
 * @fn      cube_vel_coast
 *
 * @brief   Apply friction and stop threshold to a coasting velocity.
 *
 * @param   v - current velocity
 *
 * @return  decayed velocity
 */
static inline int32_t cube_vel_coast(int32_t v)
{
    v = (int32_t)(((int64_t)v * CUBE_FRICTION_Q15) >> 15);
    if (v > CUBE_VEL_LIN_Q16)
    {
        return v - CUBE_VEL_LIN_Q16;
    }
    if (v < -CUBE_VEL_LIN_Q16)
    {
        return v + CUBE_VEL_LIN_Q16;
    }
    return 0;
}

/*********************************************************************
 * @fn      cube_spin_step
 *
 * @brief   Advance inertia rotation by one frame using the current velocity.
 *
 * @param   vx - horizontal spin velocity
 * @param   vy - vertical spin velocity
 *
 * @return  none
 */
static void cube_spin_step(int32_t vx, int32_t vy)
{
    int32_t ang;

    if (vx != 0)
    {
        spin_acc_x += vx * CUBE_ANGLE_PER_PX;
        ang = spin_acc_x >> 16;
        spin_acc_x -= ang << 16;
        if (ang != 0)
        {
            mat_pre_y(ang);
        }
    }
    if (vy != 0)
    {
        spin_acc_y += vy * CUBE_ANGLE_PER_PX;
        ang = spin_acc_y >> 16;
        spin_acc_y -= ang << 16;
        if (ang != 0)
        {
            mat_pre_x(ang);
        }
    }
}

#if CUBE_BG_DOUBLE_TAP
/*********************************************************************
 * @fn      cube3d_next_bg
 *
 * @brief   Switch to the next background style and return it.
 *
 * @return  new background style
 */
uint8_t cube3d_next_bg(void)
{
    uint8_t next = (uint8_t)(bg_style_pending + 1U);

    if (next >= BG_STYLE_COUNT)
    {
        next = 0U;
    }
    bg_style_pending = next;
    return next;
}
#endif

/*********************************************************************
 * @fn      cube3d_toggle_bevel
 *
 * @brief   Toggle the bevel shading state when enabled.
 *
 * @return  current bevel state
 */
uint8_t cube3d_toggle_bevel(void)
{
#if CUBE_BEVEL_ENABLE
    cube_bevel_on = (cube_bevel_on != 0U) ? 0U : 1U;
    return cube_bevel_on;
#else
    return 0U;
#endif
}

/*********************************************************************
 * @fn      cube3d_drag_begin
 *
 * @brief   Begin a touch drag interaction and stop inertia.
 *
 * @return  none
 */
void cube3d_drag_begin(void)
{
    drag_still = 0U;
    drag_vx = 0;
    drag_vy = 0;
    spin_vx = 0;
    spin_vy = 0;
    spin_acc_x = 0;
    spin_acc_y = 0;
#if CUBE_IDLE_SPIN_ENABLE
    cube_touch_down = 1U;
    idle_frames = 0U;
#endif
}

/*********************************************************************
 * @fn      cube3d_drag_end
 *
 * @brief   End a touch drag interaction and hand off to inertia.
 *
 * @return  none
 */
void cube3d_drag_end(void)
{
    spin_vx = cube_vel_clamp(drag_vx);
    spin_vy = cube_vel_clamp(drag_vy);
    spin_acc_x = 0;
    spin_acc_y = 0;
    drag_vx = 0;
    drag_vy = 0;
    drag_still = 0U;
    if ((cube_abs32(spin_vx) < CUBE_VEL_STOP_Q16) &&
        (cube_abs32(spin_vy) < CUBE_VEL_STOP_Q16))
    {
        spin_vx = 0;
        spin_vy = 0;
    }
#if CUBE_IDLE_SPIN_ENABLE
    cube_touch_down = 0U;
    idle_frames = 0U;
#endif
}

/*********************************************************************
 * @fn      cube3d_rotate
 *
 * @brief   Apply touch rotation deltas to the cube orientation.
 *
 * @param   dx - horizontal touch delta in pixels
 * @param   dy - vertical touch delta in pixels
 *
 * @return  none
 */
void cube3d_rotate(int32_t dx, int32_t dy)
{
    int32_t cx = dx;
    int32_t cy = dy;
    int32_t target;

    spin_vx = 0;
    spin_vy = 0;
    spin_acc_x = 0;
    spin_acc_y = 0;
#if CUBE_IDLE_SPIN_ENABLE
    idle_frames = 0U;
#endif

    if ((dx == 0) && (dy == 0))
    {
        if (drag_still < CUBE_HOLD_STILL)
        {
            drag_still++;
        }
        if (drag_still >= CUBE_HOLD_STILL)
        {
            drag_vx = 0;
            drag_vy = 0;
        }
        return;
    }
    drag_still = 0U;

    if (cx > CUBE_DRAG_CLAMP) cx = CUBE_DRAG_CLAMP;
    if (cx < -CUBE_DRAG_CLAMP) cx = -CUBE_DRAG_CLAMP;
    if (cy > CUBE_DRAG_CLAMP) cy = CUBE_DRAG_CLAMP;
    if (cy < -CUBE_DRAG_CLAMP) cy = -CUBE_DRAG_CLAMP;

    target = cx << 16;
    drag_vx += ((target - drag_vx) * 3) >> 2;
    drag_vx = cube_vel_clamp(drag_vx);
    target = cy << 16;
    drag_vy += ((target - drag_vy) * 3) >> 2;
    drag_vy = cube_vel_clamp(drag_vy);

    if (dy != 0)
    {
        mat_pre_x(dy * CUBE_ANGLE_PER_PX);
    }
    if (dx != 0)
    {
        mat_pre_y(dx * CUBE_ANGLE_PER_PX);
    }
}

#if CUBE_BEVEL_ENABLE
/*********************************************************************
 * @fn      cube_line_set
 *
 * @brief   Build a clipped line segment from two Q16 endpoints.
 *
 * @param   l - line to initialize
 * @param   x0q - start x, Q16
 * @param   y0q - start y, Q16
 * @param   x1q - end x, Q16
 * @param   y1q - end y, Q16
 *
 * @return  none
 */
static void cube_line_set(cube_line_t *l, int32_t x0q, int32_t y0q, int32_t x1q, int32_t y1q)
{
    int32_t dy = y1q - y0q;
    int32_t t;

    if (dy == 0)
    {
        l->valid = 0U;
        return;
    }
    if (dy < 0)
    {
        t = x0q; x0q = x1q; x1q = t;
        t = y0q; y0q = y1q; y1q = t;
        dy = -dy;
    }
    l->valid = 1U;
    l->ymin = y0q;
    l->ymax = y1q;
    l->x0 = x0q;
    l->slope = (int32_t)(((int64_t)(x1q - x0q) << 16) / dy);
}
#endif

/*********************************************************************
 * @fn      cube_prepare
 *
 * @brief   Prepare visible faces, lighting, projected edges, outline state and skip bounds once per frame.
 *
 * @return  none
 */
static void cube_prepare(void)
{
    uint32_t i, k;
    uint32_t sweep;
    uint8_t style_changed = 0U;
    int32_t best_depth[CUBE_MAX_VISIBLE];

#if CUBE_BG_DOUBLE_TAP
    if (bg_style_pending != bg_style)
    {
        bg_style = bg_style_pending;
        bg_phase = 0U;
        style_changed = 1U;
    }
#endif
    bg_phase = (uint16_t)(bg_phase + BG_PHASE_SPEED);
    sweep = (uint32_t)(bg_phase >> 7) & 63U;

    cube_full_refresh = 0U;
    cube_bg_patch_dirty = 0U;
    if ((cube_first_frame != 0U) || (style_changed != 0U))
    {
        cube_full_refresh = 1U;
        cube_first_frame = 0U;
        cube_frames_since_full = 0U;
    }
    else
    {
        if (cube_frames_since_full < 0xFFFFFFFFU)
        {
            cube_frames_since_full++;
        }
        if ((CUBE_FULL_REFRESH_INTERVAL != 0U) &&
            (cube_frames_since_full >= (uint32_t)CUBE_FULL_REFRESH_INTERVAL))
        {
            cube_full_refresh = 1U;
            cube_frames_since_full = 0U;
        }
        else if (sweep != (uint32_t)cube_last_sweep)
        {
#if CUBE_BG_DOUBLE_TAP
            if (bg_style == BG_STYLE_HOLO)
#endif
            {
                cube_bg_patch_dirty = 1U;
            }
        }
    }
    cube_last_sweep = (uint8_t)sweep;

    if ((spin_vx != 0) || (spin_vy != 0))
    {
        cube_spin_step(spin_vx, spin_vy);
        spin_vx = cube_vel_coast(spin_vx);
        spin_vy = cube_vel_coast(spin_vy);
        if ((spin_vx == 0) && (spin_vy == 0))
        {
            spin_acc_x = 0;
            spin_acc_y = 0;
        }
    }
#if CUBE_IDLE_SPIN_ENABLE
    if ((cube_touch_down == 0U) && (spin_vx == 0) && (spin_vy == 0))
    {
        if (idle_frames < CUBE_IDLE_SPIN_DELAY)
        {
            idle_frames++;
        }
        else
        {
#if CUBE_IDLE_SPIN_DIR == 1
            mat_pre_y(-CUBE_IDLE_SPIN_STEP);   /* left */
#elif CUBE_IDLE_SPIN_DIR == 2
            mat_pre_y(CUBE_IDLE_SPIN_STEP);    /* right */
#elif CUBE_IDLE_SPIN_DIR == 3
            mat_pre_x(-CUBE_IDLE_SPIN_STEP);   /* up */
#elif CUBE_IDLE_SPIN_DIR == 4
            mat_pre_x(CUBE_IDLE_SPIN_STEP);    /* down */
#else
#error "CUBE_IDLE_SPIN_DIR must be 1 (left), 2 (right), 3 (up) or 4 (down)"
#endif
        }
    }
    else
    {
        idle_frames = 0U;
    }
#endif
    for (i = 0U; i < 8U; i++)
    {
        int32_t x = cube_v[i][0];
        int32_t y = cube_v[i][1];
        int32_t z = cube_v[i][2];
        int32_t tx = (cube_rot[0][0] * x + cube_rot[0][1] * y + cube_rot[0][2] * z) >> 15;
        int32_t ty = (cube_rot[1][0] * x + cube_rot[1][1] * y + cube_rot[1][2] * z) >> 15;
        int32_t tz = (cube_rot[2][0] * x + cube_rot[2][1] * y + cube_rot[2][2] * z) >> 15;
        int32_t depth = tz + CUBE_CAM_D;

        view_x[i] = tx;
        view_y[i] = ty;
        proj_depth[i] = depth;
        proj_x[i] = (int16_t)(CUBE_CX - (CUBE_FOCAL * ty) / depth);
        proj_y[i] = (int16_t)(CUBE_CY - (CUBE_FOCAL * tx) / depth);
        proj_x4[i] = (int32_t)(CUBE_CX * 16 - (CUBE_FOCAL * ty * 16) / depth);
        proj_y4[i] = (int32_t)(CUBE_CY * 16 - (CUBE_FOCAL * tx * 16) / depth);
    }

    for (i = 0U; i < 6U; i++)
    {
        const cube_face_t *f = &cube_faces[i];

        face_nx[i] = cube_rot[0][0] * f->nx + cube_rot[0][1] * f->ny + cube_rot[0][2] * f->nz;
        face_ny[i] = cube_rot[1][0] * f->nx + cube_rot[1][1] * f->ny + cube_rot[1][2] * f->nz;
        face_nz[i] = cube_rot[2][0] * f->nx + cube_rot[2][1] * f->ny + cube_rot[2][2] * f->nz;
    }

    vis_count = 0U;
    for (i = 0U; i < 6U; i++)
    {
        face_vis[i] = 0U;
    }
    for (i = 0U; i < 6U; i++)
    {
        const cube_face_t *f = &cube_faces[i];
        int32_t depth;
        int32_t facing;
        uint32_t v0 = f->v[0];
        uint32_t pos;

        facing = face_nx[i] * view_x[v0] + face_ny[i] * view_y[v0] + face_nz[i] * proj_depth[v0];
        if (facing >= 0)
        {
            continue; 
        }
        face_vis[i] = 1U;
        if (vis_count >= CUBE_MAX_VISIBLE)
        {
            break;
        }

        depth = proj_depth[f->v[0]] + proj_depth[f->v[1]] +
                proj_depth[f->v[2]] + proj_depth[f->v[3]];

        pos = vis_count;
        while ((pos > 0U) && (best_depth[pos - 1U] < depth))
        {
            best_depth[pos] = best_depth[pos - 1U];
            vis_face[pos] = vis_face[pos - 1U];
            pos--;
        }
        best_depth[pos] = depth;
        vis_face[pos] = (uint8_t)i;
        vis_count++;
    }

    for (i = 0U; i < 6U; i++)
    {
        face_slot[i] = 0xFF;
    }
    for (k = 0U; k < vis_count; k++)
    {
        face_slot[vis_face[k]] = (uint8_t)k;
    }

    for (k = 0U; k < vis_count; k++)
    {
        const cube_face_t *f = &cube_faces[vis_face[k]];
        int32_t sr, sg, sb;
        int32_t shade = cube_shade_normal(face_nx[vis_face[k]], face_ny[vis_face[k]],
                                          face_nz[vis_face[k]], &sr, &sg, &sb);
        int32_t su[4], sv[4], sw[4];
        int16_t xs[4], ys[4];
        int32_t xs4[4], ys4[4];
        uint32_t c, e;

        vis_shade[k] = shade;
        {
            int32_t dep = (proj_depth[f->v[0]] + proj_depth[f->v[1]] +
                           proj_depth[f->v[2]] + proj_depth[f->v[3]]) >> 2;
            int32_t term = (CUBE_CAM_D - dep) * CUBE_DEPTH_GAIN;

            sr += term;
            sg += term;
            sb += term;
            if (sr > CUBE_SHADE_MAX) sr = CUBE_SHADE_MAX;
            if (sg > CUBE_SHADE_MAX) sg = CUBE_SHADE_MAX;
            if (sb > CUBE_SHADE_MAX) sb = CUBE_SHADE_MAX;
        }
        vis_sg[k] = sg;
        {
            int32_t er, eg, eb;

            cube_env_reflect(face_nx[vis_face[k]], face_ny[vis_face[k]], face_nz[vis_face[k]],
                             &er, &eg, &eb);
            vis_er[k] = er;
            vis_eg[k] = eg;
            vis_eb[k] = eb;
#if CUBE_SHADOW_ENABLE
            build_shade_lut(k, sr, sg, sb, er, eg, eb);
            build_white_dither(k, sr, sg, sb, er, eg, eb);
#else
            {
                uint32_t ii;

                for (ii = 0U; ii < 32U; ii++)
                {
                    vis_rlut[k][ii] = (uint16_t)(ii << 8);
                    vis_blut[k][ii] = (uint16_t)(ii << 8);
                }
                for (ii = 0U; ii < 64U; ii++)
                {
                    vis_glut[k][ii] = (uint16_t)(ii << 8);
                }
                for (ii = 0U; ii < 256U; ii++)
                {
                    vis_white_dith[k][ii] = 0xFFFFU;
                }
                (void)sr; (void)sg; (void)sb;
                (void)er; (void)eg; (void)eb;
            }
#endif
        }

        vis_tex[k] = cube_textures[f->tex] + (CUBE_TEX_STRIDE0 + 1U);
        vis_tex_ram[k] = cube_textures[f->tex] + CUBE_TEX_RAM_BASE;

        for (c = 0U; c < 4U; c++)
        {
            int32_t d = proj_depth[f->v[c]];

            xs[c] = proj_x[f->v[c]];
            ys[c] = proj_y[f->v[c]];
            xs4[c] = proj_x4[f->v[c]];
            ys4[c] = proj_y4[f->v[c]];
            su[c] = (cube_uv_u[vis_face[k]][c] << 10) / d;
            sv[c] = (cube_uv_v[vis_face[k]][c] << 10) / d;
            sw[c] = (1024 << 16) / d;
        }

        for (e = 0U; e < 4U; e++)
        {
            uint32_t a = e;
            uint32_t b = (e + 1U) & 3U;
            cube_edge_t *q = &vis_edge[k][e];
            int32_t ya, yb, ey4, ex4, ty4;

            if (ys4[a] == ys4[b])
            {
                q->valid = 0U; 
                continue;
            }
            if (ys4[a] > ys4[b])
            {
                uint32_t t = a;
                a = b;
                b = t;
            }
            ey4 = ys4[b] - ys4[a];
            ex4 = xs4[b] - xs4[a];
            ya = (ys4[a] + 15) >> 4;
            yb = ys4[b] >> 4;
            if (ya > yb)
            {
                q->valid = 0U;
                continue;
            }
            ty4 = (ya << 4) - ys4[a];

            q->valid = 1U;
            q->ya = (int16_t)ya;
            q->yb = (int16_t)yb;
            q->xa16 = (xs4[a] + (int32_t)(((int64_t)ex4 * ty4) / ey4)) << 12;
            q->sx = (int32_t)(((int64_t)ex4 << 16) / ey4);
            q->ssu = (int32_t)(((int64_t)(su[b] - su[a]) << 12) / ey4);
            q->ssv = (int32_t)(((int64_t)(sv[b] - sv[a]) << 12) / ey4);
            q->ssw = (int32_t)(((int64_t)(sw[b] - sw[a]) << 12) / ey4);
            q->su0 = su[a] + (int32_t)(((int64_t)(su[b] - su[a]) * ty4) / ey4);
            q->sv0 = sv[a] + (int32_t)(((int64_t)(sv[b] - sv[a]) * ty4) / ey4);
            q->sw0 = sw[a] + (int32_t)(((int64_t)(sw[b] - sw[a]) * ty4) / ey4);
        }

        for (e = 0U; e < 4U; e++)
        {
            uint8_t nb = face_adj[vis_face[k]][e];

            vis_aa[k][e] = ((nb == 0xFF) || (face_vis[nb] == 0U)) ? 1U : 0U;
        }

        {
            cube_map_t *m = &vis_map[k];
            int32_t dx1 = (int32_t)xs[1] - (int32_t)xs[0];
            int32_t dy1 = (int32_t)ys[1] - (int32_t)ys[0];
            int32_t dx2 = (int32_t)xs[2] - (int32_t)xs[0];
            int32_t dy2 = (int32_t)ys[2] - (int32_t)ys[0];
            int32_t det = dx1 * dy2 - dx2 * dy1;

            m->valid = 0U;

            if ((det >= 16) || (det <= -16))
            {
                int64_t d;

                m->valid = 1U;
                m->x0 = (int32_t)xs[0];
                m->y0 = (int32_t)ys[0];
                m->su0 = su[0] * 256;
                m->sv0 = sv[0] * 256;
                m->sw0 = sw[0] * 256;

                d = (int64_t)(su[1] - su[0]) * dy2 - (int64_t)(su[2] - su[0]) * dy1;
                m->ax = (int32_t)((d * 256) / det);
                d = (int64_t)dx1 * (su[2] - su[0]) - (int64_t)dx2 * (su[1] - su[0]);
                m->ay = (int32_t)((d * 256) / det);

                d = (int64_t)(sv[1] - sv[0]) * dy2 - (int64_t)(sv[2] - sv[0]) * dy1;
                m->bx = (int32_t)((d * 256) / det);
                d = (int64_t)dx1 * (sv[2] - sv[0]) - (int64_t)dx2 * (sv[1] - sv[0]);
                m->by = (int32_t)((d * 256) / det);

                d = (int64_t)(sw[1] - sw[0]) * dy2 - (int64_t)(sw[2] - sw[0]) * dy1;
                m->cx = (int32_t)((d * 256) / det);
                d = (int64_t)dx1 * (sw[2] - sw[0]) - (int64_t)dx2 * (sw[1] - sw[0]);
                m->cy = (int32_t)((d * 256) / det);
            }
        }

#if CUBE_BEVEL_ENABLE
        for (c = 0U; c < 4U; c++)
        {
            vis_bev_scale[k][c][0] = 0;
        }

        if (cube_bevel_on != 0U)
        {
            int32_t sumx4 = xs4[0] + xs4[1] + xs4[2] + xs4[3];
            int32_t sumy4 = ys4[0] + ys4[1] + ys4[2] + ys4[3];
            int32_t fnx = face_nx[vis_face[k]];
            int32_t fny = face_ny[vis_face[k]];
            int32_t fnz = face_nz[vis_face[k]];

            for (e = 0U; e < 4U; e++)
            {
                cube_bevel_t *bv = &vis_bevel[k][e];
                uint32_t nb = face_adj[vis_face[k]][e];
                int32_t xa4 = xs4[e], ya4 = ys4[e];
                int32_t xb4 = xs4[(e + 1U) & 3U], yb4 = ys4[(e + 1U) & 3U];
                int32_t ex4 = xb4 - xa4, ey4 = yb4 - ya4;
                int32_t len4, cross4, sign, nx16, ny16;
                int32_t p0x, p0y, p1x, p1y, p2x, p2y, p3x, p3y, ymin, ymax;
                int32_t bnx, bny, bnz, tr, tg, tb, er, eg, eb;
                int32_t dep_e, term_e, bg2, sg2, rim_w;

                bv->valid = 0U;
                if ((nb >= 6U) || ((ex4 == 0) && (ey4 == 0)))
                {
                    continue;
                }
                len4 = (int32_t)isqrt32((uint32_t)(ex4 * ex4 + ey4 * ey4));
                if (len4 < 8)
                {
                    continue;
                }
                cross4 = ex4 * (sumy4 - 4 * ya4) - ey4 * (sumx4 - 4 * xa4);
                if (cross4 == 0)
                {
                    continue;
                }
                sign = (cross4 > 0) ? 1 : -1;
                nx16 = (int32_t)(((int64_t)(-ey4) * sign * 65536) / len4);
                ny16 = (int32_t)(((int64_t)ex4 * sign * 65536) / len4);

                bnx = ((fnx + face_nx[nb]) * 23170 + 16384) >> 15;
                bny = ((fny + face_ny[nb]) * 23170 + 16384) >> 15;
                bnz = ((fnz + face_nz[nb]) * 23170 + 16384) >> 15;
                dep_e = (proj_depth[f->v[e]] + proj_depth[f->v[(e + 1U) & 3U]]) >> 1;
                term_e = (CUBE_CAM_D - dep_e) * CUBE_DEPTH_GAIN;
                cube_shade_normal(bnx, bny, bnz, &tr, &tg, &tb);
                cube_env_reflect(bnx, bny, bnz, &er, &eg, &eb);
                bg2 = tg + term_e + (eg << 3);
                if (bg2 > 60000) bg2 = 60000;
                if (bg2 < 1) bg2 = 1;
                sg2 = vis_sg[k] + (vis_eg[k] << 3);
                if (sg2 < 1) sg2 = 1;
                if (sg2 > 60000) sg2 = 60000;
                rim_w = (int32_t)isqrt32(((uint32_t)bg2 << 16) / (uint32_t)sg2) - 256;
                rim_w = (rim_w * (int32_t)CUBE_BEV_SUBTLE_Q8) >> 8;
                if (rim_w > CUBE_BEV_W_MAX) rim_w = CUBE_BEV_W_MAX;
                if (rim_w < CUBE_BEV_DARK_MAX) rim_w = CUBE_BEV_DARK_MAX;

                vis_bev_scale[k][e][0] = (int16_t)rim_w;

                bv->xa4 = xa4;
                bv->ya4 = ya4;
                bv->nx16 = nx16;
                bv->ny16 = ny16;
                {
                    int64_t kk = (int64_t)nx16 * ((int64_t)xa4 << 12) +
                                 (int64_t)ny16 * ((int64_t)ya4 << 12);

                    bv->dconst = (int32_t)((-kk) >> 16);
                }

                p0x = xa4 << 12;
                p0y = ya4 << 12;
                p1x = xb4 << 12;
                p1y = yb4 << 12;
                p2x = p1x + nx16 * (int32_t)CUBE_BEVEL_W;
                p2y = p1y + ny16 * (int32_t)CUBE_BEVEL_W;
                p3x = p0x + nx16 * (int32_t)CUBE_BEVEL_W;
                p3y = p0y + ny16 * (int32_t)CUBE_BEVEL_W;

                ymin = p0y;
                if (p1y < ymin) ymin = p1y;
                if (p2y < ymin) ymin = p2y;
                if (p3y < ymin) ymin = p3y;
                ymax = p0y;
                if (p1y > ymax) ymax = p1y;
                if (p2y > ymax) ymax = p2y;
                if (p3y > ymax) ymax = p3y;
                bv->ymin = ymin;
                bv->ymax = ymax;

                cube_line_set(&bv->line[0], p0x, p0y, p1x, p1y);
                cube_line_set(&bv->line[1], p1x, p1y, p2x, p2y);
                cube_line_set(&bv->line[2], p2x, p2y, p3x, p3y);
                cube_line_set(&bv->line[3], p3x, p3y, p0x, p0y);
                bv->valid = 1U;
            }
        }
#endif
    }

    aa_line_n = 0U;
    seam_line_n = 0U;
    {
        uint32_t kk, ee;

        for (kk = 0U; kk < vis_count; kk++)
        {
            const cube_face_t *fc = &cube_faces[vis_face[kk]];
            int32_t sumx = proj_x4[fc->v[0]] + proj_x4[fc->v[1]] +
                           proj_x4[fc->v[2]] + proj_x4[fc->v[3]];
            int32_t sumy = proj_y4[fc->v[0]] + proj_y4[fc->v[1]] +
                           proj_y4[fc->v[2]] + proj_y4[fc->v[3]];

            for (ee = 0U; ee < 4U; ee++)
            {
                uint32_t a = fc->v[ee];
                uint32_t b = fc->v[(ee + 1U) & 3U];
                int32_t xa = proj_x4[a], ya = proj_y4[a];
                int32_t xb = proj_x4[b], yb = proj_y4[b];
                int32_t ex = xb - xa, ey = yb - ya;
                int64_t cross4;
                int32_t len, len2, recip, sign;

                if ((ex == 0) && (ey == 0))
                {
                    continue;
                }
                cross4 = (int64_t)ex * (sumy - 4 * ya) - (int64_t)ey * (sumx - 4 * xa);
                if (cross4 == 0)
                {
                    continue;
                }
                sign = (cross4 > 0) ? 1 : -1;

                if ((vis_aa[kk][ee] != 0U) && (vis_map[kk].valid != 0U) &&
                    (aa_line_n < 24U))
                {
                    len = (int32_t)isqrt32((uint32_t)((int64_t)ex * ex + (int64_t)ey * ey));
                    if (len > 0)
                    {
                        cube_aa_line_t *al = &aa_lines[aa_line_n++];

                        len2 = len * len;
                        recip = (int32_t)((16777216LL + (len >> 1)) / len);
                        al->xa = xa;
                        al->ya = ya;
                        al->xb = xb;
                        al->yb = yb;
                        al->ex = ex;
                        al->ey = ey;
                        al->adx = (ex < 0) ? -ex : ex;
                        al->ady = (ey < 0) ? -ey : ey;
                        al->len = len;
                        al->len2 = len2;
                        al->recip = recip;
                        al->sign = sign;
                        al->k = kk;
#if CUBE_BEVEL_ENABLE
                        al->rim = (cube_bevel_on != 0U) ?
                                  (int32_t)vis_bev_scale[kk][ee][0] : 0;
#else
                        al->rim = 0;
#endif
                    }
                }

                {
                    uint32_t nb = face_adj[vis_face[kk]][ee];
                    uint32_t kb, a2, b2;
                    int32_t xa2, ya2, xb2, yb2, ex2, ey2, sign2;

                    if ((nb >= 6U) || (nb <= vis_face[kk]) || (face_vis[nb] == 0U))
                    {
                        continue;
                    }
                    kb = face_slot[nb];
                    if ((kb >= vis_count) || (vis_face[kb] != nb))
                    {
                        continue;
                    }
                    a2 = a;
                    b2 = b;
                    xa2 = xa;
                    ya2 = ya;
                    xb2 = xb;
                    yb2 = yb;
                    ex2 = ex;
                    ey2 = ey;
                    sign2 = sign;
                    if (seam_line_n < 12U)
                    {
                        len = (int32_t)isqrt32((uint32_t)((int64_t)ex2 * ex2 + (int64_t)ey2 * ey2));
                        if (len > 0)
                        {
                            cube_seam_line_t *sl = &seam_lines[seam_line_n++];

                            (void)a2;
                            (void)b2;
                            (void)xb2;
                            (void)yb2;
                            len2 = len * len;
                            recip = (int32_t)((16777216LL + (len >> 1)) / len);
                            sl->xa = xa2;
                            sl->ya = ya2;
                            sl->xb = xb2;
                            sl->yb = yb2;
                            sl->ex = ex2;
                            sl->ey = ey2;
                            sl->adx = (ex2 < 0) ? -ex2 : ex2;
                            sl->ady = (ey2 < 0) ? -ey2 : ey2;
                            sl->len = len;
                            sl->len2 = len2;
                            sl->recip = recip;
                            sl->sign_a = sign2;
                            sl->ka = kk;
                            sl->kb = kb;
                            sl->ea = ee;
                            sl->eb = face_adj_edge[vis_face[kk]][ee];
                        }
                    }
                }
            }
        }
    }

#if CUBE_OUTLINE_ENABLE
    {
        uint32_t ei;

        for (ei = 0U; ei < CUBE_OUTLINE_EDGES; ei++)
        {
            uint32_t f0 = cube_edge_f[ei][0];
            uint32_t f1 = cube_edge_f[ei][1];
            uint8_t v0 = face_vis[f0];
            uint8_t v1 = face_vis[f1];
            int32_t target = 0;
            int32_t cur = (int32_t)outline_alpha[ei];
            uint8_t drawable = (uint8_t)((v0 != 0U) || (v1 != 0U));

            if ((v0 != 0U) && (v1 != 0U))
            {
                uint32_t s0 = face_slot[f0];
                uint32_t s1 = face_slot[f1];
                int32_t sh = (vis_shade[s0] + vis_shade[s1]) >> 1;
                int32_t gray = 90 + ((sh * 180) >> 15);

                if (gray > 245) gray = 245;
                outline_gray[ei] = (uint16_t)gray;
                target = 256;
            }
            else if (drawable != 0U)
            {
                uint32_t sf = (v0 != 0U) ? face_slot[f0] : face_slot[f1];
                int32_t sh = vis_shade[sf];
                int32_t gray = 90 + ((sh * 180) >> 15);

                if (gray > 245) gray = 245;
                outline_gray[ei] = (uint16_t)gray;
            }

            if (cur < target)
            {
                cur += (target - cur + 3) >> 2;
                if (cur > target) cur = target;
            }
            else if (cur > target)
            {
                cur -= (cur - target + 3) >> 2;
                if (cur < target) cur = target;
            }
            outline_alpha[ei] = (uint16_t)cur;

            if ((drawable != 0U) && (cur > 0))
            {
                int32_t xa = proj_x4[cube_edge_v[ei][0]];
                int32_t ya = proj_y4[cube_edge_v[ei][0]];
                int32_t xb = proj_x4[cube_edge_v[ei][1]];
                int32_t yb = proj_y4[cube_edge_v[ei][1]];
                int32_t ex = xb - xa;
                int32_t ey = yb - ya;

                if ((ex != 0) || (ey != 0))
                {
                    int32_t len = (int32_t)isqrt32((uint32_t)((int64_t)ex * ex + (int64_t)ey * ey));
                    if (len > 0)
                    {
                        cube_outline_edge_t *ol = &outline_lines[ei];

                        ol->valid = 1U;
                        ol->xa = xa;
                        ol->ya = ya;
                        ol->xb = xb;
                        ol->yb = yb;
                        ol->ex = ex;
                        ol->ey = ey;
                        ol->adx = (ex < 0) ? -ex : ex;
                        ol->ady = (ey < 0) ? -ey : ey;
                        ol->len = len;
                        ol->len2 = len * len;
                        ol->recip = (int32_t)((16777216LL + (len >> 1)) / len);
                        ol->gray = (int32_t)outline_gray[ei];
                        ol->alpha = cur;
                    }
                    else
                    {
                        outline_lines[ei].valid = 0U;
                    }
                }
                else
                {
                    outline_lines[ei].valid = 0U;
                }
            }
            else
            {
                outline_lines[ei].valid = 0U;
            }
        }
    }
#endif

    {
        int32_t y, kk, ee;

        for (y = 0; y < (int32_t)LCD_H; y++)
        {
            int32_t xmin = 0x7FFFFFFF, xmax = -0x7FFFFFFF;

            for (kk = 0; kk < (int32_t)vis_count; kk++)
            {
                for (ee = 0; ee < 4; ee++)
                {
                    const cube_edge_t *q = &vis_edge[kk][ee];
                    int32_t x16;

                    if ((q->valid == 0U) || (y < (int32_t)q->ya) || (y > (int32_t)q->yb))
                    {
                        continue;
                    }
                    x16 = q->xa16 + (int32_t)((int64_t)q->sx * (y - (int32_t)q->ya));
                    if (x16 < xmin) xmin = x16;
                    if (x16 > xmax) xmax = x16;
                }
            }
            cube_span_l[y] = (int16_t)LCD_W;
            cube_span_r[y] = 0;
            if (xmin < xmax)
            {
                int32_t l = (xmin >> 16) + 4;
                int32_t rr = ((xmax + 65535) >> 16) - 3;
                int32_t cx0 = (xmin >> 16) - 4;
                int32_t cx1 = ((xmax + 65535) >> 16) + 4;

                if (l < 0) l = 0;
                if (rr > (int32_t)LCD_W) rr = (int32_t)LCD_W;
                bg_skip_l[y] = (int16_t)l;
                bg_skip_r[y] = (int16_t)rr;
                if (cx0 < 0) cx0 = 0;
                if (cx1 > (int32_t)LCD_W) cx1 = (int32_t)LCD_W;
                if (cx1 > cx0)
                {
                    cube_span_l[y] = (int16_t)cx0;
                    cube_span_r[y] = (int16_t)cx1;
                }
            }
            else
            {
                bg_skip_l[y] = 0;
                bg_skip_r[y] = (int16_t)LCD_W;
            }
        }
    }

    {
        int32_t y;
        uint32_t b;

        for (y = 0; y < (int32_t)LCD_H; y++)
        {
            int32_t l = (int32_t)LCD_W, r = 0;
            int32_t dy;

            for (dy = -2; dy <= 2; dy++)
            {
                int32_t yy = y + dy;

                if ((yy >= 0) && (yy < (int32_t)LCD_H))
                {
                    if (cube_span_r[yy] > cube_span_l[yy])
                    {
                        if ((int32_t)cube_span_l[yy] < l) l = cube_span_l[yy];
                        if ((int32_t)cube_span_r[yy] > r) r = cube_span_r[yy];
                    }
                }
            }
            cube_cur_l[y] = (int16_t)l;
            cube_cur_r[y] = (int16_t)r;
        }

        cube_job_count = 0U;
        if (cube_full_refresh != 0U)
        {
            for (b = 0U; b < CUBE_BAND_COUNT; b++)
            {
                cube_job_t *job = &cube_jobs[cube_job_count++];

                job->band = (uint16_t)b;
                job->x0 = 0;
                job->x1 = (int16_t)LCD_W;
            }
        }
        else
        {
            for (b = 0U; b < CUBE_BAND_COUNT; b++)
            {
                int32_t y0 = (int32_t)cube_band_y0(b);
                int32_t rows = (int32_t)cube_band_rows(b);
                int32_t l = (int32_t)LCD_W, r = 0;
                int32_t yy;

                for (yy = y0; yy < y0 + rows; yy++)
                {
                    if (cube_cur_r[yy] > cube_cur_l[yy])
                    {
                        if ((int32_t)cube_cur_l[yy] < l) l = cube_cur_l[yy];
                        if ((int32_t)cube_cur_r[yy] > r) r = cube_cur_r[yy];
                    }
                    if (cube_prev_r[yy] > cube_prev_l[yy])
                    {
                        if ((int32_t)cube_prev_l[yy] < l) l = cube_prev_l[yy];
                        if ((int32_t)cube_prev_r[yy] > r) r = cube_prev_r[yy];
                    }
                }
                if (r > l)
                {
                    cube_job_t *job = &cube_jobs[cube_job_count++];

                    job->band = (uint16_t)b;
                    job->x0 = (int16_t)l;
                    job->x1 = (int16_t)r;
                }
            }
        }

        for (y = 0; y < (int32_t)LCD_H; y++)
        {
            cube_prev_l[y] = cube_cur_l[y];
            cube_prev_r[y] = cube_cur_r[y];
        }
    }
}

#if CUBE_BEVEL_ENABLE
/*********************************************************************
 * @fn      cube_bevel_band
 *
 * @brief   Apply bevel edge shading to one render band.
 *
 * @param   dst - band destination buffer
 * @param   band_y0 - band first row
 * @param   band_y1 - band last row
 *
 * @return  none
 */
static __attribute__((optimize("O2")))
void cube_bevel_band(uint16_t *dst, int32_t band_y0, int32_t band_y1)
{
    uint32_t k, e, l;
    int16_t xlo[CUBE_BAND_H], xhi[CUBE_BAND_H];
    int32_t r;

    for (r = 0; r < (int32_t)CUBE_BAND_H; r++)
    {
        xlo[r] = (int16_t)LCD_W;
        xhi[r] = -1;
    }
    for (k = 0U; k < vis_count; k++)
    {
        for (e = 0U; e < 4U; e++)
        {
            const cube_bevel_t *bv = &vis_bevel[k][e];
            int32_t yfirst, ylast, y;

            if (bv->valid == 0U)
            {
                continue;
            }
            yfirst = (bv->ymin + 65535) >> 16;
            ylast = bv->ymax >> 16;
            if (yfirst < band_y0)
            {
                yfirst = band_y0;
            }
            if (ylast > band_y1)
            {
                ylast = band_y1;
            }
            if (yfirst > ylast)
            {
                continue;
            }

            {
            const int32_t rim = (int32_t)vis_bev_scale[k][e][0];

            for (y = yfirst; y <= ylast; y++)
            {
                int32_t yq = y << 16;
                int32_t xmin = 0x7FFFFFFF, xmax = -0x7FFFFFFF;
                int32_t cnt = 0, x, x0, x1;
                int32_t ybase = bv->ny16 * y + bv->dconst;
                int8_t *acc = &bevel_acc[(uint32_t)(y - band_y0) * LCD_W];

                for (l = 0U; l < 4U; l++)
                {
                    const cube_line_t *ln = &bv->line[l];

                    if ((ln->valid == 0U) || (yq < ln->ymin) || (yq >= ln->ymax))
                    {
                        continue;
                    }
                    {
                        int32_t xq = ln->x0 +
                            (int32_t)(((int64_t)(yq - ln->ymin) * ln->slope) >> 16);

                        if (xq < xmin)
                        {
                            xmin = xq;
                        }
                        if (xq > xmax)
                        {
                            xmax = xq;
                        }
                        cnt++;
                    }
                }
                if (cnt < 2)
                {
                    continue;
                }

                x0 = (xmin + 65535) >> 16;
                x1 = xmax >> 16;
                if (x0 < 0)
                {
                    x0 = 0;
                }
                if (x1 > (int32_t)LCD_W - 1)
                {
                    x1 = (int32_t)LCD_W - 1;
                }

                {
                    int32_t d = bv->nx16 * x0 + ybase;
                    int32_t nxstep = bv->nx16;
                    const int32_t dmax = (int32_t)CUBE_BEVEL_W << 16;

                    for (x = x0; x <= x1; x++, d += nxstep)
                    {
                        int32_t w;

                        if ((uint32_t)d >= (uint32_t)dmax)
                        {
                            continue;
                        }
                        w = rim * (int32_t)cube_bev_prof[(uint32_t)d >> CUBE_BEVEL_T8_SHIFT];
                        w = (w >= 0) ? ((w + 128) >> 8) : -(((-w) + 128) >> 8);
                        if (w != 0)
                        {
                            int32_t aw = (w < 0) ? -w : w;
                            int32_t old = (int32_t)acc[x];
                            int32_t aold = (old < 0) ? -old : old;

                            if (aw > aold)
                            {
                                acc[x] = (int8_t)w;
                                if (x < (int32_t)xlo[y - band_y0]) xlo[y - band_y0] = (int16_t)x;
                                if (x > (int32_t)xhi[y - band_y0]) xhi[y - band_y0] = (int16_t)x;
                            }
                        }
                    }
                }
            }
            }
        }
    }

    for (r = 0; r < (int32_t)CUBE_BAND_H; r++)
    {
        int32_t x0 = (int32_t)xlo[r], x1 = (int32_t)xhi[r];
        uint16_t *row;
        int8_t *acc;
        int32_t x;

        if (x1 < x0)
        {
            continue;
        }
        row = dst + (uint32_t)r * LCD_W;
        acc = &bevel_acc[(uint32_t)r * LCD_W];
        for (x = x0; x <= x1; x++)
        {
            int32_t w = (int32_t)acc[x];

            if (w == 0)
            {
                continue;
            }
            acc[x] = 0;
            {
                uint32_t c = row[x];
                int32_t f = 256 + w;
                int32_t cr = ((int32_t)((c >> 11) & 31U) * f + 128) >> 8;
                int32_t cg = ((int32_t)((c >> 5) & 63U) * f + 128) >> 8;
                int32_t cb = ((int32_t)(c & 31U) * f + 128) >> 8;

                if (cr > 31) cr = 31;
                if (cg > 63) cg = 63;
                if (cb > 31) cb = 31;
                row[x] = (uint16_t)((cr << 11) | (cg << 5) | cb);
            }
        }
    }
}
#endif

/*********************************************************************
 * @fn      cube_tex_rg
 *
 * @brief   Pack RGB565 red and green fields for weighted filtering.
 *
 * @param   c - RGB565 texel
 *
 * @return  packed RG value
 */
static __attribute__((always_inline)) inline uint32_t cube_tex_rg(uint16_t c)
{
    return ((uint32_t)c >> 11) | (((uint32_t)c & 0x07E0U) << 5);
}

/*********************************************************************
 * @fn      cube_tex_out
 *
 * @brief   Pack filtered RG and blue channels back to RGB565.
 *
 * @param   rg - packed filtered red/green
 * @param   b - filtered blue channel
 *
 * @return  RGB565 color
 */
static __attribute__((always_inline)) inline uint16_t cube_tex_out(uint32_t rg, uint32_t b)
{
    return (uint16_t)(((rg << 6) & 0xF800U) |
                      ((rg >> 10) & 0x07E0U) |
                      ((b >> 5) & 0x1FU));
}

/*********************************************************************
 * @fn      cube_tex_filter
 *
 * @brief   Filter four texels with the 3-tap barycentric approximation.
 *
 * @param   p0 - top-left texel pointer
 * @param   stride - texel row stride
 * @param   t8u - texture u coordinate, Q8
 * @param   t8v - texture v coordinate, Q8
 * @param   c00 - top-left texel
 * @param   c01 - top-right texel
 * @param   c10 - bottom-left texel
 *
 * @return  filtered RGB565 color
 */
static __attribute__((always_inline)) inline uint16_t cube_tex_filter(const uint16_t *p0,
                                                                      uint32_t stride,
                                                                      uint32_t t8u,
                                                                      uint32_t t8v,
                                                                      uint16_t c00,
                                                                      uint16_t c01,
                                                                      uint16_t c10)
{

    uint16_t c11 = p0[stride + 1U];
    uint32_t fu = (t8u & 255U) >> 3;
    uint32_t fv = (t8v & 255U) >> 3;
    uint32_t wa, wb, wc, ar, br, cr, acc_rg, acc_b;
    uint16_t ca;

    if(fu + fv <= 32U)
    {
        ca = c00;
        wa = 32U - fu - fv;
        wb = fu;
        wc = fv;
    }
    else
    {
        ca = c11;
        wa = fu + fv - 32U;
        wb = 32U - fv;
        wc = 32U - fu;
    }
    ar = cube_tex_rg(ca);
    br = cube_tex_rg(c01);
    cr = cube_tex_rg(c10);
    acc_rg = ar * wa + br * wb + cr * wc;
    acc_b = (uint32_t)(ca & 31U) * wa +
            (uint32_t)(c01 & 31U) * wb +
            (uint32_t)(c10 & 31U) * wc;
    return cube_tex_out(acc_rg, acc_b);
}

/*********************************************************************
 * @fn      cube_tex_sample_level
 *
 * @brief   Sample one mip level with a flat-color fast path.
 *
 * @param   p0 - texel pointer
 * @param   stride - row stride
 * @param   t8u - texture u coordinate, Q8
 * @param   t8v - texture v coordinate, Q8
 *
 * @return  sampled RGB565 color
 */
static __attribute__((always_inline)) inline uint16_t cube_tex_sample_level(
    const uint16_t * restrict p0,
    uint32_t stride,
    uint32_t t8u,
    uint32_t t8v)
{
    uint16_t c00 = p0[0];
    uint16_t c01 = p0[1];
    uint16_t c10 = p0[stride];

    if (((c00 ^ c01) | (c00 ^ c10)) == 0U)
    {
        return c00;
    }
    return cube_tex_filter(p0, stride, t8u, t8v, c00, c01, c10);
}

/*********************************************************************
 * @fn      cube_tex_lerp565
 *
 * @brief   Interpolate two RGB565 colors with a Q8 weight.
 *
 * @param   a - first color
 * @param   b - second color
 * @param   w - weight 0..256
 *
 * @return  interpolated RGB565 color
 */
static __attribute__((always_inline)) inline uint16_t cube_tex_lerp565(
    uint16_t a, uint16_t b, uint32_t w)
{
    uint32_t iw = 256U - w;
    uint32_t r = ((((uint32_t)a >> 11) & 31U) * iw +
                  (((uint32_t)b >> 11) & 31U) * w + 128U) >> 8;
    uint32_t g = ((((uint32_t)a >> 5) & 63U) * iw +
                  (((uint32_t)b >> 5) & 63U) * w + 128U) >> 8;
    uint32_t bl = (((uint32_t)a & 31U) * iw +
                   ((uint32_t)b & 31U) * w + 128U) >> 8;

    return (uint16_t)((r << 11) | (g << 5) | bl);
}

/*********************************************************************
 * @fn      draw_texel_pixel
 *
 * @brief   Draw one textured, shaded and dithered pixel.
 *
 * @param   dstp - destination pixel
 * @param   xrel - pixel x offset within span
 * @param   p0 - base mip texel pointer
 * @param   p1 - next mip texel pointer
 * @param   stride - base mip row stride
 * @param   stride1 - next mip row stride
 * @param   t8u - texture u coordinate, Q8
 * @param   t8v - texture v coordinate, Q8
 * @param   frac - trilinear blend weight 0..256
 * @param   white_dith - dithered white table
 * @param   dith_row - dither row table
 * @param   dith_base - dither x phase
 * @param   rl - red shade table
 * @param   gl - green shade table
 * @param   bl - blue shade table
 *
 * @return  none
 */
static __attribute__((always_inline)) inline void draw_texel_pixel(
    uint16_t * restrict dstp,
    uint32_t xrel,
    const uint16_t * restrict p0,
    const uint16_t * restrict p1,
    uint32_t stride,
    uint32_t stride1,
    uint32_t t8u,
    uint32_t t8v,
    uint32_t frac,
    const uint16_t * restrict white_dith,
    const uint32_t * restrict dith_row,
    uint32_t dith_base,
    const uint16_t * restrict rl,
    const uint16_t * restrict gl,
    const uint16_t * restrict bl)
{
    uint16_t c;
    uint32_t th;

    if (frac == 0U)
    {
        c = cube_tex_sample_level(p0, stride, t8u, t8v);
    }
    else
    {
        uint16_t c1 = cube_tex_sample_level(p0, stride, t8u, t8v);
        uint16_t c2 = cube_tex_sample_level(p1, stride1, t8u >> 1, t8v >> 1);

        c = (c1 == c2) ? c1 : cube_tex_lerp565(c1, c2, frac);
    }
    if (c == 0U)
    {
        *dstp = 0U;
        return;
    }
    th = dith_row[(xrel + dith_base) & 15U];
    if (c == 0xFFFFU)
    {
        *dstp = white_dith[th & 255U];
        return;
    }
    {
        uint32_t rq = (uint32_t)rl[c >> 11] + th;
        uint32_t gq = (uint32_t)gl[(c >> 5) & 63U] + th;
        uint32_t bq = (uint32_t)bl[c & 31U] + th;

        *dstp = (uint16_t)((((rq >> 8) & 0x1FU) << 11) |
                           (((gq >> 8) & 0x3FU) << 5) |
                           ((bq >> 8) & 0x1FU));
    }
}


/*********************************************************************
 * @fn      draw_textured_row
 *
 * @brief   Rasterize one perspective-correct textured span on a scanline.
 *
 * @param   row - destination scanline
 * @param   xl16 - left span edge, Q16
 * @param   xr16 - right span edge, Q16
 * @param   sul - left u/z
 * @param   svl - left v/z
 * @param   swl - left 1/z
 * @param   sur - right u/z
 * @param   svr - right v/z
 * @param   swr - right 1/z
 * @param   tex - face texture base pointer
 * @param   rl - red shade table
 * @param   gl - green shade table
 * @param   bl - blue shade table
 * @param   white_dith - dithered white table
 * @param   dith_row - dither row table
 * @param   dith8 - byte dither row
 *
 * @return  none
 */
static __attribute__((noinline)) void draw_textured_row(uint16_t *restrict row,
                                                        int32_t xl16, int32_t xr16,
                                                        int32_t sul, int32_t svl, int32_t swl,
                                                        int32_t sur, int32_t svr, int32_t swr,
                                                        const uint16_t *restrict tex,
                                                        const uint16_t *restrict tex_ram,
                                                        const uint16_t *restrict rl,
                                                        const uint16_t *restrict gl,
                                                        const uint16_t *restrict bl,
                                                        const uint16_t *restrict white_dith,
                                                        const uint32_t *restrict dith_row,
                                                        const uint8_t *restrict dith8)
{
    int32_t x0 = (xl16 + 65535) >> 16;
    int32_t x1 = xr16 >> 16;
    int32_t dx16, ul, vl, ur, vr;
    const uint16_t *mtex;
    const uint16_t *mtex1 = 0;
    uint32_t level, stride, stride1 = 0U, frac = 0U;
    int32_t adx, off16;
    int32_t dsu4, dsv4, dsw4;
    int32_t su4, sv4, sw4;

    (void)tex;

    if(x1 < 0 || x0 > (int32_t)LCD_W - 1)
    {
        return;
    }
    if(x0 < 0)
        x0 = 0;
    if(x1 > (int32_t)LCD_W - 1)
        x1 = (int32_t)LCD_W - 1;
    if(x0 > x1)
    {
        return;
    }
    if((swl <= 0) || (swr <= 0))
    {
        return;
    }

    {
        uint32_t il = cube_sw_inv[((uint32_t)swl >> 4) < CUBE_SW_INV_N ? ((uint32_t)swl >> 4) : (CUBE_SW_INV_N - 1U)];
        uint32_t ir = cube_sw_inv[((uint32_t)swr >> 4) < CUBE_SW_INV_N ? ((uint32_t)swr >> 4) : (CUBE_SW_INV_N - 1U)];

        ul = (int32_t)(((int64_t)sul * (int32_t)il) >> 16);
        vl = (int32_t)(((int64_t)svl * (int32_t)il) >> 16);
        ur = (int32_t)(((int64_t)sur * (int32_t)ir) >> 16);
        vr = (int32_t)(((int64_t)svr * (int32_t)ir) >> 16);
    }

    dx16 = xr16 - xl16;
    if(dx16 <= 0)
    {
        return;
    }

    {
        uint32_t du = (uint32_t)((ul < ur) ? (ur - ul) : (ul - ur));
        uint32_t dv = (uint32_t)((vl < vr) ? (vr - vl) : (vl - vr));
        uint32_t lhs = ((du > dv) ? du : dv) * (uint32_t)CUBE_TEX_W;

        level = 0U;
        while((level < (CUBE_TEX_MIPS - 1U)) &&
              (lhs >= ((uint32_t)dx16 << (level + 1U))))
        {
            level++;
        }
        mtex = tex_ram + cube_tex_mip_delta[level];
        stride = cube_tex_mip_stride[level];
        if(level < (CUBE_TEX_MIPS - 1U))
        {
            uint32_t ratio8 = ((lhs >> level) << 8) / (uint32_t)dx16;

            if(ratio8 > 256U)
            {
                frac = ratio8 - 256U;
                if(frac != 0U)
                {
                    mtex1 = tex_ram + cube_tex_mip_delta[level + 1U];
                    stride1 = cube_tex_mip_stride[level + 1U];
                }
            }
        }
    }

    adx = dx16 >> 8;
    if(adx <= 0)
    {
        return;
    }
    {
        int32_t d = sur - sul;
        uint32_t mag = ((uint32_t)((d < 0) ? -d : d) << 12);

        mag = (mag + (uint32_t)(adx >> 1)) / (uint32_t)adx;
        dsu4 = (d < 0) ? -(int32_t)mag : (int32_t)mag;

        d = svr - svl;
        mag = ((uint32_t)((d < 0) ? -d : d) << 12);
        mag = (mag + (uint32_t)(adx >> 1)) / (uint32_t)adx;
        dsv4 = (d < 0) ? -(int32_t)mag : (int32_t)mag;

        d = swr - swl;
        mag = ((uint32_t)((d < 0) ? -d : d) << 12);
        mag = (mag + (uint32_t)(adx >> 1)) / (uint32_t)adx;
        dsw4 = (d < 0) ? -(int32_t)mag : (int32_t)mag;
    }

    off16 = (x0 << 16) - xl16;
    su4 = (sul << 4) + (int32_t)((((int64_t)dsu4 * off16) + 32768) >> 16);
    sv4 = (svl << 4) + (int32_t)((((int64_t)dsv4 * off16) + 32768) >> 16);
    sw4 = (swl << 4) + (int32_t)((((int64_t)dsw4 * off16) + 32768) >> 16);

    {
        uint32_t tshift = 14U + level;
        uint32_t count = (uint32_t)(x1 - x0) + 1U;
        uint32_t dith_base = (uint32_t)x0 & 15U;
        int32_t x;
        uint16_t *dstp = row + x0;

        (void)dith8;
        for(x = 0; x < (int32_t)count; x++, dstp++, su4 += dsu4, sv4 += dsv4, sw4 += dsw4)
        {
            uint32_t inv = cube_inv_tab[(uint32_t)sw4 >> 8];
            uint32_t t8u = (uint32_t)(su4 * (int32_t)inv) >> tshift;
            uint32_t t8v = (uint32_t)(sv4 * (int32_t)inv) >> tshift;
            const uint16_t *p0;
            const uint16_t *p1 = 0;

            {
                const uint32_t t8_max = (uint32_t)CUBE_TEX_W * 256U - 1U;

                if(t8u > t8_max)
                    t8u = t8_max;
                if(t8v > t8_max)
                    t8v = t8_max;
            }
            p0 = mtex + (int32_t)(t8v >> 8) * (int32_t)stride + (int32_t)(t8u >> 8);
            if(frac != 0U)
            {
                p1 = mtex1 + (int32_t)(t8v >> 9) * (int32_t)stride1 + (int32_t)(t8u >> 9);
            }
            draw_texel_pixel(dstp, (uint32_t)x, p0, p1, stride, stride1,
                             t8u, t8v, frac,
                             white_dith, dith_row, dith_base, rl, gl, bl);
        }
    }
}

/*********************************************************************
 * @fn      cube_render_band
 *
 * @brief   Render one band of the cube scene into a destination buffer.
 *
 * @param   band - band index
 * @param   dst - destination band buffer
 *
 * @return  none
 */
static void cube_render_band(uint32_t band, uint16_t *dst)
{
    int32_t y0 = (int32_t)cube_band_y0(band);
    int32_t bh = (int32_t)cube_band_rows(band);
    int32_t y1;
    uint32_t k;
#if CUBE_DEBUG_PIPELINE
    uint32_t dbg_t0 = CUBE_PIPE_NOW();
#endif

    y1 = y0 + bh - 1;

    bg_fill_band(dst, (uint32_t)y0, (uint32_t)bh);

    for (k = 0U; k < vis_count; k++)
    {
        const cube_edge_t *ed = vis_edge[k];
        const uint16_t *tex = vis_tex[k];
        const uint16_t *tex_ram = vis_tex_ram[k];
        const uint16_t *rl = vis_rlut[k];
        const uint16_t *gl = vis_glut[k];
        const uint16_t *bl = vis_blut[k];
        int32_t r;
        uint32_t e;

        for (r = 0; r < bh; r++)
        {
            int32_t y = y0 + r;
            int32_t have_l = 0, have_r = 0;
            cube_dma_pump();
            int32_t lx16 = 0, rx16 = 0;
            int32_t lsu = 0, lsv = 0, lsw = 0;
            int32_t rsu = 0, rsv = 0, rsw = 0;

            for (e = 0U; e < 4U; e++)
            {
                const cube_edge_t *q = &ed[e];
                int32_t dy, x16, su, sv, sw;

                if ((q->valid == 0U) || (y < (int32_t)q->ya) || (y > (int32_t)q->yb))
                {
                    continue;
                }
                dy = y - (int32_t)q->ya;
 
                x16 = q->xa16 + q->sx * dy;
                su = q->su0 + ((q->ssu * dy) >> 8);
                sv = q->sv0 + ((q->ssv * dy) >> 8);
                sw = q->sw0 + ((q->ssw * dy) >> 8);

                if ((have_l == 0) || (x16 < lx16))
                {
                    lx16 = x16;
                    lsu = su;
                    lsv = sv;
                    lsw = sw;
                    have_l = 1;
                }
                if ((have_r == 0) || (x16 > rx16))
                {
                    rx16 = x16;
                    rsu = su;
                    rsv = sv;
                    rsw = sw;
                    have_r = 1;
                }
            }

            if ((have_l != 0) && (rx16 > lx16))
            {
                draw_textured_row(dst + (uint32_t)r * LCD_W,
                                  lx16, rx16,
                                  lsu, lsv, lsw,
                                  rsu, rsv, rsw,
                                  tex, tex_ram, rl, gl, bl,
                                  vis_white_dith[k],
                                  CUBE_DITH_ROW(y),
                                  &cube_bayer16[(uint32_t)y & 15U][0]);
            }
        }

    }

#if CUBE_BEVEL_ENABLE
    if (cube_bevel_on != 0U)
    {
        cube_bevel_band(dst, y0, y1);
    }
#endif

    {
        uint32_t li;

        for (li = 0U; li < seam_line_n; li++)
        {
            cube_seam_edge(dst, &seam_lines[li], y0, y1);
        }
        for (li = 0U; li < aa_line_n; li++)
        {
            cube_aa_edge(dst, &aa_lines[li], y0, y1);
        }

#if CUBE_OUTLINE_ENABLE
        for (li = 0U; li < CUBE_OUTLINE_EDGES; li++)
        {
            const cube_outline_edge_t *ol = &outline_lines[li];

            if (ol->valid != 0U)
            {
                cube_outline_line(dst, ol->xa, ol->ya, ol->xb, ol->yb,
                                  ol->ex, ol->ey, ol->adx, ol->ady,
                                  ol->len, ol->len2,
                                  ol->recip, y0, y1, ol->gray, ol->alpha);
            }
        }
#endif

    }

#if CUBE_DEBUG_PIPELINE
    pipe_stats.render_ticks += CUBE_PIPE_NOW() - dbg_t0;
#endif
}

/*********************************************************************
 * @fn      cube_render_job
 *
 * @brief   Render one dirty band job and pack its rectangle in place.
 *
 * @param   j - job index
 *
 * @return  none
 */
static void cube_render_job(uint32_t j)
{
    const cube_job_t *job = &cube_jobs[j];
    uint16_t *buf = band_buf[j % CUBE_BAND_BUFS];
    uint32_t rows = cube_band_rows(job->band);
    uint32_t x0 = (uint32_t)job->x0;
    uint32_t w = (uint32_t)(job->x1 - job->x0);

    cube_render_band((uint32_t)job->band, buf);

    if ((x0 != 0U) || (w != (uint32_t)LCD_W))
    {
        uint32_t r;

        for (r = 0U; r < rows; r++)
        {
            uint16_t *src = &buf[r * LCD_W + x0];
            uint16_t *dst = &buf[r * w];
            uint32_t c;

            for (c = 0U; c < w; c++)
            {
                dst[c] = src[c];
            }
        }
    }
}

#define CUBE_RUN_HOOK()                                  \
    do                                                   \
    {                                                    \
        if (overlap_hook != 0)                           \
        {                                                \
            overlap_hook();                              \
        }                                                \
    } while (0)
#define CUBE_PREPARE()  cube_prepare()
#if CUBE_DEBUG_PIPELINE
#define CUBE_DMA_WAIT()                                  \
    do                                                   \
    {                                                    \
        LCD_RectStreamWait();                            \
        pipe_flush_stop();                               \
    } while (0)
#else
#define CUBE_DMA_WAIT()  LCD_RectStreamWait()
#endif

/*********************************************************************
 * @fn      cube3d_render_frame
 *
 * @brief   Render and stream one complete frame through the job pipeline.
 *
 * @param   overlap_hook - optional touch poll callback run during DMA waits
 *
 * @return  none
 */
void cube3d_render_frame(void (*overlap_hook)(void))
{
    CUBE_PREPARE();

    if ((cube_full_refresh == 0U) && (cube_bg_patch_dirty != 0U))
    {
        cube_send_bg_patches();
    }

    pipe_send = 0U;
    pipe_prod = 0U;
    pipe_dma = 0U;
    pipe_pump = 1U;
    while (pipe_send < cube_job_count)
    {
        if (pipe_dma == 0U)
        {
            if (pipe_send < pipe_prod)
            {
                pipe_arm_job(pipe_send);
                pipe_send++;
                continue;
            }
            if (pipe_prod < cube_job_count)
            {
                cube_render_job(pipe_prod);
                pipe_prod++;
                CUBE_RUN_HOOK();
                continue;
            }
        }
        else if ((pipe_prod < cube_job_count) &&
                ((pipe_prod - pipe_send) < (CUBE_BAND_BUFS - 1U)))
        {
            cube_render_job(pipe_prod);
            pipe_prod++;
            CUBE_RUN_HOOK();
            continue;
        }
        if (pipe_dma != 0U)
        {
            CUBE_RUN_HOOK();
            CUBE_DMA_WAIT();
            pipe_dma = 0U;
        }
    }
    pipe_pump = 0U;
    if (pipe_dma != 0U)
    {
        CUBE_RUN_HOOK();
        CUBE_DMA_WAIT();
        pipe_dma = 0U;
    }
    CUBE_RUN_HOOK();
#if CUBE_DEBUG_PIPELINE
    pipe_stats.frames++;
#endif
}

