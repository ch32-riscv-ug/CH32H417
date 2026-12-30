/********************************** (C) COPYRIGHT *******************************
* File Name          : touch_gesture.c
* Author             : WCH
* Version            : V1.0.0
* Date               : 2026/12/29
* Description        : Touch gesture processing for the 3D cube demo.
*********************************************************************************
* Copyright (c) 2021 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#include "touch_gesture.h"
#include "CST8XXX.h"
#include "cube3d.h"
#include "system_ch32h417.h"

#define TOUCH_SCREEN_X(t)  ((int32_t)(t).y)
#define TOUCH_SCREEN_Y(t)  ((int32_t)(t).x)
  

#define TOUCH_LONGPRESS_MS       600U
#define TOUCH_LONGPRESS_MOVE_PX  8
#define TOUCH_POLL_INTERVAL_MS   8U
#if CUBE_BG_DOUBLE_TAP
#define TOUCH_DOUBLE_TAP_MS        350U
#define TOUCH_DOUBLE_TAP_DIST_PX   24
#endif

typedef struct
{
    int32_t  last_x;        /* last touch position x, screen px */
    int32_t  last_y;        /* last touch position y, screen px */
    int32_t  press_x;       /* press start position x, screen px */
    int32_t  press_y;       /* press start position y, screen px */
    uint32_t press_tick;    /* SysTick value at press start, ticks */
    uint32_t last_poll_tick;/* SysTick value of the last controller poll */
    uint32_t ticks_per_ms;  /* SysTick ticks per millisecond */
    uint8_t  down;          /* 1 while a finger is down */
    uint8_t  moved;         /* 1 once the press became a drag */
    uint8_t  long_done;     /* 1 after the long press action fired */
#if CUBE_BG_DOUBLE_TAP
    uint8_t  click_valid;   /* 1 after the first tap of a double tap */
    int32_t  click_x;       /* first tap position x, screen px */
    int32_t  click_y;       /* first tap position y, screen px */
    uint32_t click_tick;    /* SysTick value at first tap release */
#endif
} touch_state_t;

static touch_state_t touch_state;

#ifdef Core_V3F
#define GESTURE_TICK_ST       SysTick0
#define GESTURE_TICK_ISR_BIT  (1U << 0)
#else
#define GESTURE_TICK_ST       SysTick1
#define GESTURE_TICK_ISR_BIT  (1U << 1)
#endif

/*********************************************************************
 * @fn      systick_start
 *
 * @brief   Start a free-running SysTick up-counter on the HCLK time base.
 *
 * @return  none
 */
static void systick_start(void)
{
    SysTick0->ISR &= ~GESTURE_TICK_ISR_BIT;   /* clear shared status flag */
    GESTURE_TICK_ST->CTLR = 0U;               /* stop before reprogramming */
    GESTURE_TICK_ST->CNT  = 0U;
    GESTURE_TICK_ST->CMP  = 0xFFFFFFFFU;
    GESTURE_TICK_ST->CTLR = (1U << 2) | (1U << 0);
}

/*********************************************************************
 * @fn      tick_now
 *
 * @brief   Return the current SysTick counter value.
 *
 * @return  current tick count
 */
static inline uint32_t tick_now(void)
{
    return GESTURE_TICK_ST->CNT;
}

/*********************************************************************
 * @fn      touch_gesture_init
 *
 * @brief   Initialize touch gesture timing.
 *
 * @return  none
 */
void touch_gesture_init(void)
{
    systick_start();
    touch_state.ticks_per_ms = HCLKClock / 1000U;  
    touch_state.last_poll_tick = tick_now() -
        (TOUCH_POLL_INTERVAL_MS * touch_state.ticks_per_ms);
}

/*********************************************************************
 * @fn      touch_gesture_poll
 *
 * @brief   Poll the touch controller and handle drag, long-press and double-tap gestures.
 *
 * @return  none
 */
void touch_gesture_poll(void)
{
    cst8xxx_touch_t touch;
    uint32_t poll_tick = tick_now();

    if ((touch_state.ticks_per_ms != 0U) &&
        ((uint32_t)(poll_tick - touch_state.last_poll_tick) <
         (TOUCH_POLL_INTERVAL_MS * touch_state.ticks_per_ms)))
    {
        return;
    }
    touch_state.last_poll_tick = poll_tick;

    if (cst8xxx_read(&touch) != 0U)
    {
        int32_t sx = TOUCH_SCREEN_X(touch);
        int32_t sy = TOUCH_SCREEN_Y(touch);

        if (touch_state.down == 0U)
        {
            touch_state.down = 1U;
            touch_state.moved = 0U;
            touch_state.long_done = 0U;
            touch_state.press_x = sx;
            touch_state.press_y = sy;
            touch_state.press_tick = tick_now();
            touch_state.last_x = sx;
            touch_state.last_y = sy;
            cube3d_drag_begin();
        }
        else
        {
            int32_t dx = sx - touch_state.last_x;
            int32_t dy = sy - touch_state.last_y;

            if (touch_state.long_done != 0U)
            {
            }
            else if (touch_state.moved != 0U)
            {
                cube3d_rotate(dx, dy);
            }
            else
            {
                int32_t mx = sx - touch_state.press_x;
                int32_t my = sy - touch_state.press_y;

                if (mx < 0) mx = -mx;
                if (my < 0) my = -my;
                if ((mx + my) > TOUCH_LONGPRESS_MOVE_PX)
                {
                    touch_state.moved = 1U;
                    cube3d_rotate(mx * ((sx >= touch_state.press_x) ? 1 : -1),
                                  my * ((sy >= touch_state.press_y) ? 1 : -1));
                }
#if CUBE_BEVEL_ENABLE
                else if ((touch_state.ticks_per_ms != 0U) &&
                         ((uint32_t)(tick_now() - touch_state.press_tick) >=
                          (TOUCH_LONGPRESS_MS * touch_state.ticks_per_ms)))
                {
                    touch_state.long_done = 1U;
                    (void)cube3d_toggle_bevel();
                }
#endif
            }
            touch_state.last_x = sx;
            touch_state.last_y = sy;
        }
    }
    else if (touch_state.down != 0U)
    {
        touch_state.down = 0U;
        cube3d_drag_end();
#if CUBE_BG_DOUBLE_TAP
        if ((touch_state.moved == 0U) && (touch_state.long_done == 0U))
        {
            uint32_t nowt = tick_now();
            int32_t ddx = touch_state.last_x - touch_state.click_x;
            int32_t ddy = touch_state.last_y - touch_state.click_y;

            if (ddx < 0) ddx = -ddx;
            if (ddy < 0) ddy = -ddy;
            if ((touch_state.click_valid != 0U) &&
                (touch_state.ticks_per_ms != 0U) &&
                ((uint32_t)(nowt - touch_state.click_tick) <=
                 (TOUCH_DOUBLE_TAP_MS * touch_state.ticks_per_ms)) &&
                ((ddx + ddy) <= TOUCH_DOUBLE_TAP_DIST_PX))
            {
                touch_state.click_valid = 0U;
                (void)cube3d_next_bg();
            }
            else
            {
                touch_state.click_valid = 1U;
                touch_state.click_x = touch_state.last_x;
                touch_state.click_y = touch_state.last_y;
                touch_state.click_tick = nowt;
            }
        }
        else
        {
            touch_state.click_valid = 0U;
        }
#endif
    }
}
