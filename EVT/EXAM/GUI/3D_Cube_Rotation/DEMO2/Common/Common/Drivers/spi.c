/*********************************************************************
 * File Name          : spi.c
 * Author             : WCH
 * Version            : V1.0.0
 * Date               : 2026/12/29
 * Description        : file for spi.
 *********************************************************************************
* Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for 
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/
#include "spi.h"



/*********************************************************************
 * @fn      SPI2_Init
 * 
 * @brief   Initialize SPI2
 * 
 * @return  none
 */
void SPI2_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    SPI_InitTypeDef  SPI_InitStructure  = {0};

    RCC_HB1PeriphClockCmd(RCC_HB1Periph_SPI2, ENABLE);
    RCC_HB2PeriphClockCmd(RCC_HB2Periph_GPIOB | RCC_HB2Periph_AFIO, ENABLE);

    GPIO_PinAFConfig(GPIOB, GPIO_PinSource13, GPIO_AF5);
    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_13;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_Very_High;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    GPIO_PinAFConfig(GPIOB, GPIO_PinSource15, GPIO_AF5);
    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_15;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_Very_High;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    SPI_InitStructure.SPI_Direction         = SPI_Direction_1Line_Tx;
    SPI_InitStructure.SPI_Mode              = SPI_Mode_Master;
    SPI_InitStructure.SPI_DataSize          = SPI_DataSize_8b;
    SPI_InitStructure.SPI_CPOL              = SPI_CPOL_Low;
    SPI_InitStructure.SPI_CPHA              = SPI_CPHA_1Edge;
    SPI_InitStructure.SPI_NSS               = SPI_NSS_Soft;
    SPI_InitStructure.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_Mode0;
    SPI_InitStructure.SPI_FirstBit          = SPI_FirstBit_MSB;
    SPI_InitStructure.SPI_CRCPolynomial     = 7;
    SPI_Init(SPI2, &SPI_InitStructure);

    SPI_Cmd(SPI2, ENABLE);
}

/*********************************************************************
 * @fn      SPI2_DMA_Init
 * 
 * @brief   Initialize DMA for SPI2
 * 
 * @return  none
 */
void SPI2_DMA_Init()
{
    DMA_InitTypeDef DMA_InitStructure = {0};

    RCC_HBPeriphClockCmd(RCC_HBPeriph_DMA1, ENABLE);
    DMA_MuxChannelConfig(SPI2_DMA_MUX_CH, SPI2_DMA_REQ_TX);

    DMA_DeInit(SPI2_DMA_TX_CH);

    DMA_InitStructure.DMA_PeripheralBaseAddr = (uint32_t)&SPI2->DATAR;
    DMA_InitStructure.DMA_Memory0BaseAddr    = (uint32_t)NULL;
    DMA_InitStructure.DMA_DIR                = DMA_DIR_PeripheralDST;
    DMA_InitStructure.DMA_BufferSize         = 0;
    DMA_InitStructure.DMA_PeripheralInc      = DMA_PeripheralInc_Disable;
    DMA_InitStructure.DMA_MemoryInc          = DMA_MemoryInc_Enable;
    DMA_InitStructure.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;
    DMA_InitStructure.DMA_MemoryDataSize     = DMA_MemoryDataSize_Byte;
    DMA_InitStructure.DMA_Mode               = DMA_Mode_Normal;
    DMA_InitStructure.DMA_Priority           = DMA_Priority_High;
    DMA_InitStructure.DMA_M2M                = DMA_M2M_Disable;
    DMA_Init(SPI2_DMA_TX_CH, &DMA_InitStructure);

    SPI_I2S_DMACmd(SPI2, SPI_I2S_DMAReq_Tx, ENABLE);
}

/*********************************************************************
 * @fn      SPI2_Write
 * 
 * @brief   send one byte
 * 
 * @param   data -  the data to send
 * 
 * @return  none
 */
void SPI2_Write(uint8_t data)
{
    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_TXE) == RESET)
        ;
    SPI_I2S_SendData(SPI2, data);

    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_BSY) == SET)
        ;
}

/*********************************************************************
 * @fn      SPI2_Write_DMA
 * 
 * @brief   send a lot of data 
 * 
 * @param   data -  the data to be send 
 *          len -  the length of data
 * 
 * @return  none
 */
void SPI2_Write_DMA(uint8_t* data, uint16_t len)
{
    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_BSY) == SET)
        ;

    DMA_Cmd(SPI2_DMA_TX_CH, DISABLE);
    DMA_ClearFlag(DMA1, SPI2_DMA_TC_FLAG);
    SPI2_DMA_TX_CH->MADDR = (uint32_t)data;
    SPI2_DMA_TX_CH->CNTR  = len;
    SPI2_DMA_TX_CH->CFGR  = 0x2090;

    DMA_Cmd(SPI2_DMA_TX_CH, ENABLE);
}

/*********************************************************************
 * @fn      SPI2_SetDataSize
 *
 * @brief   切换 SPI2 帧长度（8 位/16 位）
 *
 * @param   dataSize - SPI_DataSize_8b 或 SPI_DataSize_16b
 *
 * @return  none
 */
void SPI2_SetDataSize(uint16_t dataSize)
{
    uint16_t ctlr1;

    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_BSY) == SET)
        ;

    /* DFF 位只能在 SPI 关闭时修改 */
    SPI_Cmd(SPI2, DISABLE);
    ctlr1 = SPI2->CTLR1;
    ctlr1 &= (uint16_t)(~SPI_DataSize_16b);
    ctlr1 |= dataSize;
    SPI2->CTLR1 = ctlr1;
    SPI_Cmd(SPI2, ENABLE);
}

/*********************************************************************
 * @fn      SPI2_Write_DMA16
 *
 * @brief   SPI2 16-bit frame DMA transmit (one half-word per pixel)
 *
 * @param   data  - Half-word buffer storing RGB565 colors directly; no byte swap needed
 *          count - Number of half-words
 *
 * @return  none
 */
void SPI2_Write_DMA16(uint16_t *data, uint16_t count)
{
    while (SPI_I2S_GetFlagStatus(SPI2, SPI_I2S_FLAG_BSY) == SET)
        ;

    DMA_Cmd(SPI2_DMA_TX_CH, DISABLE);
    DMA_ClearFlag(DMA1, SPI2_DMA_TC_FLAG);

    SPI2_DMA_TX_CH->MADDR = (uint32_t)data;
    SPI2_DMA_TX_CH->CNTR  = count;
    /* 0x2090: memory-to-peripheral, address increment, high priority
       0x0100/0x0400: Both peripheral and memory data widths are set to half-word */
    SPI2_DMA_TX_CH->CFGR = 0x2590;

    DMA_Cmd(SPI2_DMA_TX_CH, ENABLE);
}
