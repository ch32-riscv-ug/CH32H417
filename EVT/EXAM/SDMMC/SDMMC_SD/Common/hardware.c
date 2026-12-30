/********************************** (C) COPYRIGHT  *******************************
* File Name          : hardware.c
* Author             : WCH
* Version            : V1.0.4
* Date               : 2026/12/29
* Description        : This file provides all the hardware firmware functions.
*********************************************************************************
* Copyright (c) 2025 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/
#include "hardware.h"
#include "sdmmc_sd.h"
#include "string.h"
#include "math.h"
/* Global define */
#define PERF_SECTOR_SIZE        512u                        /* Bytes per sector */
#define PERF_MULTI_BLOCKS       384u                        /* Sectors per multi-block DMA transfer (192KB) */
#define PERF_BUF_SIZE           (PERF_SECTOR_SIZE * PERF_MULTI_BLOCKS)
#define PERF_TEST_SECTORS       3072u                       /* Test area size (1.5MB) */
#define PERF_START_SECTOR       2048u                       /* Start sector, keep clear of the partition table */

/* Global Variable */
__attribute__((aligned(32))) u8 buf[PERF_BUF_SIZE];
__attribute__((aligned(32))) u8 Readbuf[PERF_BUF_SIZE];

/*********************************************************************
 * @fn      show_sdcard_info
 *
 * @brief   SD Card information.
 *
 * @return  none
 */
void show_sdcard_info(void)
{
    switch(SDCardInfo.CardType)
    {
        case SDIO_STD_CAPACITY_SD_CARD_V1_1:printf("Card Type:SDSC V1.1\r\n");break;
        case SDIO_STD_CAPACITY_SD_CARD_V2_0:printf("Card Type:SDSC V2.0\r\n");break;
        case SDIO_HIGH_CAPACITY_SD_CARD:printf("Card Type:SDHC V2.0\r\n");break;
        case SDIO_MULTIMEDIA_CARD:printf("Card Type:MMC Card\r\n");break;
        default:break;
    }
    switch(SD_BusMode)
    {
        case SD_BUS_MODE_DEFAULT:printf("Card Bus Mode:Default Speed\r\n");break;
        case SD_BUS_MODE_HIGH_SPEED:printf("Card Bus Mode:High Speed\r\n");break;
        case SD_BUS_MODE_SDR12:printf("Card Bus Mode:SDR12\r\n");break;
        case SD_BUS_MODE_SDR25:printf("Card Bus Mode:SDR25\r\n");break;
        case SD_BUS_MODE_SDR50:printf("Card Bus Mode:SDR50\r\n");break;
        case SD_BUS_MODE_SDR104:printf("Card Bus Mode:SDR104\r\n");break;
        case SD_BUS_MODE_DDR50:printf("Card Bus Mode:DDR50\r\n");break;
        default:printf("Card Bus Mode:Unknown\r\n");break;
    }
    printf("Card ManufacturerID:%d\r\n",SDCardInfo.SD_cid.ManufacturerID);
    printf("Card RCA:%d\r\n",SDCardInfo.RCA);
    printf("Card Capacity:%d MB\r\n",(u32)(SDCardInfo.CardCapacity>>20));
    printf("Card BlockSize:%dB\r\n\r\n",SDCardInfo.CardBlockSize);
}

/*********************************************************************
 * @fn      perf_timer_init
 *
 * @brief   Configure TIM9 as a 32-bit free-running 1MHz time base.
 *
 * @return  none
 */
static void perf_timer_init(void)
{
    TIM9_12_TimeBaseInitTypeDef tim = {0};

    RCC_HB2PeriphClockCmd(RCC_HB2Periph_TIM9, ENABLE);
    tim.TIM_Prescaler = (uint16_t)(SystemCoreClock / 1000000u - 1u);
    tim.TIM_CounterMode = TIM_CounterMode_Up;
    tim.TIM_Period = 0xFFFFFFFFu;
    tim.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM9_12_TimeBaseInit(TIM9, &tim);
    TIM9_12_SetCounter(TIM9, 0);
    TIM_Cmd(TIM9, ENABLE);
}

/*********************************************************************
 * @fn      perf_get_cycle
 *
 * @brief   Read the TIM9 counter value in microseconds.
 *
 * @return  Elapsed time in microseconds.
 */
static uint32_t perf_get_cycle(void)
{
    return TIM9_12_GetCounter(TIM9);
}

/*********************************************************************
 * @fn      perf_show_rate
 *
 * @brief   Calculate and print the transfer throughput.
 *
 * @param   tag   - Test item name.
 *          bytes - Total number of bytes transferred.
 *          us    - Elapsed time in microseconds.
 *
 * @return  none
 */
static void perf_show_rate(const char *tag, uint32_t bytes, uint32_t us)
{
    uint32_t kb_s;

    if(us == 0)
    {
        us = 1;
    }
    kb_s = (uint32_t)(((uint64_t)(bytes / 1024u) * 1000000ull) / us);
    printf("%s: %d KB, %d us, %d KB/s\r\n", tag, (int)(bytes / 1024u), (int)us, (int)kb_s);
}

