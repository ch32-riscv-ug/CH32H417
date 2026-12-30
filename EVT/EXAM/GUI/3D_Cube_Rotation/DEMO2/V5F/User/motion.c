/*********************************************************************
 * File Name          : motion.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : Motion control implementation: touch drag, debounce, fling inertia,
 *                      idle spin and smooth no-touch return.
 *********************************************************************
 * Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 ********************************************************************/
#include "motion.h"
#include "mesh.h"
#ifdef __wasm__
#define expf browser_exp
__attribute__((import_module("env"), import_name("exp"))) float expf(float);
#define fabsf __builtin_fabsf
#else
#include <math.h>
#endif

#define DEG_PER_PIXEL 1.8f
#define SPEED_SAMPLES 10
#define FLING_MIN_SPEED 125.f
/* Smoothly return to the initial angle after this much touch-free time */
#define IDLE_RETURN_MS 6000u
#define RETURN_DURATION_MS 500u

/* ---------- Interaction state ---------- */
typedef struct {
    uint32_t last_ms;
    uint32_t last_contact_ms;
    uint32_t move_ms;
    uint32_t fling_ms;

    float yaw_deg;
    float pitch_deg;

    float drag_speed_yaw_deg;   /* Estimated horizontal drag angular velocity deg/s */
    float drag_speed_pitch_deg; /* Estimated vertical drag angular velocity deg/s */
    float fling_speed_yaw_deg;  /* Horizontal fling initial velocity deg/s */
    float fling_speed_pitch_deg;/* Vertical fling initial velocity deg/s */
    float fling_yaw0_deg;
    float fling_pitch0_deg;
    float fling_duration_s;
    float fling_tail;

    int touch_x;
    int touch_y;
    int last_touch_x;
    int last_touch_y;
    struct {
        uint32_t time_ms;
        int x;
        int y;
    } speed_history[SPEED_SAMPLES];
    unsigned history_head;

    uint8_t is_held;
    uint8_t has_moved;
    uint8_t is_manual;
    uint8_t is_returning;    /* Smoothly returning to the initial angle */
    uint32_t return_ms;      /* Return easing start time */
    float return_yaw0_deg;   /* Return start yaw */
    float return_pitch0_deg; /* Return start pitch */
} MeshMotion;

static MeshMotion motion;

/*********************************************************************
 * @fn      clampf
 *
 * @brief   Clamp a float value to the [lo, hi] range.
 *
 * @param   value - Value to clamp
 * @param   lo - Lower bound
 * @param   hi - Upper bound
 *
 * @return  Clamped value
 */
static float clampf(float value, float lo, float hi)
{
    if(value < lo)
    {
        return lo;
    }
    if(value > hi)
    {
        return hi;
    }
    return value;
}

/*********************************************************************
 * @fn      wrap_deg
 *
 * @brief   Normalize an angle to (-180, 180].
 *
 * @param   angle_deg - Input angle
 *
 * @return  Normalized angle
 */
static float wrap_deg(float angle_deg)
{
    while(angle_deg > 180)
    {
        angle_deg -= 360;
    }
    while(angle_deg < -180)
    {
        angle_deg += 360;
    }
    return angle_deg;
}

/* ---------- Initialization and view ---------- */

/*********************************************************************
 * @fn      motion_init
 *
 * @brief   Reset motion state and use now_ms as the time base.
 *
 * @param   now_ms - Current timestamp in milliseconds
 *
 * @return  none
 */
void motion_init(uint32_t now_ms)
{
    motion = (MeshMotion){0};
    motion.last_ms = now_ms;
}

/*********************************************************************
 * @fn      motion_view
 *
 * @brief   Directly set the given view, for initialization or manual positioning.
 *
 * @param   now_ms - Current timestamp in milliseconds
 * @param   yaw_deg - Horizontal angle
 * @param   pitch_deg - Pitch angle
 *
 * @return  none
 */
void motion_view(uint32_t now_ms, float yaw_deg, float pitch_deg)
{
    motion_init(now_ms);
    motion.yaw_deg = yaw_deg;
    motion.pitch_deg = pitch_deg;
}

