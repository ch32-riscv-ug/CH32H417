#include "lcd.h"

#define LCD_FILL_BUF_PIXELS 1024

/* Half-word buffer: stores standard RGB565 directly; 16-bit SPI frame sends the high byte first */
static uint16_t lcd_fill_buf[LCD_FILL_BUF_PIXELS];

/*
 * 16-bit frame polling transmit
 * Write one pixel at a time; fallback only when DMA fails
 */
static void lcd_fill_stream_poll(const uint16_t *buf, uint32_t count)
{
    uint32_t i;

    for (i = 0; i < count; i++)
    {
        while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_TXE) == RESET)
        {
        }
        SPI2->DATAR = buf[i];
    }

    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_BSY) == SET)
    {
    }
}

/*
 * Half-word DMA transmit with timeout protection
 * count is in pixels (half-words), not bytes
 */
static uint8_t lcd_fill_dma_send(const uint16_t *buf, uint32_t count)
{
    uint32_t timeout = 0x100000;

    // while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_BSY) == SET)
    // {
    //     if (--timeout == 0)
    //     {
    //         return 0;
    //     }
    // }

    // timeout = 0x100000;
    SPI2_Write_DMA16((uint16_t *)buf, (uint16_t)count);

    while (SPI2_DMA_TX_CH->CNTR > 0)
    {
        if (--timeout == 0)
        {
            DMA_Cmd(SPI2_DMA_TX_CH, DISABLE);
            return 0;
        }
    }



    return 1;
}

void LCD_Fill(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t Color)
{
    uint32_t i;
    uint32_t total;
    uint32_t offset;
    uint32_t chunk;
    uint8_t  use_dma = 1;

    if (x2 >= LCD_W)
    {
        x2 = LCD_W - 1;
    }

    if (y2 >= LCD_H)
    {
        y2 = LCD_H - 1;
    }

    if (x1 > x2 || y1 > y2)
    {
        return;
    }

    /* Total number of pixels, in half-words */
    total = (uint32_t)(x2 - x1 + 1) * (uint32_t)(y2 - y1 + 1);

    for (i = 0; i < LCD_FILL_BUF_PIXELS; i++)
    {
        lcd_fill_buf[i] = Color;
    }

    /* Window setup and GRAM write commands still use 8-bit frames */
    LCD_SetWindows(x1, y1, x2, y2);

    /* Switch to 16-bit frame for the pixel stage; half-word DMA sends the high byte first */
    SPI2_SetDataSize(SPI_DataSize_16b);

    LCD_CS_CLR();
    LCD_DC_SET();

    offset = 0;

    while (offset < total)
    {
        chunk = total - offset;

        if (chunk > LCD_FILL_BUF_PIXELS)
        {
            chunk = LCD_FILL_BUF_PIXELS;
        }

        if (use_dma && lcd_fill_dma_send(lcd_fill_buf, chunk))
        {
        }
        else
        {
            use_dma = 0;
            lcd_fill_stream_poll(lcd_fill_buf, chunk);
        }

        offset += chunk;
    }

    /* Wait until the last half-word is shifted out before pulling CS high */
    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_TXE) == RESET)
    {
    }

    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_BSY) == SET)
    {
    }

    LCD_CS_SET();

    /* Restore 8-bit frame before sending subsequent commands */
    SPI2_SetDataSize(SPI_DataSize_8b);
}
