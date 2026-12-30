/*********************************************************************
 * File Name          : lcd.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : file for lcd screen.
 *********************************************************************************
* Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#include "LCD.h"
#include "debug.h"
#include "LCD_Font.h"

#define LCD_SOFT_RESET          (0x01)
#define LCD_READ_ID             (0x04)
#define LCD_READ_DISPLAY_STATUS (0x09)
#define LCD_ON                  (0x28)
#define LCD_OFF                 (0x29)

#define LCD_SET_X               (0x2a)
#define LCD_SET_Y               (0x2b)
#define LCD_MEM_WRITE           (0x2C)
#define LCD_MEM_READ            (0x2e)

/*********************************************************************
 * @fn      LCD_WR_REG
 *
 * @brief   Send one command byte to the LCD (DC low).
 *
 * @param   data - command register address.
 *
 * @return  none
 */
static void LCD_WR_REG(uint8_t data)
{
    LCD_DC_CLR();
    SPI2_Write(data);
}

/*********************************************************************
 * @fn      LCD_WR_DATA
 *
 * @brief   Send one data byte to the LCD (DC high).
 *
 * @param   data - data byte to write.
 *
 * @return  none
 */
static void LCD_WR_DATA(uint8_t data)
{
    LCD_DC_SET();
    SPI2_Write(data);
}

/*********************************************************************
 * @fn      Lcd_WriteData_16Bit
 * 
 * @brief   write two bytes to the lcd screen
 * 
 * @param   Data - the data to write
 * 
 * @return  none
 */
void Lcd_WriteData_16Bit(uint16_t Data)
{
    SPI2_Write(Data >> 8);
    SPI2_Write(Data);
}

/*********************************************************************
 * @fn      LCD_GPIOInit
 * 
 * @brief   Configuring the control gpio for the lcd screen
 * 
 * @return  none
 */
