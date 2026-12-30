/********************************** (C) COPYRIGHT  *******************************
* File Name          : LCD.h
* Author             : WCH
* Version            : V1.0.0
* Date               : 2026/12/29
* Description        : file for lcd screen.
*********************************************************************************
* Copyright (c) 2025 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#ifndef __LCD_H
#define __LCD_H
#include "spi.h"
#include "config.h"

#define LCD_PANEL_W 240                                                   
#define LCD_PANEL_H 320                                                

#define USE_HORIZONTAL 0                                       

#if USE_HORIZONTAL == 0 || USE_HORIZONTAL == 1
#define LCD_W LCD_PANEL_W                                                
#define LCD_H LCD_PANEL_H                                                
#endif

#if USE_HORIZONTAL == 2 || USE_HORIZONTAL == 3
#define LCD_W LCD_PANEL_H                                                
#define LCD_H LCD_PANEL_W                                                
#endif

#define LCD_SWAP16(x)             ((((x) & 0xFF) << 8) | (((x) >> 8) & 0xFF))

#define RGB888_TO_RGB565(r, g, b) LCD_SWAP16((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xF8) >> 3))

#define LCD_BLACK                 RGB888_TO_RGB565(0, 0, 0)

/*********************************************************************
 * @fn      LCD_LED_SET
 *
 * @brief   Turn the LCD backlight on.
 *
 * @return  none
 */
void LCD_LED_SET(void);

/*********************************************************************
 * @fn      LCD_CS_SET
 *
 * @brief   Set the LCD chip-select pin high.
 *
 * @return  none
 */
void LCD_CS_SET(void);

/*********************************************************************
 * @fn      LCD_DC_SET
 *
 * @brief   Set the LCD data/command pin high.
 *
 * @return  none
 */
void LCD_DC_SET(void);

/*********************************************************************
 * @fn      LCD_RST_SET
 *
 * @brief   Set the LCD reset pin high.
 *
 * @return  none
 */
void LCD_RST_SET(void);

/*********************************************************************
 * @fn      LCD_LED_CLR
 *
 * @brief   Turn the LCD backlight off.
 *
 * @return  none
 */
void LCD_LED_CLR(void);

/*********************************************************************
 * @fn      LCD_CS_CLR
 *
 * @brief   Set the LCD chip-select pin low.
 *
 * @return  none
 */
void LCD_CS_CLR(void);

/*********************************************************************
 * @fn      LCD_DC_CLR
 *
 * @brief   Set the LCD data/command pin low.
 *
 * @return  none
 */
void LCD_DC_CLR(void);

/*********************************************************************
 * @fn      LCD_RST_CLR
 *
 * @brief   Set the LCD reset pin low.
 *
 * @return  none
 */
void LCD_RST_CLR(void);

/*********************************************************************
 * @fn      SPI2_wait_for_bsy
 *
 * @brief   Wait until the SPI2 peripheral is no longer busy.
 *
 * @return  none
 */
void SPI2_wait_for_bsy(void);

/*********************************************************************
 * @fn      SPI2_wait_for_txe
 *
 * @brief   Wait until the SPI2 transmit buffer is empty.
 *
 * @return  none
 */
void SPI2_wait_for_txe(void);

/*********************************************************************
 * @fn      SPI2_wait_for_DMA
 *
 * @brief   Wait until the active SPI2 DMA transfer count reaches zero.
 *
 * @return  none
 */
void SPI2_wait_for_DMA(void);

/*********************************************************************
 * @fn      LCD_Init
 *
 * @brief   Initialize the ST7789 panel GPIO, reset sequence, registers and backlight.
 *
 * @return  none
 */
void LCD_Init(void);

/*********************************************************************
 * @fn      LCD_SetWindows
 *
 * @brief   Set the LCD drawing window coordinates.
 *
 * @param   xStar - window start x
 * @param   yStar - window start y
 * @param   xEnd - window end x
 * @param   yEnd - window end y
 *
 * @return  none
 */
void LCD_SetWindows(uint16_t xStar, uint16_t yStar, uint16_t xEnd, uint16_t yEnd);

/*********************************************************************
 * @fn      LCD_Fill
 *
 * @brief   Fill a rectangular screen area with one color using DMA.
 *
 * @param   x1 - rectangle left
 * @param   y1 - rectangle top
 * @param   x2 - rectangle right
 * @param   y2 - rectangle bottom
 * @param   Color - RGB565 fill color
 *
 * @return  none
 */
void LCD_Fill(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t Color);

/*********************************************************************
 * @fn      LCD_Clear
 *
 * @brief   Clear the whole screen to one color.
 *
 * @param   color - RGB565 clear color
 *
 * @return  none
 */
void LCD_Clear(uint16_t color);

/*********************************************************************
 * @fn      LCD_RectStreamStart
 *
 * @brief   Start asynchronous DMA transmission of one rectangular window.
 *
 * @param   x0 - rectangle left
 * @param   y0 - rectangle top
 * @param   w - rectangle width
 * @param   h - rectangle height
 * @param   pixels - pointer to packed rectangle pixels
 * @param   count - number of 16-bit pixels
 *
 * @return  none
 */
void LCD_RectStreamStart(uint16_t x0, uint16_t y0, uint16_t w, uint16_t h,
                         const uint16_t *pixels, uint32_t count);

/*********************************************************************
 * @fn      LCD_RectStreamDone
 *
 * @brief   Poll completion of the active rectangle DMA transfer.
 *
 * @return  1 when the transfer has completed, else 0
 */
uint8_t LCD_RectStreamDone(void);

/*********************************************************************
 * @fn      LCD_RectStreamWait
 *
 * @brief   Wait for the active rectangle DMA transfer to finish.
 *
 * @return  none
 */
void LCD_RectStreamWait(void);

#endif
