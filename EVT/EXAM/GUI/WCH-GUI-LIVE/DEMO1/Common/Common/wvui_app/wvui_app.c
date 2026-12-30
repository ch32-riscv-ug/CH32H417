/*********************************************************************
 * File Name          : wvui_app.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : GUI application entry and refresh tick.
 *********************************************************************************
* Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#include "debug.h"
#include "wvui_app.h"

/* Application refresh period in milliseconds */
#define APP_REFRESH_MS (20u)
/* TIM4 millisecond tick (counter >> 3) wraps every 8192 ms */
#define APP_TICK_WRAP_MS (8192u)

/* Last refresh timestamp in milliseconds */
static uint16_t s_last_ms;
/* Application tick started flag */
static uint8_t s_started;

/*********************************************************************
 * @fn      app_init
 *
 * @brief   Initialize the GUI application and load the first page.
 *
 * @return  0 on success, non-zero on failure.
 */
int app_init(void)
{
    wvui_rect_t all;
    int16_t w = 0;
    int16_t h = 0;

    wvui_screen_size(&w, &h);

    all.x0 = 0;
    all.y0 = 0;
    all.x1 = (int16_t)(w - 1);
    all.y1 = (int16_t)(h - 1);

    if (wvui_page_reset(wvui_page1()) != 1u)
    {
        printf("FAIL: page1\r\n");
        return 1;
    }

    wvui_invalidate(all);

    return 0;
}

/*********************************************************************
 * @fn      wvui_app_tick
 *
 * @brief   Poll GUI frames at the configured refresh period.
 *
 * @return  none.
 */
void wvui_app_tick(void)
{
    uint16_t now = (uint16_t)(TIM_GetCounter(TIM4) >> 3);
    uint16_t elapsed;

    if (s_started == 0u)
    {
        s_started = 1u;
        s_last_ms = now;
    }

    /* TIM4 millisecond tick wraps at 8192 ms, handle wrap explicitly */
    if (now >= s_last_ms)
    {
        elapsed = (uint16_t)(now - s_last_ms);
    }
    else
    {
        elapsed = (uint16_t)(APP_TICK_WRAP_MS - s_last_ms + now);
    }

    if (elapsed >= APP_REFRESH_MS)
    {
        s_last_ms = now;
        wvui_frame_poll();
    }
}