void LCD_GPIO_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    RCC_HB2PeriphClockCmd(RCC_HB2Periph_GPIOB, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = LCD_LED_PIN;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_Very_High;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_Init(LCD_LED_PORT, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin   = LCD_DC_PIN;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_Very_High;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_Init(LCD_DC_PORT, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin   = LCD_RST_PIN;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_Very_High;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_Init(LCD_RST_PORT, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin   = LCD_CS_PIN;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_Very_High;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_Init(LCD_CS_PORT, &GPIO_InitStructure);

    LCD_LED_CLR();
    LCD_CS_SET();
}

/*********************************************************************
 * @fn      LCD_RESET
 * 
 * @brief   reset the lcd screen by the rst pin
 * 
 * @return  none
 */
void LCD_RESET(void)
{
    Delay_Ms(50);
    LCD_RST_CLR();
    Delay_Ms(100);
    LCD_RST_SET();
    Delay_Ms(50);
}

static const uint8_t lcd_st7789_init_cmds[] = {

    1,
    0x3A,
    0x05,

    2,
    0xB0,
    0x00,
    0xF0,

    5,
    0xB2,
    0x0C,
    0x0C,
    0x00,
    0x33,
    0x33,

    1,
    0xB7,
    0x35,

    1,
    0xBB,
    0x19,

    1,
    0xC0,
    0x2C,

    1,
    0xC2,
    0x01,

    1,
    0xC3,
    0x12,

    1,
    0xC4,
    0x20,

    1,
    0xC6,
    0x0F,

    2,
    0xD0,
    0xA4,
    0xA1,

    14,
    0xE0,
    0xD0,
    0x04,
    0x0D,
    0x11,
    0x13,
    0x2B,
    0x3F,
    0x54,
    0x4C,
    0x18,
    0x0D,
    0x0B,
    0x1F,
    0x23,

    14,
    0xE1,
    0xD0,
    0x04,
    0x0C,
    0x11,
    0x13,
    0x2C,
    0x3F,
    0x44,
    0x51,
    0x2F,
    0x1F,
    0x1F,
    0x20,
    0x23,

    0,
    0x21,

    1,
    0x36,
#if USE_HORIZONTAL == 0
    0,
#elif USE_HORIZONTAL == 1
    (1 << 7) | (1 << 6) | (0 << 5),
#elif USE_HORIZONTAL == 2
    (1 << 6) | (0 << 7) | (1 << 5),
#elif USE_HORIZONTAL == 3
    (1 << 7) | (1 << 5),
#endif

    0,
    0x11,

    0,
    0x29,

    0xff,
    0xff,
};

/*********************************************************************
 * @fn      LCD_exec_init
 *
 * @brief   Execute an LCD initialization command table. Each entry is
 *          a data length, a command, and the following data bytes;
 *          the table ends with a 0xFF command.
 *
 * @param   init_code - pointer to the command table.
 *
 * @return  none
 */
void LCD_Exec_Init(uint8_t* init_code)
{
    uint8_t* p = init_code;

    uint8_t data_len;
    uint8_t cmd;

    LCD_CS_CLR();
    while (1)
    {
        data_len = *p++;
        cmd      = *p++;

        if (cmd == 0xFF)
        {
            break;
        }

        LCD_WR_REG(cmd);

        for (uint8_t i = 0; i < data_len; i++)
        {
            LCD_WR_DATA(*p++);
        }
    }
    LCD_CS_SET();
}

/*********************************************************************
 * @fn      LCD_Init
 *
 * @brief   Initialize SPI2, LCD control GPIOs and the ST7789 panel,
 *          then clear the screen and turn on the backlight.
 *
 * @return  none
 */
void LCD_Init(void)
{

    SPI2_Init();
    SPI2_DMA_Init();
    LCD_GPIO_Init();

    LCD_RESET();

    LCD_CS_CLR();

    LCD_WR_REG(0x28);

    LCD_Exec_Init((uint8_t*)lcd_st7789_init_cmds);

    Delay_Ms(10);

    LCD_Clear(LCD_BLACK);

    Delay_Ms(10);
    LCD_LED_SET();
}

/*********************************************************************
 * @fn      LCD_SetWindows
 * 
 * @brief   Setting LCD display window
 * 
 * @param   xStar -  the bebinning x coordinate of the LCD display window
 *          yStar -  the bebinning y coordinate of the LCD display window
 *          xEnd -  the endning x coordinate of the LCD display window
 *          yEnd -  the endning y coordinate of the LCD display window
 * 
 * @return  none
 */
void LCD_SetWindows(uint16_t xStar, uint16_t yStar, uint16_t xEnd, uint16_t yEnd)
{
    LCD_CS_CLR();
    LCD_WR_REG(LCD_SET_X);
    LCD_WR_DATA(xStar >> 8);
    LCD_WR_DATA(0x00FF & xStar);
    LCD_WR_DATA(xEnd >> 8);
    LCD_WR_DATA(0x00FF & xEnd);

    LCD_WR_REG(LCD_SET_Y);
    LCD_WR_DATA(yStar >> 8);
    LCD_WR_DATA(0x00FF & yStar);
    LCD_WR_DATA(yEnd >> 8);
    LCD_WR_DATA(0x00FF & yEnd);
    LCD_WR_REG(LCD_MEM_WRITE);

    LCD_CS_SET();
}

/*********************************************************************
 * @fn      LCD_LED_SET
 *
 * @brief   Set the LCD backlight pin (PB0) to high level.
 *
 * @return  none
 */
void LCD_LED_SET(void)
{
    LCD_LED_PORT->BSHR = LCD_LED_PIN;
}

/*********************************************************************
 * @fn      LCD_CS_SET
 *
 * @brief   Set the LCD chip select pin (PB12) to high level.
 *
 * @return  none
 */
void LCD_CS_SET(void)
{
    LCD_CS_PORT->BSHR = LCD_CS_PIN;
}

/*********************************************************************
 * @fn      LCD_DC_SET
 *
 * @brief   Set the LCD data/command pin (PB10) to high level.
 *
 * @return  none
 */
void LCD_DC_SET(void)
{
    LCD_DC_PORT->BSHR = LCD_DC_PIN;
}

/*********************************************************************
 * @fn      LCD_RST_SET
 *
 * @brief   Set the LCD reset pin (PB11) to high level.
 *
 * @return  none
 */
void LCD_RST_SET(void)
{
    LCD_RST_PORT->BSHR = LCD_RST_PIN;
}

/*********************************************************************
 * @fn      LCD_LED_CLR
 *
 * @brief   Set the LCD backlight pin (PB0) to low level.
 *
 * @return  none
 */
void LCD_LED_CLR(void)
{
    LCD_LED_PORT->BCR = LCD_LED_PIN;
}

/*********************************************************************
 * @fn      LCD_CS_CLR
 *
 * @brief   Set the LCD chip select pin (PB12) to low level.
 *
 * @return  none
 */
void LCD_CS_CLR(void)
{
    LCD_CS_PORT->BCR = LCD_CS_PIN;
}

/*********************************************************************
 * @fn      LCD_DC_CLR
 *
 * @brief   Set the LCD data/command pin (PB10) to low level.
 *
 * @return  none
 */
void LCD_DC_CLR(void)
{
    LCD_DC_PORT->BCR = LCD_DC_PIN;
}

/*********************************************************************
 * @fn      LCD_RST_CLR
 *
 * @brief   Set the LCD reset pin (PB11) to low level.
 *
 * @return  none
 */
void LCD_RST_CLR(void)
{
    LCD_RST_PORT->BCR = LCD_RST_PIN;
}

/*********************************************************************
 * @fn      SPI2_wait_for_bsy
 *
 * @brief   Wait until SPI2 is no longer busy.
 *
 * @return  none
 */
void SPI2_wait_for_bsy()
{
    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_BSY) == SET)
        ;
}

/*********************************************************************
 * @fn      SPI2_wait_for_txe
 *
 * @brief   Wait until the SPI2 transmit buffer is empty.
 *
 * @return  none
 */
void SPI2_wait_for_txe()
{
    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_TXE) == RESET)
        ;
}

