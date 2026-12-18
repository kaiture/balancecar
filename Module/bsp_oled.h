/*
 * 文件名：bsp_oled.h
 * 描述  ：0.96 寸 SSD1306 OLED 驱动头文件（软件 I2C，128×64）
 * 备注  ：基于 STM32F103 HAL 库
 */
#ifndef __BSP_OLED_H
#define __BSP_OLED_H

#include "stm32f1xx_hal.h"

/* ======================== 引脚配置 ======================== */
#define OLED_SCL_GPIO_PORT      GPIOB
#define OLED_SCL_GPIO_PIN       GPIO_PIN_8
#define OLED_SCL_CLK_ENABLE()   __HAL_RCC_GPIOB_CLK_ENABLE()

#define OLED_SDA_GPIO_PORT      GPIOB
#define OLED_SDA_GPIO_PIN       GPIO_PIN_9
#define OLED_SDA_CLK_ENABLE()   __HAL_RCC_GPIOB_CLK_ENABLE()

/* ======================== 屏幕参数 ======================== */
#define OLED_I2C_ADDR           0x78    /* SSD1306 的 7 位地址 0x3C 左移一位 */
#define OLED_WIDTH              128
#define OLED_HEIGHT             64
#define OLED_PAGES              8       /* 64 行 / 每页 8 行 */
#define OLED_LINE_MAX           4       /* 8×16 字体共 4 行 */
#define OLED_COLUMN_MAX         16      /* 8×16 字体共 16 列 */

/* ======================== 函数声明 ======================== */
/*
 * 函数名：OLED_Init
 * 描述  ：初始化软件 I2C 引脚并发送 SSD1306 初始化序列，清屏后开显示
 * 输入  ：无
 * 输出  ：无
 */
void OLED_Init(void);

/*
 * 函数名：OLED_Clear
 * 描述  ：全屏清空（1024 字节写 0）
 * 输入  ：无
 * 输出  ：无
 */
void OLED_Clear(void);
void OLED_WritePage(uint8_t page, const uint8_t *pixels);

/*
 * 函数名：OLED_ShowChar
 * 描述  ：在指定位置显示一个 8×16 的 ASCII 字符
 * 输入  ：Line-行（1~4）, Column-列（1~16）, Char-字符（0x20~0x7E）
 * 输出  ：无
 */
void OLED_ShowChar(uint8_t Line, uint8_t Column, char Char);
/* Half = 0 for the upper page, 1 for the lower page. */
void OLED_ShowCharHalf(uint8_t Line, uint8_t Column, char Char, uint8_t Half);

/*
 * 函数名：OLED_ShowString
 * 描述  ：在指定位置显示字符串（8×16 字体，超出屏幕部分自动忽略）
 * 输入  ：Line-行（1~4）, Column-起始列（1~16）, String-字符串
 * 输出  ：无
 */
void OLED_ShowString(uint8_t Line, uint8_t Column, const char *String);

/*
 * 函数名：OLED_ShowNum
 * 描述  ：显示无符号十进制数（高位补 0）
 * 输入  ：Line-行, Column-起始列, Number-数值, Length-显示位数
 * 输出  ：无
 */
void OLED_ShowNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);

/*
 * 函数名：OLED_ShowSignedNum
 * 描述  ：显示有符号十进制数（首位为符号位）
 * 输入  ：Line-行, Column-起始列, Number-数值, Length-总位数（含符号）
 * 输出  ：无
 */
void OLED_ShowSignedNum(uint8_t Line, uint8_t Column, int32_t Number, uint8_t Length);

/*
 * 函数名：OLED_ShowFloat
 * 描述  ：显示浮点数（符号 + 整数位 + 小数点 + 小数位），避免依赖 printf 的 %f
 * 输入  ：Line-行, Column-起始列, Number-数值,
 *         IntLength-整数部分位数（含符号，如 3 表示 "+12"）, DecLength-小数位数
 * 输出  ：无
 */
void OLED_ShowFloat(uint8_t Line, uint8_t Column, float Number, uint8_t IntLength, uint8_t DecLength);

/*
 * 函数名：OLED_ShowHexNum
 * 描述  ：显示十六进制数（高位补 0）
 * 输入  ：Line-行, Column-起始列, Number-数值, Length-显示位数
 * 输出  ：无
 */
void OLED_ShowHexNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);

/*
 * 函数名：OLED_ShowBinNum
 * 描述  ：显示二进制数（高位补 0）
 * 输入  ：Line-行, Column-起始列, Number-数值, Length-显示位数
 * 输出  ：无
 */
void OLED_ShowBinNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);

/*
 * 函数名：OLED_ShowCH
 * 描述  ：显示一个 16×16 汉字（从 bsp_oledfont.h 的 hz_index 中查找）
 * 输入  ：Line-行（1~4）, Column-起始列（1~8）, chs-汉字字符串
 * 输出  ：1-显示成功, 0-字库中没有该字
 */
uint8_t OLED_ShowCH(uint8_t Line, uint8_t Column, const char *chs);

#endif /* __BSP_OLED_H */