/* ---------- Touch sampling and velocity estimation ---------- */

/*********************************************************************
 * @fn      motion_touch
 *
 * @brief   Process a touch sample: initialize on press, update angles on drag and estimate angular velocity.
 *
 * @param   now_ms - Current timestamp in milliseconds
 * @param   down - 1 pressed, 0 released
 * @param   x - Touch X (LCD pixels)
 * @param   y - Touch Y (LCD pixels)
 *
 * @return  none
 */
void motion_touch(uint32_t now_ms, int down, int x, int y)
{
    if(!down)
    {
        if(motion.is_held && now_ms - motion.last_contact_ms >= 15)
        {
            motion_release(now_ms, 0);
        }
        return;
    }

    motion.last_contact_ms = now_ms;
    if(!motion.is_held)
    {
        motion.is_held = 1;
        motion.is_manual = 1;
        motion.is_returning = 0;
        motion.has_moved = 0;
        motion.drag_speed_yaw_deg = 0;
        motion.drag_speed_pitch_deg = 0;
        motion.fling_speed_yaw_deg = 0;
        motion.fling_speed_pitch_deg = 0;
        motion.move_ms = now_ms;
        motion.history_head = 0;
        for(int i = 0; i < SPEED_SAMPLES; i++)
        {
            motion.speed_history[i].time_ms = now_ms;
            motion.speed_history[i].x = x;
            motion.speed_history[i].y = y;
        }
        motion.touch_x = x;
        motion.last_touch_x = x;
        motion.touch_y = y;
        motion.last_touch_y = y;
    }

    int delta_x = x - motion.touch_x;
    int delta_y = y - motion.touch_y;
    if(delta_x * delta_x + delta_y * delta_y >= 9)
    {
        motion.has_moved = 1;
    }

    if(now_ms - motion.speed_history[motion.history_head].time_ms >= 7)
    {
        motion.history_head = (motion.history_head + 1) % SPEED_SAMPLES;
        motion.speed_history[motion.history_head].time_ms = now_ms;
        motion.speed_history[motion.history_head].x = x;
        motion.speed_history[motion.history_head].y = y;
    }
    if(!motion.has_moved)
    {
        return;
    }

    if(x != motion.last_touch_x || y != motion.last_touch_y)
    {
        unsigned sample_index = motion.history_head;
        for(unsigned n = 0; n < SPEED_SAMPLES; n++)
        {
            unsigned hist_index =
                (motion.history_head + SPEED_SAMPLES - n) % SPEED_SAMPLES;
            if(now_ms - motion.speed_history[hist_index].time_ms > 75 &&
               now_ms != motion.speed_history[sample_index].time_ms)
            {
                break;
            }
            sample_index = hist_index;
            if(now_ms - motion.speed_history[hist_index].time_ms >= 52)
            {
                break;
            }
        }
        uint32_t sample_dt_ms = now_ms - motion.speed_history[sample_index].time_ms;
        int travel_x = x - motion.speed_history[sample_index].x;
        int travel_y = y - motion.speed_history[sample_index].y;
        int step_x = x - motion.last_touch_x;
        int step_y = y - motion.last_touch_y;
        /* When upside down (|pitch| > 90 deg), screen left/right is opposite to model yaw; follow the screen direction for feel */
        float yaw_sign = 1.f;
        if(fabsf(motion.pitch_deg) > 90.f)
        {
            yaw_sign = -1.f;
        }
        if(sample_dt_ms)
        {
            if(travel_x >= 5 || travel_x <= -5)
            {
                motion.drag_speed_yaw_deg =
                    yaw_sign * DEG_PER_PIXEL * travel_x * 1000.f / sample_dt_ms;
            }
            else
            {
                motion.drag_speed_yaw_deg = 0;
            }
            if(travel_y >= 5 || travel_y <= -5)
            {
                motion.drag_speed_pitch_deg =
                    DEG_PER_PIXEL * travel_y * 1000.f / sample_dt_ms;
            }
            else
            {
                motion.drag_speed_pitch_deg = 0;
            }
        }
        motion.yaw_deg =
            wrap_deg(motion.yaw_deg + yaw_sign * DEG_PER_PIXEL * step_x);
        motion.pitch_deg = wrap_deg(motion.pitch_deg + DEG_PER_PIXEL * step_y);
        motion.last_touch_x = x;
        motion.last_touch_y = y;
        motion.move_ms = now_ms;
    }
}

