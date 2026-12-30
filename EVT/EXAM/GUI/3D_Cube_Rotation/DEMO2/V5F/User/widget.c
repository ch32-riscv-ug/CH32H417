/*********************************************************************
 * File Name          : widget.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : Model widget implementation: model resources and expression state binding, layout refresh,
 *                      dirty-rectangle management and strip drawing.
 *********************************************************************
 * Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 ********************************************************************/
#include "widget.h"

/*********************************************************************
 * @fn      min_int
 *
 * @brief   Return the smaller of two integers.
 *
 * @param   a - Integer a
 * @param   b - Integer b
 *
 * @return  Smaller value
 */
static int min_int(int a, int b)
{
    if(a < b)
    {
        return a;
    }
    return b;
}

/*********************************************************************
 * @fn      max_int
 *
 * @brief   Return the larger of two integers.
 *
 * @param   a - Integer a
 * @param   b - Integer b
 *
 * @return  Larger value
 */
static int max_int(int a, int b)
{
    if(a > b)
    {
        return a;
    }
    return b;
}

/*********************************************************************
 * @fn      rect_clip
 *
 * @brief   Intersect rectangles a and b.
 *
 * @param   a - Source rectangle
 * @param   b - Clip bounds rectangle
 *
 * @return  Intersection rectangle (width/height 0 if disjoint)
 */
static MeshRect rect_clip(MeshRect a, MeshRect b)
{
    int x = max_int(a.x, b.x);
    int y = max_int(a.y, b.y);
    return (MeshRect){
        x, y,
        max_int(0, min_int(a.x + a.width, b.x + b.width) - x),
        max_int(0, min_int(a.y + a.height, b.y + b.height) - y)};
}

/*********************************************************************
 * @fn      widget_display_rect
 *
 * @brief   Get the full-screen LCD rectangle covered by the widget.
 *
 * @param   widget - Widget pointer
 *
 * @return  LCD pixel rectangle
 */
static MeshRect widget_display_rect(const MeshWidget *widget)
{
    return (MeshRect){0, 0, widget->width, widget->height};
}

/*********************************************************************
 * @fn      widget_viewport_rect
 *
 * @brief   Get the widget's current viewport rectangle (LCD pixel coordinates).
 *
 * @param   widget - Widget pointer
 *
 * @return  Viewport rectangle
 */
static MeshRect widget_viewport_rect(const MeshWidget *widget)
{
    return (MeshRect){widget->x, widget->y, widget->view_width, widget->view_height};
}

/*********************************************************************
 * @fn      widget_refresh
 *
 * @brief   Mark the entire LCD surface as needing refresh.
 *
 * @param   widget - Widget pointer
 *
 * @return  none
 */
void widget_refresh(MeshWidget *widget)
{
    widget->dirty_count = 1;
    widget->dirty[0] = widget_display_rect(widget);
}

/*********************************************************************
 * @fn      widget_init
 *
 * @brief   Bind the widget to an LCD-sized surface and set background/foreground fill callbacks.
 *
 * @param   widget - Widget pointer
 * @param   width - LCD width (pixels)
 * @param   height - LCD height (pixels)
 * @param   x - Viewport start X
 * @param   y - Viewport start Y
 * @param   background - Background fill callback, may be NULL
 * @param   foreground - Foreground fill callback, may be NULL
 * @param   context - Callback context
 *
 * @return  none
 */
void widget_init(MeshWidget *widget, int width, int height, int x, int y,
                 MeshFill background, MeshFill foreground, void *context)
{
    *widget = (MeshWidget){
        .width = width,
        .height = height,
        .x = x,
        .y = y,
        .view_width = min_int(width, MESH_WIDTH),
        .view_height = min_int(height, MESH_HEIGHT),
        .allow_outside = MESH_ALLOW_OUTSIDE,
        .transparent = 1,
        .visible = 1,
        .background = background,
        .foreground = foreground,
        .context = context};
    if(!widget->allow_outside)
    {
        widget->x = min_int(width - widget->view_width, max_int(0, x));
        widget->y = min_int(height - widget->view_height, max_int(0, y));
    }
    mesh_viewport(widget->view_width, widget->view_height);
    mesh_view_origin(widget->x, widget->y);
    widget_refresh(widget);
}

