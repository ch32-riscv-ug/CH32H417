/*********************************************************************
 * File Name          : scene.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : Scene implementation: background image/gradient grid, HUD pause button and value meter,
 *                      scanline animation.
 *********************************************************************
 * Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 ********************************************************************/
#include "scene.h"

/*
 * LCD demo scene: handles background / HUD, does not draw 3D directly.
 * Modes are defined in SceneMode (SCENE_MODE_*).
 */

/* Top-right pause button position relative to screen width */
#define BTN_LEFT_FROM_RIGHT  54
#define BTN_RIGHT_FROM_RIGHT 12
#define BTN_TOP              12
#define BTN_BOTTOM           42

/* Bottom-left value meter area */
#define METER_HEIGHT  56
#define METER_BOTTOM  22
#define METER_WIDTH   128

static int panel_width = 320;

/*********************************************************************
 * @fn      abs_int
 *
 * @brief   Compute the absolute value of an integer.
 *
 * @param   value - Input integer
 *
 * @return  Absolute value
 */
static int abs_int(int value)
{
    if(value < 0)
    {
        return -value;
    }
    return value;
}

/*********************************************************************
 * @fn      wave
 *
 * @brief   Triangle wave sweeping between [0, range], used for scanline / value animation.
 *
 * @param   step - Incrementing step count
 * @param   range - Wave upper bound
 *
 * @return  Current triangle wave value
 */
static int wave(uint32_t step, int range)
{
    return abs_int((int)(step % (2u * range)) - range);
}

/*********************************************************************
 * @fn      scene_backdrop
 *
 * @brief   Draw one background row: use picture if available, otherwise the gradient grid; UI mode overlays the scanline.
 *
 * @param   context - Scene pointer
 * @param   x - Start X within the viewport
 * @param   y - Viewport row Y
 * @param   dst - Output RGB565 buffer
 * @param   count - Number of output pixels
 *
 * @return  none
 */
static void scene_backdrop(void *context, int x, int y, uint16_t *dst, int count)
{
    const Scene *scene = context;

    if(SCENE_MODE_HAS_PHOTO(scene->scene_mode) && scene->picture)
    {
        const uint16_t *src = scene->picture + y * scene->view.width + x;
        for(int i = 0; i < count; i++)
        {
            dst[i] = src[i];
        }
        return;
    }

    /* Base color darkening from top to bottom */
    int shade = (scene->view.height - 1 - y) * 240 / scene->view.height;
    unsigned base = ((1 + shade / 96) << 11) |
                    ((6 + shade / 14) << 5) |
                    (6 + shade / 24);

    /* Dynamic UI: brighten near the scanline */
    int distance = abs_int(y - scene->scan_line);
    unsigned line = 0;
    if(scene->scene_mode == SCENE_MODE_UI && distance <= 3)
    {
        line = (4 - distance) * 0x08a2u;
    }

    for(int i = 0; i < count; i++)
    {
        int px = x + i;
        unsigned grid = 0;
        if(px % 24 == 16 || y % 24 == 0)
        {
            grid = 0x0861u;
        }
        unsigned dot = 0;
        if(px % 48 == 16 && y % 48 == 0)
        {
            dot = 0x1184u;
        }
        dst[i] = (uint16_t)(base + line + grid + dot);
    }
}

/*********************************************************************
 * @fn      scene_button
 *
 * @brief   Hit test: whether point (x,y) is inside the top-right pause button.
 *
 * @param   x - LCD pixel X
 * @param   y - LCD pixel Y
 *
 * @return  1 hit, 0 miss
 */
int scene_button(int x, int y)
{
    return x >= panel_width - BTN_LEFT_FROM_RIGHT &&
           x < panel_width - BTN_RIGHT_FROM_RIGHT &&
           y >= BTN_TOP && y < BTN_BOTTOM;
}

/*********************************************************************
 * @fn      digit_pixel
 *
 * @brief   7-segment single-pixel query; value is 0-9 and (x,y) is within the 9x16 glyph.
 *
 * @param   value - Digit 0-9
 * @param   x - X within the glyph
 * @param   y - Y within the glyph
 *
 * @return  Non-zero means the pixel is lit
 */
