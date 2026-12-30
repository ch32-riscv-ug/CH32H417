/*********************************************************************
 * File Name          : wvui_port_input.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : GUI input porting layer based on GT9xx/CST8xxx touch.
 *********************************************************************************
* Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#include "wvui_port_input.h"

#include "config.h"

#if TOUCH_USE_CST8XXX
#include "CST8xxx.h"
#else
#include "GT9xx.h"
#endif

/* Touch panel resolution */
#define WVUI_PANEL_W         (320)
#define WVUI_PANEL_H         (240)
/* Touch coordinate mapping options */
#define WVUI_TOUCH_SWAP_XY   (1)
#define WVUI_TOUCH_MIRROR_X  (0)
#define WVUI_TOUCH_MIRROR_Y  (1)
/* CST8xxx extra orientation tweaks applied after the common mapping:
 * X disabled, Y enabled (with WVUI_TOUCH_MIRROR_Y=1, Y is mirrored twice) */
#define WVUI_CST_MIRROR_X    (0)
#define WVUI_CST_MIRROR_Y    (1)

/* Last pressed state */
static uint8_t s_was_pressed;

/*********************************************************************
 * @fn      read_hardware
 *
 * @brief   Read touch state from the selected controller and map coordinates to the panel.
 *
 * @param   out - input event structure to be filled.
 *
 * @return  none.
 */
static void read_hardware(wvui_indev_t *out)
{
    int16_t x;
    int16_t y;
    uint16_t raw_x;
    uint16_t raw_y;

    #if TOUCH_USE_CST8XXX
    {
        cst8xxx_touch_t touch = {0};

        if (cst8xxx_read(&touch) == 0u)
        {
            out->pressed = 0u;
            s_was_pressed = 0u;
            return;
        }

        raw_x = touch.x;
        raw_y = touch.y;
    }
#else
    if (touchChipInfo.ready == 0u)
    {
        out->pressed = 0u;
        s_was_pressed = 0u;
        return;
    }

    Touch_Scan();

    if ((touchInfo.flag == 0u) || (touchInfo.num == 0u))
    {
        out->pressed = 0u;
        s_was_pressed = 0u;
        return;
    }

    raw_x = touchInfo.x[0];
    raw_y = touchInfo.y[0];
#endif

#if WVUI_TOUCH_SWAP_XY
    {
        uint16_t tmp;

        tmp = raw_x;
        raw_x = raw_y;
        raw_y = tmp;
    }
#endif

    x = (int16_t)raw_x;
    y = (int16_t)raw_y;

#if WVUI_TOUCH_MIRROR_X
    x = (int16_t)(WVUI_PANEL_W - 1 - x);
#endif

#if WVUI_TOUCH_MIRROR_Y
    y = (int16_t)(WVUI_PANEL_H - 1 - y);
#endif

#if TOUCH_USE_CST8XXX
#if WVUI_CST_MIRROR_X
    x = (int16_t)(WVUI_PANEL_W - 1 - x);
#endif
#if WVUI_CST_MIRROR_Y
    y = (int16_t)(WVUI_PANEL_H - 1 - y);
#endif
#endif

    out->x = x;
    out->y = y;
    out->pressed = 1u;

    if (s_was_pressed == 0u)
    {
        s_was_pressed = 1u;
    }
}

/* GUI input port instance */
static const wvui_input_port_t s_input =
{
    .read = read_hardware
};

/*********************************************************************
 * @fn      wvui_port_input
 *
 * @brief   Get the GUI input port instance.
 *
 * @return  pointer to the input port.
 */
const wvui_input_port_t *wvui_port_input(void)
{
    return &s_input;
}