/*********************************************************************
 * @fn      Hardware
 *
 * @brief   Initialize the SD card in SDR104 mode and run a speed test.
 *
 * @return  none
 */
void Hardware(void)
{
    uint32_t i;
    uint32_t sector;
    uint32_t cycles;
    uint32_t wr_err = 0;
    uint32_t rd_err = 0;
    uint32_t verify_err = 0;
    uint32_t xfers = PERF_TEST_SECTORS / PERF_MULTI_BLOCKS;
    uint32_t total_bytes = PERF_TEST_SECTORS * PERF_SECTOR_SIZE;
    uint8_t attempt;

    RCC_HB1PeriphClockCmd(RCC_HB1Periph_PWR, ENABLE);
    PWR_VIO18ModeCfg(PWR_VIO18CFGMODE_SW);
    for(attempt = 0; attempt < 3; attempt++)
    {
        /* Power cycle the SD card to clear a stale UHS-I 1.8V state. */
        PWR_VIO18LevelCfg(PWR_VIO18Level_MODE4);
        Delay_Ms(1000);
        PWR_VIO18LevelCfg(PWR_VIO18Level_MODE3);
        Delay_Ms(300);

        while(SD_Init())
        {
            printf("SD Card Error!\r\n");
            Delay_Ms(1000);
        }
        if(SD_BusMode == SD_BUS_MODE_SDR104)
        {
            break;
        }
        printf("SDR104 not ready, retry %d\r\n", (int)(attempt + 1));
    }
    show_sdcard_info();
    printf("SD Card initial OK!\r\n");
    perf_timer_init();

    for(i = 0; i < PERF_BUF_SIZE; i++)
    {
        buf[i] = (u8)(i + 80);
    }
    memset(Readbuf, 0, PERF_BUF_SIZE);
    printf("SDR104 speed test: %d KB from sector %d\r\n",
           (int)(total_bytes / 1024u), (int)PERF_START_SECTOR);

    /* Single-block write baseline: one CMD24 per sector. */
    cycles = perf_get_cycle();
    for(i = 0; i < PERF_TEST_SECTORS; i++)
    {
        if(SD_WriteDisk(buf, PERF_START_SECTOR + i, 1) != SD_OK)
        {
            wr_err++;
        }
    }
    perf_show_rate("1-block  write", total_bytes, perf_get_cycle() - cycles);

    /* Single-block read baseline: one CMD17 per sector. */
    cycles = perf_get_cycle();
    for(i = 0; i < PERF_TEST_SECTORS; i++)
    {
        if(SD_ReadDisk(Readbuf, PERF_START_SECTOR + i, 1) != SD_OK)
        {
            rd_err++;
        }
    }
    perf_show_rate("1-block  read ", total_bytes, perf_get_cycle() - cycles);

    /* Multi-block write: one CMD25 with DMA for 384 sectors (192KB). */
    cycles = perf_get_cycle();
    for(i = 0; i < xfers; i++)
    {
        sector = PERF_START_SECTOR + i * PERF_MULTI_BLOCKS;
        if(SD_WriteMultiBlocks(buf, (long long)sector * PERF_SECTOR_SIZE,
                               PERF_SECTOR_SIZE, PERF_MULTI_BLOCKS) != SD_OK)
        {
            wr_err++;
        }
    }
    perf_show_rate("multi-blk write", total_bytes, perf_get_cycle() - cycles);

    /* Multi-block read: one CMD18 with DMA for 384 sectors (192KB). */
    cycles = perf_get_cycle();
    for(i = 0; i < xfers; i++)
    {
        sector = PERF_START_SECTOR + i * PERF_MULTI_BLOCKS;
        if(SD_ReadMultiBlocks(Readbuf, (long long)sector * PERF_SECTOR_SIZE,
                              PERF_SECTOR_SIZE, PERF_MULTI_BLOCKS) != SD_OK)
        {
            rd_err++;
        }
    }
    perf_show_rate("multi-blk read ", total_bytes, perf_get_cycle() - cycles);

    /* Read back and verify the data written by multi-block write. */
    for(i = 0; i < xfers; i++)
    {
        sector = PERF_START_SECTOR + i * PERF_MULTI_BLOCKS;
        if(SD_ReadMultiBlocks(Readbuf, (long long)sector * PERF_SECTOR_SIZE,
                              PERF_SECTOR_SIZE, PERF_MULTI_BLOCKS) != SD_OK)
        {
            rd_err++;
        }
        else if(memcmp(buf, Readbuf, PERF_BUF_SIZE) != 0)
        {
            verify_err++;
        }
    }

    if((wr_err == 0) && (rd_err == 0) && (verify_err == 0))
    {
        printf("speed test PASS\r\n");
    }
    else
    {
        printf("speed test FAIL: wr_err=%d rd_err=%d verify_err=%d\r\n",
               (int)wr_err, (int)rd_err, (int)verify_err);
    }

    while(1)
        ;
}
