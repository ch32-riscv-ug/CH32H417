/*********************************************************************
 * File Name          : app.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : Application layer implementation: model/layout loading, touch dispatch and user logic.
 *********************************************************************
 * Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 ********************************************************************/
#include "app.h"
#include "board.h"
#include "scene.h"
#include "debug.h"
#include "LCD.h"

/* Expression assets come from model.h; touch binding is in widget.c, rasterization in mesh.c. */

#ifndef MESH_SCENE
#define MESH_SCENE SCENE_MODE_BLACK
#endif

/* 模型与背景图定义在 model.h 中，链接到共享 SRAM 的 .shared_assets 段 */
#ifdef MESH_IMPORT
#include <active_model.h>
#else
#include "model.h"
#endif

/* Web layout is optional; older headers containing only the model still compile standalone. */
#ifdef MESH_LAYOUT_SCENE
#undef MESH_SCENE
#define MESH_SCENE MESH_LAYOUT_SCENE
#endif

static Scene scene;
static int is_pause_ui;

/* =========================================================================
 * USER APP -- non-UI business logic (write it here)
 * Place sensors / protocols / state machines / control algorithms in this area.
 * init is called once after LCD/touch are ready; update runs once per main loop (before presenting).
 * ========================================================================= */

/*********************************************************************
 * @fn      app_logic_init
 *
 * @brief   Non-UI business initialization, e.g. peripherals, protocol stacks, business state.
 *
 * @return  none
 */
static void app_logic_init(void)
{
    /* TODO: non-UI initialization, e.g. peripherals, protocol stacks, business state */
}

/*********************************************************************
 * @fn      app_logic_update
 *
 * @brief   Non-UI periodic task; use now_ms for rate limiting/timeouts; call widget APIs when changing the screen.
 *
 * @param   now_ms - Current timestamp in milliseconds
 *
 * @return  none
 */
static void app_logic_update(uint32_t now_ms)
{
    (void)now_ms;
    /* TODO: non-UI periodic task; use now_ms for rate limiting / timeouts.
     * When the screen needs an update, call widget_invalidate / widget_refresh etc.;
     * do not drive SPI/LCD directly here.
     * Manual switch: widget_set_state(&scene.view, MESH_STATE_PRESSED);
     * Restore default: widget_set_state(&scene.view, MESH_STATE_DEFAULT);
     * Restore touch binding: widget_bind_press(&scene.view, 1); */
}

/* ---------- Model and layout initialization ---------- */

/*********************************************************************
 * @fn      app_init
 *
 * @brief   Initialize the scene and model/layout resources; must be called after board_init.
 *
 * @return  1 on success, 0 if the model is invalid
 */
int app_init(void)
{
    scene_display(&scene, (SceneMode)MESH_SCENE, LCD_W, LCD_H);
    if(!widget_load(&scene.view, mesh_model, sizeof(mesh_model), 0))
    {
        printf("Invalid mesh model\r\n");
        return 0;
    }

#ifdef MESH_HAS_PRESSED_MODEL
    widget_bind_model(&scene.view, mesh_pressed_model, sizeof(mesh_pressed_model));
#endif
#ifdef MESH_LAYOUT_SCENE
    MeshRect box = MESH_LAYOUT_RECT;
    widget_rect(&scene.view, box);
    widget_place(&scene.view, box.x, box.y, MESH_LAYOUT_TRANSPARENT, 1);
    is_pause_ui = MESH_LAYOUT_PAUSED;
#ifdef MESH_LAYOUT_PICTURE
    scene.picture = mesh_background;
#endif
#endif

    printf("Model bytes=%lu\r\n", (unsigned long)sizeof(mesh_model));
    app_logic_init();
    return 1;
}

/*********************************************************************
 * @fn      app_view
 *
 * @brief   Get the single active widget for frame presenting or external events calling widget_* APIs.
 *
 * @return  Active widget pointer
 */
MeshWidget *app_view(void)
{
    return &scene.view;
}

/* ---------- Touch dispatch: pause button first, remaining input goes to the model widget ---------- */

/*********************************************************************
 * @fn      app_sample_touch
 *
 * @brief   Sample and dispatch touch: pause-button press edge toggles pause, remaining input goes to the model widget.
 *
 * @return  none
 */
void app_sample_touch(void)
{
    BoardTouch sample;
    if(!board_read_touch(&sample))
    {
        return;
    }
    uint32_t now_ms = sample.time_ms;
    int down = sample.down, x = sample.x, y = sample.y;
    static int button_held;        /* Pause button currently held (swallows drags) */
    static uint32_t last_down_ms;  /* Timestamp of the most recent touch-down */

    if(down)
    {
        /* Press edge on the HUD pause button: toggle pause without dragging the model */
        if(!scene.view.pressed && !button_held &&
           SCENE_MODE_HAS_HUD(scene.scene_mode) &&
           scene_button(x, y))
        {
            button_held = 1;
            is_pause_ui = !is_pause_ui;
        }
        last_down_ms = now_ms;
    }
    else if(now_ms - last_down_ms >= 16)
    {
        button_held = 0; /* Allow a new gesture after release plus 16 ms debounce */
    }

    /* Do not forward to widget while the pause button is held, avoiding accidental model rotation */
    if(!button_held)
    {
        widget_touch(&scene.view, now_ms, down, x, y);
    }
}

/* ---------- Per-frame update; actual frame presenting is scheduled by main / board ---------- */

/*********************************************************************
 * @fn      app_update
 *
 * @brief   Per-frame update: user logic -> widget state/expression -> scene background and HUD.
 *
 * @param   now_ms - Current timestamp in milliseconds
 *
 * @return  none
 */
void app_update(uint32_t now_ms)
{
    app_logic_update(now_ms);
    widget_tick(&scene.view, now_ms);
    scene_update(&scene, now_ms, (SceneMode)MESH_SCENE, is_pause_ui);
}
