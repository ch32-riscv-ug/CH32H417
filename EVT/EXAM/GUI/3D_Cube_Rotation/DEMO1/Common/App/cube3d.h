/********************************** (C) COPYRIGHT *******************************
* File Name          : cube3d.h
* Author             : WCH
* Version            : V1.0.0
* Date               : 2026/12/29
* Description        : Fixed point 3D textured cube renderer interface.
*********************************************************************************
* Copyright (c) 2021 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#ifndef __CUBE3D_H
#define __CUBE3D_H

#include "ch32h417.h"

/* 1 = collect pipeline stats and print via main loop; 0 = no debug code. */
#ifndef CUBE_DEBUG_PIPELINE
#define CUBE_DEBUG_PIPELINE 0
#endif

#if CUBE_DEBUG_PIPELINE
typedef struct
{
    uint32_t frames;
    uint32_t render_ticks;   /* CPU time spent rasterising bands */
    uint32_t flush_ticks;    /* total screen flush DMA busy time */
} cube3d_pipe_stats_t;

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
void cube3d_pipe_stats_read(cube3d_pipe_stats_t *out, uint8_t reset);

/*********************************************************************
 * @fn      cube3d_pipe_stats_poll
 *
 * @brief   Print the collected pipeline statistics once every 500 ms.
 *
 * @return  none
 */
void cube3d_pipe_stats_poll(void);
#endif

/* 1 = face lighting/shadow shading; 0 = unlit (original texture colours). */
#ifndef CUBE_SHADOW_ENABLE
#define CUBE_SHADOW_ENABLE 1
#endif

/* 1 = draw a soft gray outline around visible cube edges. */
#ifndef CUBE_OUTLINE_ENABLE
#define CUBE_OUTLINE_ENABLE 1
#endif

/* 1 = bevel edge shading enabled at startup (long-press toggles);
 * 0 = compile out bevel code completely. */
#ifndef CUBE_BEVEL_ENABLE
#define CUBE_BEVEL_ENABLE 0
#endif

/* 1 = double-tap switches holo / blank (black) background. */
#ifndef CUBE_BG_DOUBLE_TAP
#define CUBE_BG_DOUBLE_TAP 1
#endif

/* Binary angle units per touch pixel delta (65536 units = 360 degrees). */
#ifndef CUBE_ANGLE_PER_PX
#define CUBE_ANGLE_PER_PX 90
#endif

/* Periodic full-screen refresh interval in frames for residual correction.
 * 0 disables the periodic full refresh. */
#ifndef CUBE_FULL_REFRESH_INTERVAL
#define CUBE_FULL_REFRESH_INTERVAL 300U
#endif

/* 1 = slowly auto-rotate the cube after it has been idle. */
#ifndef CUBE_IDLE_SPIN_ENABLE
#define CUBE_IDLE_SPIN_ENABLE 1
#endif

/* Idle frames before auto rotation starts . */
#ifndef CUBE_IDLE_SPIN_DELAY
#define CUBE_IDLE_SPIN_DELAY 15U
#endif

/* Binary angle units per frame */
#ifndef CUBE_IDLE_SPIN_STEP
#define CUBE_IDLE_SPIN_STEP 65
#endif

/* Idle auto-spin direction:
 * 1 = left, 2 = right, 3 = up, 4 = down. */
#ifndef CUBE_IDLE_SPIN_DIR
#define CUBE_IDLE_SPIN_DIR 2
#endif

/* Initial cube orientation after power-on, in degrees.
 * Pre-multiplied in X -> Y -> Z order. */
#ifndef CUBE_INIT_X_DEG
#define CUBE_INIT_X_DEG (-24)
#endif
#ifndef CUBE_INIT_Y_DEG
#define CUBE_INIT_Y_DEG 30
#endif
#ifndef CUBE_INIT_Z_DEG
#define CUBE_INIT_Z_DEG 0
#endif

/* Main light source position:
 * 0 = top-left, 1 = top-right, 2 = bottom-left, 3 = bottom-right,
 * 4 = top, 5 = bottom, 6 = left, 7 = right.
 */
#define CUBE_LIGHT_POS_TOP_LEFT     0U
#define CUBE_LIGHT_POS_TOP_RIGHT    1U
#define CUBE_LIGHT_POS_BOTTOM_LEFT  2U
#define CUBE_LIGHT_POS_BOTTOM_RIGHT 3U
#define CUBE_LIGHT_POS_TOP          4U
#define CUBE_LIGHT_POS_BOTTOM       5U
#define CUBE_LIGHT_POS_LEFT         6U
#define CUBE_LIGHT_POS_RIGHT        7U

#ifndef CUBE_LIGHT_POS
#define CUBE_LIGHT_POS CUBE_LIGHT_POS_TOP_LEFT
#endif

/*********************************************************************
 * @fn      cube3d_init
 *
 * @brief   Initialize all cube renderer state, tables and background data.
 *
 * @return  none
 */
void cube3d_init(void);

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
void cube3d_rotate(int32_t dx, int32_t dy);

/*********************************************************************
 * @fn      cube3d_drag_begin
 *
 * @brief   Begin a touch drag interaction and stop inertia.
 *
 * @return  none
 */
void cube3d_drag_begin(void);

/*********************************************************************
 * @fn      cube3d_drag_end
 *
 * @brief   End a touch drag interaction and hand off to inertia.
 *
 * @return  none
 */
void cube3d_drag_end(void);

/*********************************************************************
 * @fn      cube3d_toggle_bevel
 *
 * @brief   Toggle the bevel shading state when enabled.
 *
 * @return  current bevel state
 */
uint8_t cube3d_toggle_bevel(void);

#if CUBE_BG_DOUBLE_TAP
/*********************************************************************
 * @fn      cube3d_next_bg
 *
 * @brief   Switch to the next background style and return it.
 *
 * @return  new background style
 */
uint8_t cube3d_next_bg(void);
#endif

/*********************************************************************
 * @fn      cube3d_render_frame
 *
 * @brief   Render and stream one complete frame through the band pipeline.
 *
 * @param   overlap_hook - optional touch poll callback run during DMA waits
 *
 * @return  none
 */
void cube3d_render_frame(void (*overlap_hook)(void));

#endif
