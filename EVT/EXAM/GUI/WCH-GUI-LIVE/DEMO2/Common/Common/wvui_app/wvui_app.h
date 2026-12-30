/*********************************************************************
 * File Name          : wvui_app.h
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : GUI application interface declarations.
 *********************************************************************************
* Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#ifndef WVUI_APP_H
#define WVUI_APP_H

#include "wvui.h"

/* Application initialization and refresh tick */
int app_init(void);
void wvui_app_tick(void);

/* Demo pages initialization and tick */
void wvui_demo_pages_init(void);
void wvui_demo_pages_tick(uint32_t ms);

#endif /* WVUI_APP_H */
