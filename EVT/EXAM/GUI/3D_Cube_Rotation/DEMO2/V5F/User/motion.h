/*********************************************************************
 * File Name          : motion.h
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : Single-instance motion control interface: drag, debounce, inertia, idle spin and return.
 *********************************************************************
 * Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 ********************************************************************/
#ifndef MESH_MOTION_H
#define MESH_MOTION_H
#include <stdint.h>

/* Single-instance motion control: coordinates in pixels, angles in degrees, time in uint32_t milliseconds. */
typedef struct {
    float yaw, pitch;
    int held;    /* Held state after touch debounce, used by widget to choose expressions */
    int is_fast; /* Currently moving fast; may temporarily reduce render cost */
} MeshPose;

/* Initialize / manually set the view. */
void motion_init(uint32_t now_ms);
void motion_view(uint32_t now_ms, float yaw, float pitch);

/* Input: press/move/release; non-zero cancel cancels inertia. */
void motion_touch(uint32_t now_ms, int down, int x, int y);
void motion_release(uint32_t now_ms, int cancel);

/* Advance drag, inertia, idle spin and no-touch return each frame; returns the current pose. */
MeshPose motion_update(uint32_t now_ms);
/* Non-zero means held or still flinging; it is not an expression index. */
int motion_is_active(uint32_t now_ms);

/* Tool compatibility API: high byte is motion state, followed by two 12-bit fields holding angle+1800. */
int motion_view_angles(uint32_t now_ms);
static inline int motion_tenths(float degrees)
{
    float offset = 0.5f;
    if(degrees < 0)
    {
        offset = -0.5f;
    }
    return (int)(degrees * 10 + offset);
}
#endif