/*********************************************************************
 * @fn      widget_invalidate
 *
 * @brief   Mark a rectangle dirty and merge adjacent dirty regions; when more than 8 dirty regions exist, switch to full refresh.
 *
 * @param   widget - Widget pointer
 * @param   area - Rectangle to refresh (LCD pixels)
 *
 * @return  none
 */
void widget_invalidate(MeshWidget *widget, MeshRect area)
{
    area = rect_clip(area, widget_display_rect(widget));
    if(!area.width || !area.height)
    {
        return;
    }

    /* Keep disjoint controls separate. Merge only when extra fill is cheap. */
    for(int i = 0; i < widget->dirty_count;)
    {
        MeshRect prior = widget->dirty[i];
        int x = min_int(prior.x, area.x);
        int y = min_int(prior.y, area.y);
        int width = max_int(prior.x + prior.width, area.x + area.width) - x;
        int height = max_int(prior.y + prior.height, area.y + area.height) - y;
        if(width * height <= prior.width * prior.height + area.width * area.height)
        {
            area = (MeshRect){x, y, width, height};
            widget->dirty[i] = widget->dirty[--widget->dirty_count];
            i = 0;
        }
        else
        {
            i++;
        }
    }
    if(widget->dirty_count == 8)
    {
        widget_refresh(widget);
    }
    else
    {
        widget->dirty[widget->dirty_count++] = area;
    }
}

/*********************************************************************
 * @fn      widget_background_changed
 *
 * @brief   Update dirty regions when the background under the widget changes; expands by 1 pixel when edge AA is enabled.
 *
 * @param   widget - Widget pointer
 * @param   area - Background change rectangle (LCD pixels)
 *
 * @return  none
 */
void widget_background_changed(MeshWidget *widget, MeshRect area)
{
    if(widget->transparent && (mesh_get_flags() & MESH_FLAG_EDGE))
    {
        area.x--;
        area.y--;
        area.width += 2;
        area.height += 2;
    }
    /* A pending rotating model may already cover the middle of a sweep.
     * Only schedule the two exposed ends, avoiding a second raster pass. */
    for(int i = 0; i < widget->dirty_count; i++)
    {
        MeshRect prior = widget->dirty[i];
        if(prior.y <= area.y && prior.y + prior.height >= area.y + area.height &&
           prior.x >= area.x && prior.x + prior.width <= area.x + area.width)
        {
            int end = prior.x + prior.width;
            widget_invalidate(widget, (MeshRect){area.x, area.y, prior.x - area.x, area.height});
            widget_invalidate(widget, (MeshRect){end, area.y, area.x + area.width - end, area.height});
            return;
        }
    }
    widget_invalidate(widget, area);
}

/*********************************************************************
 * @fn      widget_update_draw_area
 *
 * @brief   Update the draw area from the latest model bounds and mark both old and new draw areas dirty.
 *
 * @param   widget - Widget pointer
 *
 * @return  none
 */
static void widget_update_draw_area(MeshWidget *widget)
{
    widget_invalidate(widget, widget->draw_area);
    MeshRect area = mesh_bounds();
    area.x += widget->x;
    area.y += widget->y;
    if(!widget->transparent)
    {
        area = widget_viewport_rect(widget);
    }
    if(!widget->visible || !widget->ready)
    {
        area = (MeshRect){0};
    }
    widget->draw_area = rect_clip(area, widget_display_rect(widget));
    widget_invalidate(widget, widget->draw_area);
}

/* ---------- Model resources and expression binding ---------- */

/*********************************************************************
 * @fn      widget_load
 *
 * @brief   Bind model bytes in Flash and reset motion and state; returns 1 on success.
 *
 * @param   widget - Widget pointer
 * @param   data - Model data pointer
 * @param   length - Model byte count
 * @param   now_ms - Current timestamp in milliseconds
 *
 * @return  1 on success, 0 if the model is invalid
 */
int widget_load(MeshWidget *widget, const uint8_t *data, unsigned length, uint32_t now_ms)
{
    if(!mesh_load(data, length))
    {
        return 0;
    }
    mesh_viewport(widget->view_width, widget->view_height);
    mesh_view_origin(widget->x, widget->y);
    widget->model_data = data;
    widget->model_length = length;
    widget->alternate_data = 0;
    widget->alternate_length = 0;
    widget->alternate_active = 0;
    motion_init(now_ms);
    widget->state = MESH_STATE_DEFAULT;
    widget->press_enabled = 1;
    widget_invalidate(widget, widget->draw_area);
    widget->ready = widget->captured = widget->pressed = 0;
    return 1;
}

