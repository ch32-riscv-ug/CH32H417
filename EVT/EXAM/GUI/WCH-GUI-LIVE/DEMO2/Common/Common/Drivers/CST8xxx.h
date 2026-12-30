/********************************** (C) COPYRIGHT  *******************************
* File Name          : CST8xxx.h
* Author             : WCH
* Version            : V1.0.0
* Date               : 2026/12/29
* Description        : CST8xxx touch panel interface (ported from Robot_3D_Demo).
*********************************************************************************
* Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#ifndef __CST8XXX_H
#define __CST8XXX_H

#include "soft_iic.h"

#ifndef TOUCH_MAX
#define TOUCH_MAX 5
#endif

typedef struct
{
    uint8_t  gesture; /* 0=none, 1=down, 2=up, 3=left, 4=right,
                           5=click, 0x0B=double-click, 0x0C=long-press */
    uint8_t  fingers; /* 0 or 1 */
    uint16_t x;       /* raw X, 0..239 */
    uint16_t y;       /* raw Y, 0..319 */
} cst8xxx_touch_t;

void    CST8XXX_Init(void);
uint8_t cst8xxx_read(cst8xxx_touch_t* t);

#endif
