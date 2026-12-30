/********************************** (C) COPYRIGHT *******************************
 * File Name          : main.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : LCD and touch board demo: touch controlled 3D cube.
 *********************************************************************************
 * Copyright (c) 2025 Nanjing Qinheng Microelectronics Co., Ltd.
 * Attention: This software (modified or not) and binary are used for
 * microcontroller manufactured by Nanjing Qinheng Microelectronics.
 *******************************************************************************/
/*
 *@Note
  LCD: ST7789 240x320 ( 320x240), RGB565
 *   PB0  - BLK 
 *   PB10 - DC
 *   PB11 - RST
 *   PB12 - CS
 *   PB13 - SCK (SPI2_SCK, AF5)
 *   PB15 - SDA (SPI2_MOSI, AF5)
 *   touch (CST8xxx, soft I2C):
 *   PB5  - RST
 *   PB6  - SCL
 *   PB7  - SDA
 */
#include "debug.h"
#include "hardware.h"

/*********************************************************************
 * @fn      main
 *
 * @brief   Main program.
 *
 * @return  none
 */
int main(void)
{
	SystemAndCoreClockUpdate();
	Delay_Init();
#if CUBE_DEBUG_PIPELINE
    USART_Printf_Init(2000000);
	printf("V5F SystemCoreClk:%d\r\n", SystemCoreClock);
#endif
	Delay_Ms(500);

#if (Run_Core == Run_Core_V3FandV5F)
	HSEM_FastTake(HSEM_ID0);
	HSEM_ReleaseOneSem(HSEM_ID0, 0);
    Hardware();
#elif (Run_Core == Run_Core_V3F)

#elif (Run_Core == Run_Core_V5F)
	Hardware();
#endif

	while(1)
	{
		printf("V5F running...\r\n");
		Delay_Ms(1000);
	}
}