/*********************************************************************
 * @fn      widget_bind_model
 *
 * @brief   Bind an optional second Flash model (used in the pressed state); buffers must remain valid.
 *
 * @param   widget - Widget pointer
 * @param   data - Second model data pointer
 * @param   length - Second model byte count
 *
 * @return  none
 */
void widget_bind_model(MeshWidget *widget, const uint8_t *data, unsigned length)
{
    widget->alternate_data = data;
    widget->alternate_length = length;
    widget->ready = 0;
}

/*********************************************************************
 * @fn      widget_set_state
 *
 * @brief   Manually select expression/material visibility bits (0 default, 1 pressed); disables automatic touch switching.
 *
 * @param   widget - Widget pointer
 * @param   state - State 0-3
 *
 * @return  none
 */
void widget_set_state(MeshWidget *widget, unsigned state)
{
    if(state > 3)
    {
        return;
    }
    widget->press_enabled = 0;
    widget->state = (uint8_t)state;
}

/*********************************************************************
 * @fn      widget_bind_press
 *
 * @brief   Enable/disable touch-driven expression switching and restore the default state.
 *
 * @param   widget - Widget pointer
 * @param   enabled - Non-zero enables touch binding
 *
 * @return  none
 */
void widget_bind_press(MeshWidget *widget, int enabled)
{
    widget->press_enabled = enabled != 0;
    widget->state = MESH_STATE_DEFAULT;
}

/* ---------- Per-frame state update: touch -> expression -> projection ---------- */

/*********************************************************************
 * @fn      widget_tick
 *
 * @brief   Advance touch/animation each frame and update pose and material state; returns whether a redraw is needed.
 *
 * @param   widget - Widget pointer
 * @param   now_ms - Current timestamp in milliseconds
 *
 * @return  1 redraw needed, 0 unchanged
 */
int widget_tick(MeshWidget *widget, uint32_t now_ms)
{
    if(!widget->visible)
    {
        return 0;
    }
    MeshPose pose = motion_update(now_ms);
    int yaw = motion_tenths(pose.yaw), pitch = motion_tenths(pose.pitch);
    unsigned state;
    if(widget->press_enabled)
    {
        if(pose.held)
        {
            state = MESH_STATE_PRESSED;
        }
        else
        {
            state = MESH_STATE_DEFAULT;
        }
    }
    else
    {
        state = widget->state;
    }
    if(widget->ready && yaw == widget->last_yaw && pitch == widget->last_pitch &&
       pose.is_fast == widget->last_is_fast && state == widget->last_state)
    {
        return 0;
    }
    int alternate = state == MESH_STATE_PRESSED && widget->alternate_data;
    if(alternate != widget->alternate_active || (!widget->ready && alternate))
    {
        const uint8_t *data = widget->model_data;
        unsigned length = widget->model_length;
        if(alternate)
        {
            data = widget->alternate_data;
            length = widget->alternate_length;
        }
        if(!mesh_load(data, length))
        {
            return 0;
        }
        mesh_viewport(widget->view_width, widget->view_height);
        mesh_view_origin(widget->x, widget->y);
        widget->alternate_active = alternate;
    }
    mesh_set_fast(pose.is_fast);
    mesh_prepare(mesh_get_start_yaw() + yaw, mesh_get_start_pitch() + pitch, 1024, 1024, 120, state);
    widget_projected(widget);
    widget->last_yaw = yaw;
    widget->last_pitch = pitch;
    widget->last_is_fast = pose.is_fast;
    widget->last_state = (uint8_t)state;
    return 1;
}

/*********************************************************************
 * @fn      widget_projected
 *
 * @brief   Call once after mesh_prepare to update the draw area and dirty rectangles.
 *
 * @param   widget - Widget pointer
 *
 * @return  none
 */
void widget_projected(MeshWidget *widget)
{
    widget->ready = 1;
    widget_update_draw_area(widget);
}

