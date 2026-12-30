/*********************************************************************
 * File Name          : wvui_port_input.h
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : GUI input porting layer interface declarations.
 *********************************************************************************
* Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#ifndef WVUI_PORT_INPUT_H
#define WVUI_PORT_INPUT_H

#include "wvui_input_port.h"

/* Get the GUI input port */
const wvui_input_port_t *wvui_port_input(void);

#endif /* WVUI_PORT_INPUT_H */