/*********************************************************************
 * @fn      SPI2_wait_for_DMA
 *
 * @brief   Wait until the SPI2 DMA transfer is complete.
 *
 * @return  none
 */
void SPI2_wait_for_DMA()
{
    while (SPI2_DMA_TX_CH->CNTR > 0)
    {
    }
}
 
/*********************************************************************
 * @fn      LCD_Fill
 *
 * @brief   Fill a rectangle with one color, coordinates are inclusive.
 *
 * @param   x1, y1 - start coordinate
 *          x2, y2 - end coordinate
 *          Color  - RGB565 color
 *
 * @return  none
 */
void LCD_Fill(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t Color)
{
    uint32_t count;

    if ((x2 < x1) || (y2 < y1) || (x2 >= LCD_W) || (y2 >= LCD_H))
    {
        return;
    }

    count = (uint32_t)(x2 - x1 + 1) * (y2 - y1 + 1);

    LCD_SetWindows(x1, y1, x2, y2);
    LCD_DC_SET();
    LCD_CS_CLR();

    while (count--)
    {
        Lcd_WriteData_16Bit(Color);
    }

    LCD_CS_SET();
}

void LCD_Clear(uint16_t color)
{
    LCD_Fill(0, 0, LCD_W - 1, LCD_H - 1, color);
}

/*********************************************************************
 * @fn      LCD_Blit
 *
 * @brief   Burst-write an RGB565 rectangle. Pixels must already be
 *          byte-swapped for the SPI LCD (see RGB888_TO_RGB565).
 *********************************************************************/
void LCD_Blit(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *rgb565)
{
    uint32_t bytes;

    if ((w == 0) || (h == 0) || (x >= LCD_W) || (y >= LCD_H))
    {
        return;
    }
    if (((uint32_t)x + w) > LCD_W)
    {
        w = LCD_W - x;
    }
    if (((uint32_t)y + h) > LCD_H)
    {
        h = LCD_H - y;
    }

    bytes = (uint32_t)w * (uint32_t)h * 2u;
    LCD_SetWindows(x, y, (uint16_t)(x + w - 1), (uint16_t)(y + h - 1));
    LCD_DC_SET();
    LCD_CS_CLR();

    while (bytes)
    {
        uint16_t chunk = (bytes > 65532u) ? 65532u : (uint16_t)bytes;
        SPI2_Write_DMA((uint8_t *)rgb565, chunk);
        SPI2_wait_for_DMA();
        SPI2_wait_for_bsy();
        rgb565 = (const uint16_t *)((const uint8_t *)rgb565 + chunk);
        bytes -= chunk;
    }

    LCD_CS_SET();
}

 
static uint8_t lcd_rect_active = 0U;

/*********************************************************************
 * @fn      lcd_rect_finish
 *
 * @brief   Finish the active rectangle DMA transfer.
 *
 * @return  none
 */
static void lcd_rect_finish(void)
{
    SPI2_wait_for_DMA();
    SPI2_wait_for_bsy();
    LCD_CS_SET();
    SPI2_SetDataSize(SPI_DataSize_8b);
    lcd_rect_active = 0U;
}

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
                         const uint16_t *pixels, uint32_t count)
{
    if ((lcd_rect_active != 0U) || (w == 0U) || (h == 0U) || (count == 0U))
    {
        return;
    }

    LCD_SetWindows(x0, y0, (uint16_t)(x0 + w - 1U), (uint16_t)(y0 + h - 1U));

    LCD_CS_CLR();
    LCD_DC_SET();
    SPI2_SetDataSize(SPI_DataSize_16b);
    SPI2_Write_DMA16((uint16_t *)pixels, (uint16_t)count);
    lcd_rect_active = 1U;
}

/*********************************************************************
 * @fn      LCD_RectStreamDone
 *
 * @brief   Poll completion of the active rectangle DMA transfer.
 *
 * @return  1 when the transfer has completed, else 0
 */
uint8_t LCD_RectStreamDone(void)
{
    if (lcd_rect_active == 0U)
    {
        return 1U;
    }
    if ((DMA1->INTFR & SPI2_DMA_TC_FLAG) == RESET)
    {
        return 0U;
    }
    lcd_rect_finish();
    return 1U;
}

/*********************************************************************
 * @fn      LCD_RectStreamWait
 *
 * @brief   Wait for the active rectangle DMA transfer to finish.
 *
 * @return  none
 */
void LCD_RectStreamWait(void)
{
    if (lcd_rect_active == 0U)
    {
        return;
    }
    lcd_rect_finish();
}