/*********************************************************************
 * @fn      widget_rect
 *
 * @brief   Set the 3D viewport size and position; fails if the size exceeds the widget.
 *
 * @param   widget - Widget pointer
 * @param   bounds - Target viewport rectangle (LCD pixels)
 *
 * @return  1 on success, 0 invalid size
 */
int widget_rect(MeshWidget *widget, MeshRect bounds)
{
    if(bounds.width > widget->width || bounds.height > widget->height ||
       !mesh_viewport(bounds.width, bounds.height))
    {
        return 0;
    }
    if(widget->view_width != bounds.width || widget->view_height != bounds.height)
    {
        widget_invalidate(widget, widget->draw_area);
        widget->draw_area = (MeshRect){0};
        widget->ready = 0;
        widget->view_width = bounds.width;
        widget->view_height = bounds.height;
    }
    widget_place(widget, bounds.x, bounds.y, widget->transparent, widget->visible);
    return 1;
}

/*********************************************************************
 * @fn      widget_place
 *
 * @brief   Move/show/hide the widget and mark both old and new viewports dirty.
 *
 * @param   widget - Widget pointer
 * @param   x - New viewport start X
 * @param   y - New viewport start Y
 * @param   transparent - Non-zero for transparent background
 * @param   visible - Non-zero to show
 *
 * @return  none
 */
void widget_place(MeshWidget *widget, int x, int y, int transparent, int visible)
{
    if(widget->allow_outside)
    {
        x = min_int(widget->width, max_int(-widget->view_width, x));
        y = min_int(widget->height, max_int(-widget->view_height, y));
    }
    else
    {
        x = min_int(widget->width - widget->view_width, max_int(0, x));
        y = min_int(widget->height - widget->view_height, max_int(0, y));
    }
    if(widget->x == x && widget->y == y &&
       widget->transparent == !!transparent && widget->visible == !!visible)
    {
        return;
    }
    /* Invalidate the whole old viewport: the model is anchored in LCD coordinates, so it may stay in place when the frame moves; clear old window ghosts */
    MeshRect prior = widget_viewport_rect(widget);
    widget_invalidate(widget, prior);
    widget_invalidate(widget, widget->draw_area);
    widget->x = x;
    widget->y = y;
    widget->transparent = !!transparent;
    widget->visible = !!visible;
    mesh_view_origin(widget->x, widget->y);
    widget->ready = 0;
    widget->draw_area = (MeshRect){0};
    widget_invalidate(widget, widget_viewport_rect(widget));
}

/* ---------- Input: hit testing and gesture capture ---------- */

/*********************************************************************
 * @fn      widget_touch
 *
 * @brief   Forward a touch sample; on press, capture the gesture if it hits the viewport; keep forwarding during release debounce.
 *
 * @param   widget - Widget pointer
 * @param   now_ms - Current timestamp in milliseconds
 * @param   down - 1 pressed, 0 released
 * @param   x - Touch X (LCD pixels)
 * @param   y - Touch Y (LCD pixels)
 *
 * @return  1 widget owns the gesture, 0 not captured
 */
int widget_touch(MeshWidget *widget, uint32_t now_ms, int down, int x, int y)
{
    if(down && !widget->pressed)
    {
        MeshRect viewport = widget_viewport_rect(widget);
        widget->captured = widget->visible &&
                           x >= viewport.x && x < viewport.x + viewport.width &&
                           y >= viewport.y && y < viewport.y + viewport.height;
    }
    widget->pressed = down;
    if(widget->captured)
    {
        motion_touch(now_ms, down, x, y);
    }
    /* Continue forwarding up samples through the sensor debounce period. */
    return down && widget->captured;
}

/* ---------- Output: dirty windows and strip drawing ---------- */

/*********************************************************************
 * @fn      widget_next
 *
 * @brief   Pop the next dirty window, with width limited to MESH_MAX_WIDTH.
 *
 * @param   widget - Widget pointer
 * @param   out_rect - Output dirty window
 *
 * @return  1 window available, 0 dirty queue empty
 */
