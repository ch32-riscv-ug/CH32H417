/*********************************************************************
 * File Name          : wvui_port_display.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : GUI display porting layer based on LCD + SPI DMA.
 *********************************************************************************
* Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#include "wvui_port_display.h"

#include "lcd.h"
#include "spi.h"

/*********************************************************************
 * @fn      lcd_init
 *
 * @brief   Initialize the LCD and its SPI interface.
 *
 * @return  0 on success.
 */
int lcd_init(void)
{

    LCD_Init();
    return 0;
}

/*********************************************************************
 * @fn      lcd_set_window
 *
 * @brief   Set the LCD active window and switch SPI2 to 16-bit data mode.
 *
 * @param   x0 - window start x coordinate.
 * @param   y0 - window start y coordinate.
 * @param   x1 - window end x coordinate.
 * @param   y1 - window end y coordinate.
 *
 * @return  none.
 */
void lcd_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    LCD_SetWindows(x0, y0, x1, y1);
    SPI2_SetDataSize(SPI_DataSize_16b);
}

/*********************************************************************
 * @fn      lcd_dma_wait
 *
 * @brief   Wait for the SPI2 DMA transfer to finish with timeout guard.
 *
 * @return  none.
 */
static void lcd_dma_wait(void)
{
    uint32_t timeout;

    timeout = 0x100000u;
    while (SPI2_DMA_TX_CH->CNTR > 0u)
    {
        if (--timeout == 0u)
        {
            DMA_Cmd(SPI2_DMA_TX_CH, DISABLE);
            break;
        }
    }

    timeout = 0x100000u;
    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_BSY) == SET)
    {
        if (--timeout == 0u)
        {
            break;
        }
    }
}

/*********************************************************************
 * @fn      lcd_write_pixels
 *
 * @brief   Write pixel data to the LCD through SPI2 DMA.
 *
 * @param   pixels - pointer to pixel data.
 * @param   count - number of pixels to write.
 *
 * @return  none.
 */
void lcd_write_pixels(const uint16_t *pixels, uint32_t count)
{
    uint16_t n;

    lcd_dma_wait();

    LCD_CS_CLR();
    LCD_DC_SET();

    while (count > 0u)
    {
        n = (count > 0xFFFFu) ? (uint16_t)0xFFFFu : (uint16_t)count;

        SPI2_Write_DMA16((uint16_t *)pixels, n);

        pixels += n;
        count -= n;

        if (count > 0u)
        {
            lcd_dma_wait();
        }
    }
}

/*********************************************************************
 * @fn      lcd_wait_done
 *
 * @brief   Wait until the current LCD transfer is done.
 *
 * @return  none.
 */
void lcd_wait_done(void)
{
    lcd_dma_wait();
}

/*********************************************************************
 * @fn      lcd_end_transaction
 *
 * @brief   End the current LCD transaction and restore 8-bit SPI mode.
 *
 * @return  none.
 */
void lcd_end_transaction(void)
{
    lcd_dma_wait();

    LCD_CS_SET();
    SPI2_SetDataSize(SPI_DataSize_8b);
}



/* Display port ready flag */
static uint8_t s_ready;

/*********************************************************************
 * @fn      tmpl_set_window
 *
 * @brief   Set the LCD active window through the GUI port callback.
 *
 * @param   x0 - window start x coordinate.
 * @param   y0 - window start y coordinate.
 * @param   x1 - window end x coordinate.
 * @param   y1 - window end y coordinate.
 *
 * @return  none.
 */
static void tmpl_set_window(int16_t x0, int16_t y0, int16_t x1, int16_t y1)
{
    lcd_set_window((uint16_t)x0, (uint16_t)y0, (uint16_t)x1, (uint16_t)y1);
}

/*********************************************************************
 * @fn      tmpl_flush_begin
 *
 * @brief   Start a flush transaction (no operation on this LCD).
 *
 * @return  none.
 */
static void tmpl_flush_begin(void)
{
}

/*********************************************************************
 * @fn      tmpl_flush
 *
 * @brief   Flush pixel data to the LCD through the GUI port callback.
 *
 * @param   pixels - pointer to pixel data.
 * @param   count - number of pixels to flush.
 *
 * @return  none.
 */
static void tmpl_flush(const void *pixels, uint32_t count)
{
    lcd_write_pixels((const uint16_t *)pixels, count);
}

/*********************************************************************
 * @fn      tmpl_flush_wait
 *
 * @brief   Wait for the current flush transfer to complete.
 *
 * @return  none.
 */
static void tmpl_flush_wait(void)
{
    lcd_wait_done();
}

/*********************************************************************
 * @fn      tmpl_flush_end
 *
 * @brief   Finish the flush transaction and release the LCD bus.
 *
 * @return  none.
 */
static void tmpl_flush_end(void)
{
    lcd_end_transaction();
}

/* GUI display port instance */
static wvui_port_t s_port =
{
    .set_window = tmpl_set_window,
    .flush_begin = tmpl_flush_begin,
    .flush = tmpl_flush,
    .flush_wait = tmpl_flush_wait,
    .flush_end = tmpl_flush_end,
    .async = 0u,
    .align_x = 1u,
    .align_y = 1u,
    .paged = 0u,
    .bus_bytes_per_ms = 0u
};

/*********************************************************************
 * @fn      wvui_port_display_configure
 *
 * @brief   Configure the display port async mode and mark it ready.
 *
 * @param   async - non-zero to enable asynchronous flush mode.
 *
 * @return  none.
 */
void wvui_port_display_configure(uint8_t async)
{
    s_port.async = (uint8_t)(async != 0u);
    s_ready = 1u;
}

/*********************************************************************
 * @fn      wvui_port_display
 *
 * @brief   Get the GUI display port instance.
 *
 * @return  pointer to the display port, or NULL if not configured.
 */
const wvui_port_t *wvui_port_display(void)
{
    return (s_ready != 0u) ? &s_port : 0;
}
