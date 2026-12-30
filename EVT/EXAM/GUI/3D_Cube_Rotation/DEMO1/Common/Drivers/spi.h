/********************************** (C) COPYRIGHT  *******************************
* File Name          : spi.h
* Author             : WCH
* Version            : V1.0.0
* Date               : 2026/12/29
* Description        : SPI2 and DMA driver interface for LCD transfers.
*********************************************************************************
* Copyright (c) 2025 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/
#ifndef __SPI_H__
#define __SPI_H__

#include "debug.h"
#include "config.h"

#define SPI2_DMA_TX_CH   DMA1_Channel3 
#define SPI2_DMA_TC_FLAG DMA1_FLAG_TC3  
#define SPI2_DMA_MUX_CH  DMA_MuxChannel3

#define SPI2_DMA_REQ_TX    (65u)
/*********************************************************************
 * @fn      SPI2_Init
 *
 * @brief   Initialize the SPI2 bus for LCD transfers.
 *
 * @return  none
 */
void SPI2_Init(void);

/*********************************************************************
 * @fn      SPI2_DMA_Init
 *
 * @brief   Initialize DMA for SPI2 (same flow as the reference demo).
 *
 * @return  none
 */
void SPI2_DMA_Init(void);

/*********************************************************************
 * @fn      SPI2_Write
 *
 * @brief   Transmit one byte over SPI2 and wait for completion.
 *
 * @param   data - byte to transmit
 *
 * @return  none
 */
void SPI2_Write(uint8_t data);

/*********************************************************************
 * @fn      SPI2_Write_DMA
 *
 * @brief   Start an 8-bit SPI2 DMA transfer.
 *
 * @param   data - source byte buffer
 * @param   len - number of bytes to send
 *
 * @return  none
 */
void SPI2_Write_DMA(uint8_t *data, uint16_t len);

/*********************************************************************
 * @fn      SPI2_SetDataSize
 *
 * @brief   Switch the SPI2 frame size between 8-bit and 16-bit.
 *
 * @param   dataSize - SPI_DataSize_8b or SPI_DataSize_16b
 *
 * @return  none
 */
void SPI2_SetDataSize(uint16_t dataSize);

/*********************************************************************
 * @fn      SPI2_Write_DMA16
 *
 * @brief   Start a 16-bit SPI2 DMA transfer (one half-word per pixel).
 *
 * @param   data - source half-word buffer
 * @param   count - number of half-words to send
 *
 * @return  none
 */
void SPI2_Write_DMA16(uint16_t *data, uint16_t count);

#endif