static int digit_pixel(int value, int x, int y)
{
    static const uint8_t glyph[] = {
        63, 6, 91, 79, 102, 109, 125, 7, 127, 111
    };

    if(x < 0 || x > 8 || y < 0 || y > 15)
    {
        return 0;
    }

    /* Horizontal segments: top / middle / bottom */
    int bit = 0;
    if(y < 2)
    {
        bit = 1;
    }
    else if(y >= 14)
    {
        bit = 8;
    }
    else if(y == 7 || y == 8)
    {
        bit = 64;
    }

    /* Vertical segments: top-left / bottom-left / top-right / bottom-right */
    if(!bit)
    {
        if(x < 2)
        {
            if(y < 7)
            {
                bit = 32;
            }
            else
            {
                bit = 16;
            }
        }
        else if(x >= 7)
        {
            if(y < 7)
            {
                bit = 2;
            }
            else
            {
                bit = 4;
            }
        }
    }
    return glyph[value] & bit;
}

/*********************************************************************
 * @fn      paint_pause_button
 *
 * @brief   Draw the pause/play icon inside the top-right pause button area.
 *
 * @param   scene - Scene pointer
 * @param   x - Start X within the viewport
 * @param   y - Viewport row Y
 * @param   dst - Output RGB565 buffer
 * @param   count - Number of output pixels
 *
 * @return  none
 */
static void paint_pause_button(const Scene *scene, int x, int y,
                               uint16_t *dst, int count)
{
    for(int i = 0; i < count; i++)
    {
        int px = x + i;
        if(!scene_button(px, y))
        {
            continue;
        }

        int ax = px - scene->view.width + 33;
        int ay = y - 27;
        if(abs_int(ax) + abs_int(ay) > 30)
        {
            continue;
        }

        /* Paused: triangle; playing: two vertical bars */
        int mark;
        if(scene->paused)
        {
            mark = (ax >= -4 && ax + abs_int(ay) * 2 <= 8);
        }
        else
        {
            mark = (abs_int(ay) < 7 && abs_int(ax) >= 2 && abs_int(ax) <= 4);
        }

        if(mark)
        {
            dst[i] = 0x0905;
        }
        else if(scene->paused)
        {
            dst[i] = 0xfe27;
        }
        else
        {
            dst[i] = 0x6fba;
        }
    }
}

/*********************************************************************
 * @fn      paint_meter
 *
 * @brief   Draw the bottom-left two-digit value and progress bar (detail_level).
 *
 * @param   scene - Scene pointer
 * @param   x - Start X within the viewport
 * @param   y - Viewport row Y
 * @param   dst - Output RGB565 buffer
 * @param   count - Number of output pixels
 *
 * @return  none
 */
static void paint_meter(const Scene *scene, int x, int y,
                        uint16_t *dst, int count)
{
    int panel_h = scene->view.height;

    for(int i = 0; i < count; i++)
    {
        int px = x + i;
        int ax = px - 12;
        int ay = y - panel_h + METER_HEIGHT;
        if(ax < 0 || ax >= METER_WIDTH ||
           abs_int(ax - 64) + abs_int(ay - 17) > 75)
        {
            continue;
        }

        unsigned color = 0x0864;
        if(digit_pixel(scene->detail_level / 10, ax - 10, ay - 9) ||
           digit_pixel(scene->detail_level % 10, ax - 21, ay - 9))
        {
            color = 0xffff;
        }
        if(ax >= 40 && ax < 120 && ay >= 10 && ay < 24 && (ax - 40) % 5 < 3)
        {
            if((ax - 40) * 100 < 80 * scene->detail_level)
            {
                color = 0x6fba;
            }
            else
            {
                color = 0x1948;
            }
        }
        dst[i] = (uint16_t)color;
    }
}

/*********************************************************************
 * @fn      scene_overlay
 *
 * @brief   Foreground HUD: draws the pause button and value meter only in UI / PHOTO_UI modes.
 *
 * @param   context - Scene pointer
 * @param   x - Start X within the viewport
 * @param   y - Viewport row Y
 * @param   dst - Output RGB565 buffer
 * @param   count - Number of output pixels
 *
 * @return  none
 */
