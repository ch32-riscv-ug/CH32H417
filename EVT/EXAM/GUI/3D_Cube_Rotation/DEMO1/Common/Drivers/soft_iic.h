/********************************** (C) COPYRIGHT  *******************************
* File Name          : soft_iic.h
* Author             : WCH
* Version            : V1.0.0
* Date               : 2026/12/29
* Description        : This file provides some prototypes and defines .
*********************************************************************************
* Copyright (c) 2025 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/
#ifndef __Soft_IIC_H
#define __Soft_IIC_H

#include "debug.h"

#define ACK_OK  1
#define ACK_ERR 0

/*********************************************************************
 * @fn      Soft_IIC_GPIO_Config
 *
 * @brief   Configure GPIO pins used by the software I2C bus.
 *
 * @return  none
 */
void    Soft_IIC_GPIO_Config(void);

/*********************************************************************
 * @fn      Soft_IIC_SetHalfUs
 *
 * @brief   Set the software I2C delay unit count (default 4, as in the reference demo).
 *
 * @param   us - delay unit count, each unit is 30 NOPs
 *
 * @return  none
 */
void    Soft_IIC_SetHalfUs(uint32_t us);

/*********************************************************************
 * @fn      Soft_IIC_Probe
 *
 * @brief   Send the address byte of a 7-bit slave and return its ACK status.
 *
 * @param   addr7 - 7-bit I2C address
 *
 * @return  SOFT_IIC_ACK_OK on ACK, SOFT_IIC_ACK_ERR otherwise
 */
uint8_t Soft_IIC_Probe(uint8_t addr7);

/*********************************************************************
 * @fn      Soft_IIC_Start
 *
 * @brief   Generate a software I2C START condition.
 *
 * @return  none
 */
void    Soft_IIC_Start(void);

/*********************************************************************
 * @fn      Soft_IIC_Stop
 *
 * @brief   Generate a software I2C STOP condition.
 *
 * @return  none
 */
void    Soft_IIC_Stop(void);

/*********************************************************************
 * @fn      Soft_IIC_ACK
 *
 * @brief   Send an ACK bit on the software I2C bus.
 *
 * @return  none
 */
void    Soft_IIC_ACK(void);

/*********************************************************************
 * @fn      Soft_IIC_NoACK
 *
 * @brief   Send a NACK bit on the software I2C bus.
 *
 * @return  none
 */
void    Soft_IIC_NoACK(void);

/*********************************************************************
 * @fn      Soft_IIC_WaitACK
 *
 * @brief   Wait for an ACK from the software I2C slave.
 *
 * @return  SOFT_IIC_ACK_OK on ACK, SOFT_IIC_ACK_ERR otherwise
 */
uint8_t Soft_IIC_WaitACK(void);

/*********************************************************************
 * @fn      Soft_IIC_WriteByte
 *
 * @brief   Write one byte over the software I2C bus.
 *
 * @param   IIC_Data - byte to write
 *
 * @return  SOFT_IIC_ACK_OK on ACK, SOFT_IIC_ACK_ERR on NACK
 */
uint8_t Soft_IIC_WriteByte(uint8_t IIC_Data);

/*********************************************************************
 * @fn      Soft_IIC_ReadByte
 *
 * @brief   Read one byte from the software I2C bus.
 *
 * @param   ACK_Mode - ACK/NACK mode sent after reading
 *
 * @return  received byte
 */
uint8_t Soft_IIC_ReadByte(uint8_t ACK_Mode);

/*********************************************************************
 * @fn      Soft_IIC_ScanAddress
 *
 * @brief   Scan software I2C addresses and collect responding devices.
 *
 * @param   addr_list - output address list
 * @param   max_num - maximum addresses to store
 *
 * @return  number of devices found
 */
uint8_t Soft_IIC_ScanAddress(uint8_t *addr_list, uint8_t max_num);

#endif
