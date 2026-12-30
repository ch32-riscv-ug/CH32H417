/********************************** (C) COPYRIGHT  *******************************
* File Name          : CST8xxx.c
* Author             : WCH
* Version            : V1.0.0
* Date               : 2026/12/29
* Description        : CST8xxx touch panel driver over software I2C.
*                      Ported from Robot_3D_Demo; pins follow the CH32H417 board
*                      configuration (SCL PB6 / SDA PB7 / RST PB5).
*********************************************************************************
* Copyright (c) 2023 Nanjing Qinheng Microelectronics Co., Ltd.
* Attention: This software (modified or not) and binary are used for
* microcontroller manufactured by Nanjing Qinheng Microelectronics.
*******************************************************************************/

#include "GT9xx.h"
#include "CST8xxx.h"
#include "LCD.h"
#include "config.h"

#define GPIO_PIN_SET   1
#define GPIO_PIN_RESET 0

#define SUCCESS        0
#define ERROR          1

/* Touch INT is not used (polling mode). RST pin is selected in config.h. */
#define Touch_RST_PORT TOUCH_RST_PORT
#define Touch_RST_PIN  TOUCH_RST_PIN

/* The software I2C API takes the address byte, including the R/W bit. */
#define CST8XXX_ADDR (0x15u << 1)

static int cst8xxx_read_regs(uint8_t reg, uint8_t *buf, uint8_t len)
{
    int ok = 0;
    Soft_IIC_Start();
    if (!Soft_IIC_WriteByte(CST8XXX_ADDR) || !Soft_IIC_WriteByte(reg))
        goto stop;
    Soft_IIC_Start();
    if (!Soft_IIC_WriteByte(CST8XXX_ADDR | 1u)) goto stop;
    for (uint8_t i = 0; i < len; ++i)
        buf[i] = Soft_IIC_ReadByte(i + 1 < len);
    ok = 1;
stop:
    Soft_IIC_Stop();
    return ok;
}

static uint8_t cst8xxx_read_reg(uint8_t reg)
{
    uint8_t value = 0xff;
    cst8xxx_read_regs(reg, &value, 1);
    return value;
}

static void cst8xxx_write_reg(uint8_t reg, uint8_t val)
{
    Soft_IIC_Start();
    if (Soft_IIC_WriteByte(CST8XXX_ADDR) && Soft_IIC_WriteByte(reg))
        Soft_IIC_WriteByte(val);
    Soft_IIC_Stop();
}

static void cst8xxx_init(void)
{
    cst8xxx_write_reg(0xFE, 0x01); /* Disable auto sleep. */
    cst8xxx_write_reg(0xFA, 0x20);
    printf("CST8xxx id=0x%02x\r\n", cst8xxx_read_reg(0xA7));
}

/*********************************************************************
 * @fn      cst8xxx_read
 *
 * @brief   Read one touch sample from CST8xxx (single-touch polling mode).
 *
 * @param   t - Output sample in panel raw coordinates (portrait 240x320).
 *
 * @return  1 pressed, 0 no valid single-finger sample
 */
uint8_t cst8xxx_read(cst8xxx_touch_t *t)
{
    uint8_t buf[6];
    *t = (cst8xxx_touch_t){0};
    if (!cst8xxx_read_regs(0x01, buf, sizeof(buf))) return 0;
    t->gesture = buf[0];
    t->fingers = buf[1] & 0x0f;
    if (t->fingers != 1) return 0;
    uint16_t x = ((uint16_t)(buf[2] & 0x0f) << 8) | buf[3];
    uint16_t y = ((uint16_t)(buf[4] & 0x0f) << 8) | buf[5];
    /* The CST8xxx panel is portrait 240x320 while the LCD runs landscape 320x240. */
    const int raw_w = LCD_W > LCD_H ? LCD_H : LCD_W;
    const int raw_h = LCD_W > LCD_H ? LCD_W : LCD_H;
    if(x>raw_w||y>raw_h)return 0;
    t->x=x==raw_w?raw_w-1:x;
    t->y=y==raw_h?raw_h-1:y;
    return 1;
}

static void cst8xxx_hw_reset(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};

    RCC_HB2PeriphClockCmd(TOUCH_RST_RCC, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = Touch_RST_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_High;
    GPIO_Init(Touch_RST_PORT, &GPIO_InitStructure);

    /* RST low for 10 ms, then release and wait for the chip to boot */
    GPIO_SetBits(Touch_RST_PORT, Touch_RST_PIN);
    Delay_Ms(5);
    GPIO_ResetBits(Touch_RST_PORT, Touch_RST_PIN);
    Delay_Ms(10);
    GPIO_SetBits(Touch_RST_PORT, Touch_RST_PIN);
    Delay_Ms(50);
}

/*********************************************************************
 * @fn      CST8XXX_Init
 *
 * @brief   Initialize software I2C, reset CST8xxx, configure it and fill
 *          the fixed panel geometry used by the GUI.
 *
 * @return  none
 */
void CST8XXX_Init(void)
{
    Soft_IIC_GPIO_Config();
    cst8xxx_hw_reset();
    cst8xxx_init();

    /* Provide fixed panel information for CST8xxx (320x240 landscape). */
    touchChipInfo.id[0] = 'C';
    touchChipInfo.id[1] = 'S';
    touchChipInfo.id[2] = 'T';
    touchChipInfo.id[3] = '\0';
    touchChipInfo.id[4] = '\0';
    touchChipInfo.fw_version = 0u;
    touchChipInfo.width = 320u;
    touchChipInfo.height = 240u;
    touchChipInfo.ready = 1u;
}
