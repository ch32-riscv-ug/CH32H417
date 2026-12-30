/*********************************************************************
 * File Name          : board.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : Board implementation: clock and time base, touch sampling, DMA presenting, display recovery.
 *********************************************************************
 * Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 ********************************************************************/

/* Board implementation: clock -> touch sampling -> DMA presenting -> fault recovery.
 * 用到的引脚统一列在 main.c 开头。
 */
#include "board.h"
#include "debug.h"
#include "LCD.h"
#include "CST8XXX.h"
#include "system_ch32h417.h"

static uint16_t strips[2][MESH_STRIP_PIXELS] __attribute__((aligned(4)));
static uint32_t next_touch_ms;

static uint32_t errors = 0; /* LCD DMA recovery count */

/* ---------- Clock and board initialization ---------- */

/*********************************************************************
 * @fn      board_time_init
 *
 * @brief   Initialize TIM2 as a 0.1 ms time base; independent of the SysTick used by Delay_*.
 *          At the current clock PCLK1 = HCLK; sample often enough before the 16-bit counter wraps.
 *
 * @return  none
 */
static void board_time_init(void)
{
    RCC_HB1PeriphClockCmd(RCC_HB1Periph_TIM2, ENABLE);
    TIM2->CTLR1 = 0;
    TIM2->PSC = (uint16_t)(HCLKClock / 10000u - 1); /* TIM2 时钟为 HCLK；V5F 的 SystemCoreClock 为 400MHz，不能直接使用 */
    TIM2->ATRLR = 0xffff;
    TIM2->SWEVGR = TIM_UG;
    TIM2->INTFR = 0;
    TIM2->CTLR1 = TIM_CEN;
}

/*********************************************************************
 * @fn      board_now_ms
 *
 * @brief   Monotonic millisecond clock derived from TIM2; call continuously from the main loop and DMA waits.
 *
 * @return  Millisecond count
 */
uint32_t board_now_ms(void)
{
    static uint16_t previous;
    static uint32_t ms;
    uint16_t ticks = (uint16_t)(TIM2->CNT - previous);
    uint16_t elapsed = ticks / 10; /* 10 ticks = 1 ms; keep the remainder for next time */
    previous += elapsed * 10;
    ms += elapsed;
    return ms;
}


/*********************************************************************
 * @fn      board_init
 *
 * @brief   Board initialization: clock update, Delay, printf, LCD, touch and TIM2 time base.
 *
 * @return  none
 */
void board_init(void)
{
    SystemAndCoreClockUpdate();
    Delay_Init();
    USART_Printf_Init(115200);
    printf("Robot_3D_Demo H417 V5F CoreClk=%lu Hz HCLK=%lu Hz\r\n",
           (unsigned long)SystemCoreClock, (unsigned long)HCLKClock);
    LCD_Init();
    CST8XXX_Init();
    board_time_init();
}

/* ---------- Touch: hardware read-only, does not decide expressions ---------- */

/*********************************************************************
 * @fn      board_read_touch
 *
 * @brief   Returns at most one CST8xxx touch sample every 8 ms, with coordinates converted to landscape LCD pixels.
 *
 * @param   sample - Output touch sample (time, pressed state and LCD coordinates)
 *
 * @return  1 sample returned, 0 sampling time not reached yet
 */
int board_read_touch(BoardTouch *sample)
{
    uint32_t now_ms = board_now_ms();
    if((int32_t)(now_ms - next_touch_ms) < 0)
    {
        return 0;
    }
    next_touch_ms = now_ms + 8;
    sample->time_ms = now_ms;
    cst8xxx_touch_t touch = {0};
    sample->down = cst8xxx_read(&touch);
    /* CST8xxx portrait raw coordinates (x 0..239, y 0..319) -> CH32H417 LCD landscape pixels */
#if USE_HORIZONTAL == 3
    sample->x = LCD_W - 1 - (int)touch.y;
    sample->y = LCD_H - 1 - (int)touch.x;
#else
    sample->x = LCD_W - 1 - (int)touch.x;
    sample->y = (int)touch.y;
#endif

    return 1;
}

/* ---------- LCD strip transfer and recovery ---------- */

/*********************************************************************
 * @fn      board_wait_strip
 *
 * @brief   Wait for the DMA strip transfer to complete (including SPI shifter BSY), continuing touch sampling while waiting.
 *
 * @param   started_ms - DMA start time of this strip
 * @param   service - Service callback during the DMA wait, may be NULL
 *
 * @return  1 done, 0 timeout or DMA error
 */
