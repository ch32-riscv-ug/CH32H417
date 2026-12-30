/*********************************************************************
 * File Name          : app.h
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : Application layer interface: init, touch sampling, frame update and active widget.
 *********************************************************************
 * Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 ********************************************************************/
#ifndef MESH_APP_H
#define MESH_APP_H
#include "widget.h"

/* Application entry: call after board_init; returns 0 if the model is invalid. */
int app_init(void);
/* Handle touch and HUD; may be called from the main loop and during DMA waits. */
void app_sample_touch(void);
/* User logic -> model state/rotation -> background/HUD. */
void app_update(uint32_t now_ms);
/* Single active widget, for frame presenting or external events calling widget_* APIs. */
MeshWidget *app_view(void);
#endif
