/*********************************************************************
 * File Name          : wvui_port_display.h
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : GUI display porting layer interface declarations.
 *********************************************************************************
* Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#ifndef WVUI_PORT_DISPLAY_H
#define WVUI_PORT_DISPLAY_H

#include <stdint.h>
#include "wvui_port.h"

/* LCD low-level driver interfaces */
int lcd_init(void);
void lcd_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
void lcd_write_pixels(const uint16_t *pixels, uint32_t count);
void lcd_wait_done(void);
void lcd_end_transaction(void);

/* Configure and get the GUI display port */
void wvui_port_display_configure(uint8_t async);
const wvui_port_t *wvui_port_display(void);

#endif /* WVUI_PORT_DISPLAY_H */