/* ---------- Release and fling ---------- */

/*********************************************************************
 * @fn      motion_release
 *
 * @brief   Release touch; non-zero cancel cancels inertia, otherwise generates fling initial velocity from the latest drag speed.
 *
 * @param   now_ms - Current timestamp in milliseconds
 * @param   cancel - Non-zero cancels fling inertia
 *
 * @return  none
 */
void motion_release(uint32_t now_ms, int cancel)
{
    if(!motion.is_held)
    {
        return;
    }
    motion.is_held = 0;
    motion.last_contact_ms = now_ms;
    if(cancel)
    {
        return;
    }

    if(!motion.has_moved)
    {
        return;
    }
    uint32_t idle_ms = now_ms - motion.move_ms;
    float fade = clampf((80.f - idle_ms) / 45.f, 0, 1);
    float fling_yaw = motion.drag_speed_yaw_deg * fade;
    float fling_pitch = motion.drag_speed_pitch_deg * fade;
    float dominant = fabsf(fling_pitch);
    if(fabsf(fling_yaw) > fabsf(fling_pitch))
    {
        dominant = fabsf(fling_yaw);
    }
    if(dominant < FLING_MIN_SPEED)
    {
        return;
    }
    /* Vertical / horizontal share the same fling damping curve */
    motion.fling_speed_yaw_deg = clampf(fling_yaw * 1.24f, -1900, 1900);
    motion.fling_speed_pitch_deg = clampf(fling_pitch * 1.24f, -1900, 1900);
    motion.fling_yaw0_deg = motion.yaw_deg;
    motion.fling_pitch0_deg = motion.pitch_deg;
    motion.fling_ms = now_ms;
    motion.fling_duration_s =
        clampf(0.35f + 0.0018f * dominant, 0.55f, 3.5f);
    motion.fling_tail = expf(-1.32f * motion.fling_duration_s);
}

/* ---------- Inertia integration ---------- */

/*********************************************************************
 * @fn      motion_integrate_fling
 *
 * @brief   Integrate fling inertia and return the current motion state (0 rest / 1 slow / 2 fast).
 *
 * @param   now_ms - Current timestamp in milliseconds
 *
 * @return  0 rest, 1 slow motion, 2 fast motion
 */
static int motion_integrate_fling(uint32_t now_ms)
{
    if(motion.fling_speed_yaw_deg != 0 || motion.fling_speed_pitch_deg != 0)
    {
        float elapsed_s =
            clampf((now_ms - motion.fling_ms) * 0.001f, 0, motion.fling_duration_s);
        float decay = expf(-1.32f * elapsed_s);
        float travel = ((1 - decay) / 1.32f - elapsed_s * motion.fling_tail);
        float inv_tail = 1.f / (1 - motion.fling_tail);
        float yaw_gain = motion.fling_speed_yaw_deg * inv_tail;
        float pitch_gain = motion.fling_speed_pitch_deg * inv_tail;
        motion.yaw_deg = wrap_deg(motion.fling_yaw0_deg + yaw_gain * travel);
        motion.pitch_deg = wrap_deg(motion.fling_pitch0_deg + pitch_gain * travel);
        if(elapsed_s >= motion.fling_duration_s)
        {
            motion.fling_speed_yaw_deg = 0;
            motion.fling_speed_pitch_deg = 0;
            motion.last_contact_ms = now_ms;
        }
        else
        {
            float speed = fabsf(yaw_gain * (decay - motion.fling_tail));
            float pitch_speed = fabsf(pitch_gain * (decay - motion.fling_tail));
            if(pitch_speed > speed)
            {
                speed = pitch_speed;
            }
            if(speed > 80)
            {
                return 2;
            }
            return 1;
        }
    }
    /* Wait briefly after the drag stops before resuming static sampling. */
    if(motion.is_held && motion.has_moved && now_ms - motion.move_ms < 180)
    {
        float speed = fabsf(motion.drag_speed_yaw_deg);
        float pitch_speed = fabsf(motion.drag_speed_pitch_deg);
        if(pitch_speed > speed)
        {
            speed = pitch_speed;
        }
        if(speed > 140.f)
        {
            return 2;
        }
        return 1;
    }
    return 0;
}

