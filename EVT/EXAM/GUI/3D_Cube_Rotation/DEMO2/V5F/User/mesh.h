/*********************************************************************
 * File Name          : mesh.h
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : Mesh407 mesh renderer interface: loading, projection, lighting and strip rasterization.
 *********************************************************************
 * Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 ********************************************************************/
#ifndef MESH_H
#define MESH_H
#include <stdint.h>

/*
 * Public mesh renderer interface.
 * Buffer dimensions follow model.h by default; MESH_GENERIC / MESH_IMPORT are also supported.
 * Wide screens (>320) use 8-row strips to save RAM.
 */
#if !defined(__wasm__) && !defined(MESH_IMPORT) && !defined(MESH_GENERIC) && !defined(MESH_FIT_MODEL)
#define MESH_FIT_MODEL
#endif
#define MESH_LIMITS_ONLY
#ifdef MESH_IMPORT
#include <active_model.h>
#elif defined(MESH_FIT_MODEL)
#include <model.h>
#endif
#undef MESH_LIMITS_ONLY

#ifndef MESH_LCD_WIDTH
#define MESH_LCD_WIDTH 320
#define MESH_LCD_HEIGHT 240
#endif
#ifndef MESH_ALLOW_OUTSIDE
#define MESH_ALLOW_OUTSIDE 0
#endif
#if defined(MESH_IMPORT) || defined(MESH_FIT_MODEL)
#if MESH_LCD_WIDTH > 480
#define MESH_MAX_WIDTH 480
#elif MESH_LCD_WIDTH < 208
#define MESH_MAX_WIDTH 208
#else
#define MESH_MAX_WIDTH MESH_LCD_WIDTH
#endif
#if MESH_LCD_HEIGHT > 480
#define MESH_MAX_HEIGHT 480
#elif MESH_LCD_HEIGHT < 224
#define MESH_MAX_HEIGHT 224
#else
#define MESH_MAX_HEIGHT MESH_LCD_HEIGHT
#endif
#elif defined(__wasm__)
#define MESH_MAX_WIDTH 480
#define MESH_MAX_HEIGHT 480
#else
#define MESH_MAX_WIDTH 320
#define MESH_MAX_HEIGHT 240
#endif

#define MESH_WIDTH 208
#if MESH_MAX_WIDTH > 320 && (defined(MESH_IMPORT) || defined(MESH_FIT_MODEL))
#define MESH_ROWS 8
#else
#define MESH_ROWS 16
#endif
#define MESH_HEIGHT 224

/* Practical RAM limit for V407 (about 135 KiB available) */
#define MESH_VERTICES 4096
#define MESH_FACES 8192
#define MESH_MATERIALS 255

/* Bit 0 reserved for older model headers. */
#define MESH_FLAG_FLAT    (1u << 1) /* Face-normal lighting */
#define MESH_FLAG_SPIN    (1u << 2) /* Idle spin */
#define MESH_FLAG_EDGE    (1u << 3) /* Edge anti-aliasing */
#define MESH_FLAG_SSAA    (1u << 4) /* 2x supersampling */
#define MESH_FLAG_SOFT    (1u << 5) /* Soft lighting */
#define MESH_FLAG_UNLIT   (1u << 6) /* Unlit */
#define MESH_FLAG_SSAA4   (1u << 7) /* 4x supersampling (takes priority over 2x SSAA) */

/* Axis-aligned rectangle (screen or viewport pixels) */
typedef struct {
    int x;
    int y;
    int width;
    int height;
} MeshRect;

/* RGB565 row fill callback; x/y are relative to the 3D viewport */
typedef void (*MeshFill)(void *ctx, int x, int y, uint16_t *dst, int width);

/* Load Mesh407 binary; storage must remain valid. Returns 1 on success, 0 on failure */
int mesh_load(const uint8_t *bytes, unsigned length);

/* Feature flags of the most recent successful load */
int mesh_get_flags(void);

/* Model radius / scale hint */
int mesh_get_scale(void);

/* Default yaw/pitch from the header, in 0.1 degree units */
int mesh_get_start_yaw(void);
int mesh_get_start_pitch(void);

/* Set the raster viewport; returns 0 if out of range */
int mesh_viewport(int width, int height);

/* LCD position of the viewport top-left (the model projects from an LCD anchor, so it stays put when the frame moves) */
void mesh_view_origin(int x, int y);

/* Disable expensive AA / bloom during fast motion */
void mesh_set_fast(int active);

/* Material visibility masks have four slots. */
#define MESH_STATE_DEFAULT 0
#define MESH_STATE_PRESSED 1

/*
 * Project the loaded mesh.
 * yaw/pitch: 0.1 degree; scale_*: 1024 = 1.0; center_y: LCD pixels;
 * state: 0-3, corresponding to material visibility bits.
 */
void mesh_prepare(int yaw, int pitch, int scale_x, int scale_y, int center_y, int state);

/* Viewport bounding box from the latest prepare */
MeshRect mesh_bounds(void);

/* Rasterize a MESH_ROWS-high strip, writing into dst from viewport row y */
void mesh_layer(int y, uint16_t *dst, MeshFill background, void *context);

/* Convenience strip without a background callback (output is big-endian RGB565) */
void mesh_strip(int y, uint16_t *out);

#endif