static void scene_overlay(void *context, int x, int y, uint16_t *dst, int count)
{
    const Scene *scene = context;
    if(!SCENE_MODE_HAS_HUD(scene->scene_mode))
    {
        return;
    }

    if(y >= BTN_TOP && y < BTN_BOTTOM)
    {
        paint_pause_button(scene, x, y, dst, count);
    }
    else if(y >= scene->view.height - METER_HEIGHT &&
            y < scene->view.height - METER_BOTTOM)
    {
        paint_meter(scene, x, y, dst, count);
    }
}

/*********************************************************************
 * @fn      scene_init
 *
 * @brief   Initialize the scene with MESH_LCD_* dimensions from model.h.
 *
 * @param   scene - Scene pointer
 * @param   mode - Scene mode
 *
 * @return  none
 */
void scene_init(Scene *scene, SceneMode mode)
{
    scene_display(scene, mode, MESH_LCD_WIDTH, MESH_LCD_HEIGHT);
}

/*********************************************************************
 * @fn      scene_display
 *
 * @brief   Create the scene with LCD dimensions and attach background/foreground callbacks.
 *
 * @param   scene - Scene pointer
 * @param   mode - Scene mode
 * @param   width - LCD width (pixels)
 * @param   height - LCD height (pixels)
 *
 * @return  none
 */
void scene_display(Scene *scene, SceneMode mode, int width, int height)
{
    panel_width = width;
    *scene = (Scene){
        .scene_mode = mode,
        .scan_line = 28,
        .detail_level = 60
    };
    MeshFill background = 0;
    if(mode != SCENE_MODE_BLACK)
    {
        background = scene_backdrop;
    }
    widget_init(&scene->view, width, height, 56, 0,
                background,
                scene_overlay, scene);
}

/*********************************************************************
 * @fn      scene_update
 *
 * @brief   Per-frame update: switch background mode, refresh pause button state, animate scanline and value meter.
 *
 * @param   scene - Scene pointer
 * @param   now_ms - Current timestamp in milliseconds
 * @param   mode - Desired scene mode
 * @param   paused - Non-zero pauses HUD animation
 *
 * @return  none
 */
void scene_update(Scene *scene, uint32_t now_ms, SceneMode mode, int paused)
{
    MeshWidget *widget = &scene->view;

    if(scene->scene_mode != mode)
    {
        scene->scene_mode = mode;
        if(mode != SCENE_MODE_BLACK)
        {
            widget->background = scene_backdrop;
        }
        else
        {
            widget->background = 0;
        }
        widget_refresh(widget);
    }

    if(scene->paused != paused)
    {
        scene->paused = paused;
        widget_invalidate(widget, (MeshRect){
            widget->width - BTN_LEFT_FROM_RIGHT, BTN_TOP,
            BTN_LEFT_FROM_RIGHT - BTN_RIGHT_FROM_RIGHT,
            BTN_BOTTOM - BTN_TOP
        });
    }

    /* No HUD or paused: only record the time */
    if(!SCENE_MODE_HAS_HUD(mode) || paused)
    {
        scene->last_tick_ms = now_ms;
        return;
    }
    if(now_ms - scene->last_tick_ms < 80)
    {
        return;
    }

    scene->elapsed_ms += now_ms - scene->last_tick_ms;
    scene->last_tick_ms = now_ms;

    int y = (25 + wave(scene->elapsed_ms / 26, 182)) * widget->height / 240;
    int level = 12 + wave(scene->elapsed_ms / 19, 86);

    /* The scanline runs only in pure dynamic UI (no background image) */
    if(mode == SCENE_MODE_UI && y != scene->scan_line)
    {
        widget_background_changed(widget, (MeshRect){
            0, scene->scan_line - 3, widget->width, 7
        });
        scene->scan_line = y;
        widget_background_changed(widget, (MeshRect){
            0, y - 3, widget->width, 7
        });
    }

    if(level != scene->detail_level)
    {
        scene->detail_level = level;
        widget_invalidate(widget, (MeshRect){
            12, widget->height - METER_HEIGHT, METER_WIDTH, 34
        });
    }
}