/*********************************************************************
 * @fn      motion_view_angles
 *
 * @brief   Tool compatibility API: pack motion state and yaw/pitch angles for web page decoding.
 *
 * @param   now_ms - Current timestamp in milliseconds
 *
 * @return  High byte is motion state, followed by two angle fields (0.1 degree, offset 1800)
 */
int motion_view_angles(uint32_t now_ms)
{
    int move_state = motion_integrate_fling(now_ms);
    /* yaw/pitch are packed with +/-180 wraparound; the web page decodes with the same scheme */
    return (move_state << 24) |
           ((motion_tenths(motion.yaw_deg) + 1800) << 12) |
           ((motion_tenths(motion.pitch_deg) + 1800) & 4095);
}

/*********************************************************************
 * @fn      motion_is_active
 *
 * @brief   Determine whether the widget is held, returning, or still has fling inertia.
 *
 * @param   now_ms - Current timestamp in milliseconds (kept for API compatibility)
 *
 * @return  1 moving, 0 at rest
 */
int motion_is_active(uint32_t now_ms)
{
    (void)now_ms;
    return motion.is_held || motion.is_returning ||
           motion.fling_speed_yaw_deg != 0 || motion.fling_speed_pitch_deg != 0;
}

/* ---------- Per-frame pose and idle spin ---------- */

/*********************************************************************
 * @fn      motion_update
 *
 * @brief   Advance drag, inertia, no-touch return and idle spin each frame; returns the current pose.
 *
 * @param   now_ms - Current timestamp in milliseconds
 *
 * @return  Current pose (yaw/pitch, held, is_fast)
 */
MeshPose motion_update(uint32_t now_ms)
{
    uint32_t dt = now_ms - motion.last_ms;
    motion.last_ms = now_ms;
    int moving = motion_integrate_fling(now_ms);

    /* Touch-free timeout: smoothly return to the initial angle (yaw/pitch = 0) */
    if(!motion.is_held && !motion.is_returning &&
       motion.fling_speed_yaw_deg == 0 && motion.fling_speed_pitch_deg == 0 &&
       now_ms - motion.last_contact_ms >= IDLE_RETURN_MS &&
       (fabsf(motion.yaw_deg) > 0.05f || fabsf(motion.pitch_deg) > 0.05f))
    {
        motion.is_returning = 1;
        motion.return_ms = now_ms;
        motion.return_yaw0_deg = motion.yaw_deg;
        motion.return_pitch0_deg = motion.pitch_deg;
    }
    if(motion.is_returning)
    {
        float t = (float)(now_ms - motion.return_ms) / (float)RETURN_DURATION_MS;
        if(t >= 1.f)
        {
            motion.yaw_deg = 0;
            motion.pitch_deg = 0;
            motion.is_returning = 0;
        }
        else
        {
            float e = 1.f - (1.f - t) * (1.f - t) * (1.f - t); /* ease-out */
            motion.yaw_deg = motion.return_yaw0_deg * (1.f - e);
            motion.pitch_deg = motion.return_pitch0_deg * (1.f - e);
        }
        moving = 1;
    }

    if((mesh_get_flags() & MESH_FLAG_SPIN) && !motion_is_active(now_ms) &&
       (!motion.is_manual || now_ms - motion.last_contact_ms > 1800))
    {
        uint32_t spin_dt = dt;
        if(spin_dt > 200)
        {
            spin_dt = 200;
        }
        motion.yaw_deg = wrap_deg(motion.yaw_deg + 0.028f * spin_dt);
        moving = 1;
    }
    return (MeshPose){motion.yaw_deg, motion.pitch_deg, motion.is_held, moving != 0};
}