int widget_next(MeshWidget *widget, MeshRect *out_rect)
{
    if(!widget->dirty_count)
    {
        return 0;
    }
    MeshRect *pending = widget->dirty + widget->dirty_count - 1;
    *out_rect = *pending;
    /* Split on the viewport edges. Inside windows can then be compacted
     * forward in the DMA slot without overwriting unread pixels. */
    int end = min_int(out_rect->x + out_rect->width, out_rect->x + MESH_MAX_WIDTH);
    if(out_rect->x < widget->x)
    {
        end = min_int(end, widget->x);
    }
    else if(out_rect->x < widget->x + widget->view_width)
    {
        end = min_int(end, widget->x + widget->view_width);
    }
    out_rect->width = end - out_rect->x;
    pending->x = end;
    pending->width -= out_rect->width;
    if(!pending->width)
    {
        widget->dirty_count--;
    }
    return 1;
}

/*********************************************************************
 * @fn      widget_fill_base
 *
 * @brief   Fill one row region with the background callback or black.
 *
 * @param   widget - Widget pointer
 * @param   x - LCD pixel X
 * @param   y - LCD pixel Y
 * @param   dst - Output RGB565 buffer
 * @param   count - Number of output pixels
 *
 * @return  none
 */
static void widget_fill_base(MeshWidget *widget, int x, int y, uint16_t *dst, int count)
{
    if(count <= 0)
    {
        return;
    }
    if(widget->background)
    {
        widget->background(widget->context, x, y, dst, count);
    }
    else
    {
        for(int i = 0; i < count; i++)
        {
            dst[i] = 0;
        }
    }
}

/*********************************************************************
 * @fn      widget_local_background
 *
 * @brief   Background callback adapter: converts viewport coordinates to LCD coordinates and clips to the screen,
 *          avoiding passing out-of-range coordinates to app bitmap or GUI callbacks.
 *
 * @param   context - Widget pointer
 * @param   x - Start X within the viewport
 * @param   y - Viewport row Y
 * @param   dst - Output RGB565 buffer
 * @param   count - Number of output pixels
 *
 * @return  none
 */
static void widget_local_background(void *context, int x, int y, uint16_t *dst, int count)
{
    MeshWidget *widget = context;
    x += widget->x;
    y += widget->y;
    int left = min_int(count, max_int(0, -x));
    int right = max_int(left, min_int(count, widget->width - x));
    if(y < 0 || y >= widget->height)
    {
        left = right = 0;
    }
    for(int i = 0; i < left; i++)
    {
        dst[i] = 0;
    }
    widget_fill_base(widget, x + left, y, dst + left, right - left);
    for(int i = right; i < count; i++)
    {
        dst[i] = 0;
    }
}

/*********************************************************************
 * @fn      widget_paint
 *
 * @brief   Paint several rows of a dirty window from LCD row y into out; returns rows written.
 *
 * @param   widget - Widget pointer
 * @param   area - Dirty window
 * @param   y - Starting LCD row
 * @param   out - Output buffer (capacity MESH_STRIP_PIXELS)
 *
 * @return  Rows written, 0 means invalid arguments
 */
int widget_paint(MeshWidget *widget, MeshRect area, int y, uint16_t *out)
{
    if(area.width <= 0 || area.width > MESH_MAX_WIDTH ||
       y < area.y || y >= area.y + area.height)
    {
        return 0;
    }
    int rows = min_int(area.y + area.height - y,
                       MESH_ROWS - ((y - widget->y) & (MESH_ROWS - 1)));
    MeshRect part = rect_clip((MeshRect){area.x, y, area.width, rows}, widget->draw_area);
    int band = (y - widget->y) & ~(MESH_ROWS - 1);
    int render = part.width && part.height;
    if(render)
    {
        MeshFill background = 0;
        if(widget->transparent && widget->background)
        {
            background = widget_local_background;
        }
        mesh_layer(band, out, background, widget);
    }
    for(int row = 0; row < rows; row++)
    {
        uint16_t *dst = out + row * area.width;
        if(render && y + row >= widget->y && y + row < widget->y + widget->view_height)
        {
            const uint16_t *src = out + (y + row - widget->y - band) * widget->view_width +
                                  (area.x - widget->x);
            if(src != dst)
            {
                for(int i = 0; i < area.width; i++)
                {
                    dst[i] = src[i];
                }
            }
        }
        else
        {
            widget_fill_base(widget, area.x, y + row, dst, area.width);
        }
        if(widget->foreground)
        {
            widget->foreground(widget->context, area.x, y + row, dst, area.width);
        }
    }
    return rows;
}
