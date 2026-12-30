/*********************************************************************
 * File Name          : widget.h
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : 3D model widget interface: model binding, expression state, layout refresh and strip drawing.
 *********************************************************************
 * Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 ********************************************************************/
#ifndef WIDGET_H
#define WIDGET_H
#include "mesh.h"
#include "motion.h"

#define MESH_STRIP_PIXELS (MESH_MAX_WIDTH * MESH_ROWS)

/* Single model widget; the shared rasterizer serves only one active widget at a time.
 * Coordinates are in LCD pixels; fill callbacks output host-order RGB565.
 * Use the APIs below to change state; internal cache fields are maintained by the widget. */
typedef struct {
    /* Screen and viewport */
    int width;
    int height;
    int x;
    int y;
    int view_width;
    int view_height;
    int allow_outside;
    int transparent;
    int visible;
    /* Touch capture, maintained separately from expression state */
    int captured;
    int pressed;
    /* Background/foreground and incremental refresh cache */
    void *context;
    MeshFill background;
    MeshFill foreground;
    MeshRect dirty[8];
    MeshRect draw_area;
    int dirty_count;
    int ready;
    int last_yaw;
    int last_pitch;
    int last_is_fast;
    /* Expression: automatic press binding or manual selection by the app; optional second mesh */
    uint8_t state, last_state, press_enabled, alternate_active;
    const uint8_t *model_data, *alternate_data;
    unsigned model_length, alternate_length;
} MeshWidget;

/* ---------- Initialization and model resources ---------- */
/* Bind the widget to an LCD-sized surface and optional fill callbacks. */
void widget_init(MeshWidget *widget, int width, int height, int x, int y,
                 MeshFill background, MeshFill foreground, void *context);

/* Managed mode: load Flash model bytes and reset motion from now_ms. */
int widget_load(MeshWidget *widget, const uint8_t *data, unsigned length, uint32_t now_ms);

/* Optional second flash-resident mesh. Buffers must remain valid until the next load. */
void widget_bind_model(MeshWidget *widget, const uint8_t *data, unsigned length);

/* ---------- Expression switching ---------- */
/* state=0 default, 1 pressed; 2/3 are for material visibility bits and do not generate expressions automatically.
 * Manual selection disables touch binding; widget_bind_press(widget, 1) restores it.
 * Expressions come from texture changes in model.h or the second model bound by widget_bind_model. */
void widget_set_state(MeshWidget *widget, unsigned state);
void widget_bind_press(MeshWidget *widget, int enabled);

/* Advance touch/autoplay animation once per frame. Returns 1 if redraw needed. */
int widget_tick(MeshWidget *widget, uint32_t now_ms);

/* ---------- Layout and refresh ---------- */
/* Place the 3D viewport in screen coordinates. Call before widget_tick().
 * Size must be within MESH_MAX_WIDTH / MESH_MAX_HEIGHT. Returns 0 if invalid. */
int widget_rect(MeshWidget *widget, MeshRect bounds);

/* Move / show / hide the widget. Marks old and new regions dirty. */
void widget_place(MeshWidget *widget, int x, int y, int transparent, int visible);

/* Mark an LCD rectangle dirty for redraw. */
void widget_invalidate(MeshWidget *widget, MeshRect area);

/* Background under a transparent widget changed; expands slightly when edge AA is on. */
void widget_background_changed(MeshWidget *widget, MeshRect area);

/* Force a full-widget refresh (for example after LCD recovery). */
void widget_refresh(MeshWidget *widget);

/* ---------- Input and strip drawing ---------- */
/* Forward a touch sample. Returns 1 while this widget owns the gesture. */
int widget_touch(MeshWidget *widget, uint32_t now_ms, int down, int x, int y);

/* Call once after mesh_prepare(), not per dirty rectangle. */
void widget_projected(MeshWidget *widget);

/* Pop the next dirty window into out_rect. Returns 0 when the queue is empty.
 * Window width is capped at MESH_MAX_WIDTH for DMA-friendly strips. */
int widget_next(MeshWidget *widget, MeshRect *out_rect);

/* Paint rows of a dirty window starting at LCD row y into out.
 * Buffer capacity is MESH_STRIP_PIXELS. Returns rows written. */
int widget_paint(MeshWidget *widget, MeshRect area, int y, uint16_t *out);

#endif
