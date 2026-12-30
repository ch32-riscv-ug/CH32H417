/*********************************************************************
 * File Name          : scene.h
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : Scene interface: background, HUD modes, pause button and per-frame animation.
 *********************************************************************
 * Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 ********************************************************************/
#ifndef SCENE_H
#define SCENE_H
#include "widget.h"

/* Scene background / HUD modes (values match MESH_LAYOUT_SCENE exported by the web page) */
typedef enum {
    SCENE_MODE_BLACK = 0,    /* Pure black background */
    SCENE_MODE_GRID = 1,     /* Gradient grid */
    SCENE_MODE_UI = 2,       /* Dynamic UI: scanline + meter */
    SCENE_MODE_PHOTO = 3,    /* Full-screen background image */
    SCENE_MODE_PHOTO_UI = 4  /* Background image + meter */
} SceneMode;

/* Whether to draw the dynamic HUD (pause button / value meter) */
#define SCENE_MODE_HAS_HUD(mode) \
    ((mode) == SCENE_MODE_UI || (mode) == SCENE_MODE_PHOTO_UI)

/* Whether to use the picture background */
#define SCENE_MODE_HAS_PHOTO(mode) \
    ((mode) == SCENE_MODE_PHOTO || (mode) == SCENE_MODE_PHOTO_UI)

/* Demo scene: one MeshWidget + optional full-screen background image */
typedef struct {
    MeshWidget view;
    const uint16_t *picture; /* LCD-sized RGB565 in Flash, may be NULL */
    SceneMode scene_mode;
    int scan_line;           /* Dynamic UI scanline Y */
    int detail_level;        /* Value 0-99 shown in the bottom-left */
    int paused;              /* Whether UI animation is paused */
    uint32_t last_tick_ms;
    uint32_t elapsed_ms;
} Scene;

/* Create the scene with the LCD width/height and bind fill callbacks */
void scene_display(Scene *scene, SceneMode mode, int width, int height);

/* Equivalent to scene_display(..., MESH_LCD_WIDTH, MESH_LCD_HEIGHT); macros default to 320x240 */
void scene_init(Scene *scene, SceneMode mode);

/* Advance HUD animation (scanline / meter) and respond to mode and pause changes */
void scene_update(Scene *scene, uint32_t now_ms, SceneMode mode, int paused);

/* Pause button hit test; returns 1 on hit */
int scene_button(int x, int y);

#endif
