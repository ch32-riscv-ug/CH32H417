/*********************************************************************
 * File Name          : board.h
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : Board service interface: touch sampling, millisecond time base, DMA presenting and display recovery.
 *********************************************************************
 * Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 ********************************************************************/
#ifndef APP_BOARD_H
#define APP_BOARD_H
#include "widget.h"

/* Board services: LCD / CST8xxx / TIM2 / SPI DMA; business layer needs no register access. */
typedef struct {
    uint32_t time_ms;
    int down, x, y;
} BoardTouch;

void board_init(void);
/* Monotonic millisecond clock; call continuously from the main loop and DMA waits to avoid missing TIM2 wraps. */
uint32_t board_now_ms(void);
/* Returns at most one sample every 8 ms, with coordinates converted to LCD pixels. */
int board_read_touch(BoardTouch *sample);
/* service handles input during DMA waits; returns 0 on failure so the caller recovers the display. */
int board_present_frame(MeshWidget *view, void (*service)(void));
void board_recover_display(void);
#endif
