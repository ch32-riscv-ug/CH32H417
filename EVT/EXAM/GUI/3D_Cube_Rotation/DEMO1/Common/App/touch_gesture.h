/********************************** (C) COPYRIGHT *******************************
* File Name          : touch_gesture.h
* Author             : WCH
* Version            : V1.0.0
* Date               : 2026/12/29
* Description        : Touch gesture processing interface.
*********************************************************************************
* Copyright (c) 2021 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#ifndef __TOUCH_GESTURE_H
#define __TOUCH_GESTURE_H

/*********************************************************************
 * @fn      touch_gesture_init
 *
 * @brief   Initialize touch gesture timing.
 *
 * @return  none
 */
void touch_gesture_init(void);

/*********************************************************************
 * @fn      touch_gesture_poll
 *
 * @brief   Poll the touch controller and handle drag, long-press and double-tap gestures.
 *
 * @return  none
 */
void touch_gesture_poll(void);

#endif
