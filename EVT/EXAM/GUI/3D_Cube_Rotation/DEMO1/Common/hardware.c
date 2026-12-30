/********************************** (C) COPYRIGHT  *******************************
* File Name          : hardware.c
* Author             : WCH
* Version            : V1.0.0
* Date               : 2026/12/29
* Description        : This file provides all the hardware firmware functions.
*********************************************************************************
* Copyright (c) 2025 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/
#include "hardware.h"

#include "LCD.h"
#include "CST8XXX.h"
#include "cube3d.h"
#include "touch_gesture.h"
#include "system_ch32h417.h"
/*********************************************************************
 * @fn      Hardware
 *
 * @brief   3D Cube Rotation Effect.
 *
 * @return  none
 */
void Hardware(void)
{
    LCD_Init();
    CST8XXX_Init();
    cube3d_init();
    touch_gesture_init();
    while (1)
    {
        cube3d_render_frame(touch_gesture_poll);
#if CUBE_DEBUG_PIPELINE
        cube3d_pipe_stats_poll();
#endif
    }
}
