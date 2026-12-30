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

/* Get page instances */
wvui_page_t *wvui_page1(void);
wvui_page_t *wvui_page2(void);

/* Application initialization and refresh tick */
int app_init(void);
void wvui_app_tick(void);

#endif /* WVUI_APP_H */