static int board_wait_strip(uint32_t started_ms, void (*service)(void))
{
    while(SPI2_DMA_TX_CH->CNTR || (SPI2->STATR & SPI_I2S_FLAG_BSY))
    {
        if(DMA_GetFlagStatus(DMA1, DMA1_FLAG_TE3) || board_now_ms() - started_ms > 25)
        {
            static unsigned fail_prints;
            if(fail_prints < 8)
            {
                fail_prints++;
                printf("LCD wait fail %u: CNTR=%u STATR=%04x INTFR=%08x CFGR=%08x PADDR=%08x MADDR=%08x elapsed=%lu\r\n",
                       fail_prints, (unsigned)SPI2_DMA_TX_CH->CNTR, (unsigned)SPI2->STATR,
                       (unsigned)DMA1->INTFR, (unsigned)SPI2_DMA_TX_CH->CFGR,
                       (unsigned)SPI2_DMA_TX_CH->PADDR, (unsigned)SPI2_DMA_TX_CH->MADDR,
                       (unsigned long)(board_now_ms() - started_ms));
            }
            return 0;
        }
        if(service)
        {
            service();
        }
    }
    return !DMA_GetFlagStatus(DMA1, DMA1_FLAG_TE3);
}

/*********************************************************************
 * @fn      board_present_frame
 *
 * @brief   Push strips to the LCD through SPI2 double-buffered DMA by dirty-rectangle windows, keeping CS low for the whole window.
 *
 * @param   view - Current model widget
 * @param   service - Service callback during DMA waits, may be NULL
 *
 * @return  1 on success, 0 on DMA failure; caller must recover the display
 */
int board_present_frame(MeshWidget *view, void (*service)(void))
{
    MeshRect area;
    while(widget_next(view, &area))
    {
        LCD_SetWindows(area.x, area.y, area.x + area.width - 1, area.y + area.height - 1);
        /* Pixel phase uses 16-bit SPI frames: RGB565 halfwords are shifted out MSB first. */
        SPI2_SetDataSize(SPI_DataSize_16b);
        LCD_DC_SET(); /* Data mode */
        LCD_CS_CLR();

        uint32_t started_ms = 0; /* DMA start time of the previous slot */
        unsigned slot = 0;       /* Currently filled double-buffer index */
        for(int y = area.y; y < area.y + area.height;)
        {
            int lines = widget_paint(view, area, y, strips[slot]);
            if(!lines)
            {
                static unsigned paint_fail_prints;
                if(paint_fail_prints < 4)
                {
                    paint_fail_prints++;
                    printf("LCD paint fail: area=%d,%d,%d,%d y=%d\r\n",
                           area.x, area.y, area.width, area.height, y);
                }
                LCD_CS_SET();
                SPI2_SetDataSize(SPI_DataSize_8b);
                return 0;
            }

            unsigned pixels = (unsigned)lines * area.width;

            /* Send the first strip immediately; later ones must wait for the previous slot's DMA+SPI completion */
            if(y != area.y && !board_wait_strip(started_ms, service))
            {
                return 0;
            }
            started_ms = board_now_ms();
            __asm__ volatile("fence rw,rw" ::: "memory"); /* Let DMA read only after the CPU finishes writing */
            SPI2_Write_DMA16(strips[slot], (uint16_t)pixels);
            slot ^= 1; /* Switch to the other slot, overlapping DMA */
            y += lines;
            if(service)
            {
                service();
            }
        }

        /* Wait for the last strip of the window to finish before raising CS */
        if(!board_wait_strip(started_ms, service))
        {
            return 0;
        }
        LCD_CS_SET();
        SPI2_SetDataSize(SPI_DataSize_8b);
    }
    return 1;
}

/*********************************************************************
 * @fn      board_recover_display
 *
 * @brief   Display recovery after an LCD DMA failure: stop and clear DMA, reset SPI2 and reinitialize the LCD.
 *
 * @return  none
 */
void board_recover_display(void)
{
    ++errors;
    DMA_Cmd(SPI2_DMA_TX_CH, DISABLE);
    DMA_ClearFlag(DMA1, DMA1_FLAG_GL3);
    LCD_CS_SET();
    SPI_I2S_DeInit(SPI2);
    LCD_Init();
    printf("LCD DMA recovery %lu\r\n", (unsigned long)errors);
}


