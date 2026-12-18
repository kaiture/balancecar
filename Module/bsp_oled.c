/*
 * 文件名：bsp_oled.c
 * 描述  ：0.96 寸 SSD1306 OLED 驱动（软件 I2C 模拟，PB8/PB9，128×64）
 * 备注  ：基于 STM32F103 HAL 库
 */
#include "bsp_oled.h"
#include "bsp_oledfont.h"
#include <string.h>

/* ======================== 私有宏 ======================== */
#define OLED_SCL_H()        (OLED_SCL_GPIO_PORT->BSRR = OLED_SCL_GPIO_PIN)
#define OLED_SCL_L()        (OLED_SCL_GPIO_PORT->BSRR = (uint32_t)OLED_SCL_GPIO_PIN << 16)
#define OLED_SDA_H()        (OLED_SDA_GPIO_PORT->BSRR = OLED_SDA_GPIO_PIN)
#define OLED_SDA_L()        (OLED_SDA_GPIO_PORT->BSRR = (uint32_t)OLED_SDA_GPIO_PIN << 16)

/* ======================== 私有变量 ======================== */
static uint8_t s_DwtReady = 0;          /* DWT 周期计数器是否可用 */

/* ======================== 私有函数：微秒延时 ======================== */
/*
 * 函数名：OLED_DelayInit
 * 描述  ：使能 DWT 周期计数器，用于精确微秒延时
 * 输入  ：无
 * 输出  ：无
 */
static void OLED_DelayInit(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;     /* 打开内核调试跟踪 */
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;                /* 启动周期计数 */
    {
        uint32_t start = DWT->CYCCNT;
        __NOP();
        __NOP();
        s_DwtReady = (DWT->CYCCNT != start);
    }
}

/*
 * 函数名：OLED_DelayUs
 * 描述  ：微秒级延时，DWT 不可用时退化为空循环
 * 输入  ：us-延时微秒数
 * 输出  ：无
 */
static void OLED_DelayUs(uint32_t us)
{
    uint32_t start;
    uint32_t ticks;

    if (s_DwtReady == 0)
    {
        volatile uint32_t i = us * 8;
        while (i--)
        {
        }
        return;
    }

    start = DWT->CYCCNT;
    ticks = us * (SystemCoreClock / 1000000U);
    while ((DWT->CYCCNT - start) < ticks)
    {
    }
}

/* ======================== 私有函数：软件 I2C ======================== */
/*
 * 函数名：OLED_I2C_Start
 * 描述  ：产生 I2C 起始信号
 * 输入  ：无
 * 输出  ：无
 */
static void OLED_I2C_Start(void)
{
    OLED_SDA_H();
    OLED_SCL_H();
    OLED_DelayUs(4);
    OLED_SDA_L();
    OLED_DelayUs(4);
    OLED_SCL_L();
    OLED_DelayUs(4);
}

/*
 * 函数名：OLED_I2C_Stop
 * 描述  ：产生 I2C 停止信号
 * 输入  ：无
 * 输出  ：无
 */
static void OLED_I2C_Stop(void)
{
    OLED_SDA_L();
    OLED_DelayUs(4);
    OLED_SCL_H();
    OLED_DelayUs(4);
    OLED_SDA_H();
    OLED_DelayUs(4);
}

/*
 * 函数名：OLED_I2C_SendByte
 * 描述  ：发送 1 字节并读取从机应答（OLED 只写，不处理应答结果）
 * 输入  ：byte-待发送数据
 * 输出  ：无
 */
static void OLED_I2C_SendByte(uint8_t byte)
{
    uint8_t i;

    for (i = 0; i < 8; i++)
    {
        if ((byte & 0x80) != 0)
        {
            OLED_SDA_H();
        }
        else
        {
            OLED_SDA_L();
        }
        byte <<= 1;

        OLED_DelayUs(2);
        OLED_SCL_H();
        OLED_DelayUs(4);
        OLED_SCL_L();
        OLED_DelayUs(2);
    }

    /* 第 9 个时钟：释放 SDA，读取从机应答 */
    OLED_SDA_H();
    OLED_DelayUs(2);
    OLED_SCL_H();
    OLED_DelayUs(4);
    OLED_SCL_L();
    OLED_DelayUs(2);
}

/* ======================== 私有函数：SSD1306 读写 ======================== */
/*
 * 函数名：OLED_WriteCmd
 * 描述  ：写 1 条命令（控制字节 0x00）
 * 输入  ：cmd-命令字节
 * 输出  ：无
 */
static void OLED_WriteCmd(uint8_t cmd)
{
    OLED_I2C_Start();
    OLED_I2C_SendByte(OLED_I2C_ADDR);
    OLED_I2C_SendByte(0x00);            /* 后续为命令 */
    OLED_I2C_SendByte(cmd);
    OLED_I2C_Stop();
}

/*
 * 函数名：OLED_WriteDataBuf
 * 描述  ：连续写多个显示数据（控制字节 0x40），减少 I2C 起停开销
 * 输入  ：buf-数据缓存, len-字节数
 * 输出  ：无
 */
static void OLED_WriteDataBuf(const uint8_t *buf, uint8_t len)
{
    uint8_t i;

    OLED_I2C_Start();
    OLED_I2C_SendByte(OLED_I2C_ADDR);
    OLED_I2C_SendByte(0x40);            /* 后续为显示数据 */
    for (i = 0; i < len; i++)
    {
        OLED_I2C_SendByte(buf[i]);
    }
    OLED_I2C_Stop();
}

/*
 * 函数名：OLED_SetCursor
 * 描述  ：设置页地址与列地址（页寻址模式）
 * 输入  ：Page-页（0~7）, X-列（0~127）
 * 输出  ：无
 */
static void OLED_SetCursor(uint8_t Page, uint8_t X)
{
    /* Co=0 and D/C#=0 allow all three cursor commands in one transfer. */
    OLED_I2C_Start();
    OLED_I2C_SendByte(OLED_I2C_ADDR);
    OLED_I2C_SendByte(0x00);
    OLED_I2C_SendByte((uint8_t)(0xB0 | (Page & 0x07)));
    OLED_I2C_SendByte((uint8_t)(0x10 | (X >> 4)));
    OLED_I2C_SendByte((uint8_t)(X & 0x0F));
    OLED_I2C_Stop();
}

/* 每页有 128 个字节，每个字节代表屏幕上一列连续的 8 个像素。 */
void OLED_WritePage(uint8_t page, const uint8_t *pixels)
{
    if (page < OLED_PAGES)
    {
        OLED_SetCursor(page, 0);
        OLED_WriteDataBuf(pixels, OLED_WIDTH);
    }
}


/* ======================== 私有函数：数值显示辅助 ======================== */
/*
 * 函数名：OLED_Pow
 * 描述  ：计算 X 的 Y 次方
 * 输入  ：X-底数, Y-指数
 * 输出  ：X^Y
 */
static uint32_t OLED_Pow(uint32_t X, uint32_t Y)
{
    uint32_t Result = 1;

    while (Y--)
    {
        Result *= X;
    }

    return Result;
}

/*
 * 函数名：OLED_FindCHIndex
 * 描述  ：在 hz_index 中查找汉字，兼容 UTF-8（3 字节）与 GBK（2 字节）编码
 * 输入  ：chs-汉字字符串
 * 输出  ：字库索引, -1-未找到
 */
static int16_t OLED_FindCHIndex(const uint8_t *chs)
{
    uint16_t i = 0;
    uint16_t n = 0;
    uint8_t lenFont;
    uint8_t lenInput;

    if (chs == 0 || chs[0] == 0)
    {
        return -1;
    }

    /* 输入字符的编码长度 */
    if ((chs[0] & 0x80) == 0)
    {
        lenInput = 1;
    }
    else if ((chs[0] & 0xE0) == 0xE0)
    {
        lenInput = 3;
    }
    else
    {
        lenInput = 2;
    }

    while (hz_index[i] != 0)
    {
        /* 字库字符的编码长度 */
        if ((hz_index[i] & 0x80) == 0)
        {
            lenFont = 1;
        }
        else if ((hz_index[i] & 0xE0) == 0xE0)
        {
            lenFont = 3;
        }
        else
        {
            lenFont = 2;
        }

        if ((lenFont == lenInput) && (memcmp(&hz_index[i], chs, lenInput) == 0))
        {
            return (int16_t)n;
        }

        i += lenFont;
        n++;
    }

    return -1;
}

/* ======================== 对外函数 ======================== */
/*
 * 函数名：OLED_Init
 * 描述  ：初始化软件 I2C 引脚并发送 SSD1306 初始化序列，清屏后开显示
 * 输入  ：无
 * 输出  ：无
 */
void OLED_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    /* 1. PB8/PB9 配置为开漏输出（OLED 模块自带 4.7k 上拉） */
    OLED_SCL_CLK_ENABLE();
    OLED_SDA_CLK_ENABLE();

    GPIO_InitStruct.Pin = OLED_SCL_GPIO_PIN | OLED_SDA_GPIO_PIN;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(OLED_SCL_GPIO_PORT, &GPIO_InitStruct);

    /* 2. 总线空闲电平 */
    OLED_SCL_H();
    OLED_SDA_H();

    /* 3. 初始化微秒延时，等待 OLED 上电稳定 */
    OLED_DelayInit();
    HAL_Delay(100);

    /* 4. SSD1306 初始化序列（128×64，内部电荷泵） */
    OLED_WriteCmd(0xAE);                /* 关闭显示 */
    OLED_WriteCmd(0xD5);                /* 时钟分频 */
    OLED_WriteCmd(0x80);
    OLED_WriteCmd(0xA8);                /* 复用率 1/64 */
    OLED_WriteCmd(0x3F);
    OLED_WriteCmd(0xD3);                /* 显示偏移 */
    OLED_WriteCmd(0x00);
    OLED_WriteCmd(0x40);                /* 显示起始行 */
    OLED_WriteCmd(0x8D);                /* 电荷泵 */
    OLED_WriteCmd(0x14);                /* 开启 */
    OLED_WriteCmd(0x20);                /* 页寻址模式 */
    OLED_WriteCmd(0x02);
    OLED_WriteCmd(0xA1);                /* 左右方向：列重映射 */
    OLED_WriteCmd(0xC8);                /* 上下方向：COM 反扫 */
    OLED_WriteCmd(0xDA);                /* COM 引脚配置 */
    OLED_WriteCmd(0x12);
    OLED_WriteCmd(0x81);                /* 对比度 */
    OLED_WriteCmd(0xCF);
    OLED_WriteCmd(0xD9);                /* 预充电周期 */
    OLED_WriteCmd(0xF1);
    OLED_WriteCmd(0xDB);                /* VCOMH */
    OLED_WriteCmd(0x30);
    OLED_WriteCmd(0xA4);                /* 显示跟随 RAM */
    OLED_WriteCmd(0xA6);                /* 正常显示（非反色） */

    /* 5. 清屏并开显示 */
    OLED_Clear();
    OLED_WriteCmd(0xAF);
}

/*
 * 函数名：OLED_Clear
 * 描述  ：全屏清空（1024 字节写 0）
 * 输入  ：无
 * 输出  ：无
 */
void OLED_Clear(void)
{
    uint8_t Page;
    uint8_t Zero[OLED_WIDTH] = {0};

    for (Page = 0; Page < OLED_PAGES; Page++)
    {
        OLED_SetCursor(Page, 0);
        OLED_WriteDataBuf(Zero, OLED_WIDTH);
    }
}

/*
 * 函数名：OLED_ShowChar
 * 描述  ：在指定位置显示一个 8×16 的 ASCII 字符
 * 输入  ：Line-行（1~4）, Column-列（1~16）, Char-字符（0x20~0x7E）
 * 输出  ：无
 */
void OLED_ShowCharHalf(uint8_t Line, uint8_t Column, char Char, uint8_t Half)
{
    uint16_t index;

    if (Line < 1 || Line > OLED_LINE_MAX || Column < 1 || Column > OLED_COLUMN_MAX ||
        Char < ' ' || Char > '~' || Half > 1)
    {
        return;
    }

    index = (uint16_t)((Char - ' ') * 16 + Half * 8);
    OLED_SetCursor((uint8_t)((Line - 1) * 2 + Half), (uint8_t)((Column - 1) * 8));
    OLED_WriteDataBuf(&zf[index], 8);
}

void OLED_ShowChar(uint8_t Line, uint8_t Column, char Char)
{
    OLED_ShowCharHalf(Line, Column, Char, 0);
    OLED_ShowCharHalf(Line, Column, Char, 1);
}

/*
 * 函数名：OLED_ShowString
 * 描述  ：在指定位置显示字符串（8×16 字体，超出屏幕部分自动忽略）
 * 输入  ：Line-行（1~4）, Column-起始列（1~16）, String-字符串
 * 输出  ：无
 */
void OLED_ShowString(uint8_t Line, uint8_t Column, const char *String)
{
    uint8_t i;

    if (String == 0)
    {
        return;
    }

    for (i = 0; String[i] != '\0'; i++)
    {
        if ((uint8_t)(Column + i) > OLED_COLUMN_MAX)
        {
            break;
        }
        OLED_ShowChar(Line, (uint8_t)(Column + i), String[i]);
    }
}

/*
 * 函数名：OLED_ShowNum
 * 描述  ：显示无符号十进制数（高位补 0）
 * 输入  ：Line-行, Column-起始列, Number-数值, Length-显示位数
 * 输出  ：无
 */
void OLED_ShowNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
    uint8_t i;

    for (i = 0; i < Length; i++)
    {
        OLED_ShowChar(Line, (uint8_t)(Column + i),
                      (char)(Number / OLED_Pow(10, Length - i - 1) % 10 + '0'));
    }
}

/*
 * 函数名：OLED_ShowSignedNum
 * 描述  ：显示有符号十进制数（首位为符号位）
 * 输入  ：Line-行, Column-起始列, Number-数值, Length-总位数（含符号）
 * 输出  ：无
 */
void OLED_ShowSignedNum(uint8_t Line, uint8_t Column, int32_t Number, uint8_t Length)
{
    uint8_t i;
    uint32_t Number1;

    if (Number >= 0)
    {
        OLED_ShowChar(Line, Column, '+');
        Number1 = (uint32_t)Number;
    }
    else
    {
        OLED_ShowChar(Line, Column, '-');
        Number1 = (uint32_t)(-(int64_t)Number);     /* 避免 -32768 等边界溢出 */
    }

    for (i = 0; i < (uint8_t)(Length - 1); i++)
    {
        OLED_ShowChar(Line, (uint8_t)(Column + i + 1),
                      (char)(Number1 / OLED_Pow(10, Length - i - 2) % 10 + '0'));
    }
}

/*
 * 函数名：OLED_ShowFloat
 * 描述  ：显示浮点数（符号 + 整数位 + 小数点 + 小数位），避免依赖 printf 的 %f
 * 输入  ：Line-行, Column-起始列, Number-数值,
 *         IntLength-整数部分位数（含符号）, DecLength-小数位数
 * 输出  ：无
 */
void OLED_ShowFloat(uint8_t Line, uint8_t Column, float Number, uint8_t IntLength, uint8_t DecLength)
{
    uint8_t i;
    uint8_t Negative;
    uint32_t Scale;
    uint32_t Value;

    if (IntLength < 1)
    {
        return;
    }

    Negative = (Number < 0.0f) ? 1 : 0;
    Scale = OLED_Pow(10, DecLength);
    Value = (uint32_t)((Negative ? -Number : Number) * (float)Scale + 0.5f);

    /* 符号位 */
    OLED_ShowChar(Line, Column, (Negative != 0) ? '-' : '+');

    /* 整数部分 */
    for (i = 0; i < (uint8_t)(IntLength - 1); i++)
    {
        OLED_ShowChar(Line, (uint8_t)(Column + 1 + i),
                      (char)(Value / (Scale * OLED_Pow(10, IntLength - 2 - i)) % 10 + '0'));
    }

    /* 小数部分 */
    if (DecLength > 0)
    {
        OLED_ShowChar(Line, (uint8_t)(Column + IntLength), '.');
        for (i = 0; i < DecLength; i++)
        {
            OLED_ShowChar(Line, (uint8_t)(Column + IntLength + 1 + i),
                          (char)(Value / OLED_Pow(10, DecLength - 1 - i) % 10 + '0'));
        }
    }
}

/*
 * 函数名：OLED_ShowHexNum
 * 描述  ：显示十六进制数（高位补 0）
 * 输入  ：Line-行, Column-起始列, Number-数值, Length-显示位数
 * 输出  ：无
 */
void OLED_ShowHexNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
    uint8_t i;
    uint8_t SingleNumber;

    for (i = 0; i < Length; i++)
    {
        SingleNumber = (uint8_t)(Number / OLED_Pow(16, Length - i - 1) % 16);
        if (SingleNumber < 10)
        {
            OLED_ShowChar(Line, (uint8_t)(Column + i), (char)(SingleNumber + '0'));
        }
        else
        {
            OLED_ShowChar(Line, (uint8_t)(Column + i), (char)(SingleNumber - 10 + 'A'));
        }
    }
}

/*
 * 函数名：OLED_ShowBinNum
 * 描述  ：显示二进制数（高位补 0）
 * 输入  ：Line-行, Column-起始列, Number-数值, Length-显示位数
 * 输出  ：无
 */
void OLED_ShowBinNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
    uint8_t i;

    for (i = 0; i < Length; i++)
    {
        OLED_ShowChar(Line, (uint8_t)(Column + i),
                      (char)(Number / OLED_Pow(2, Length - i - 1) % 2 + '0'));
    }
}

/*
 * 函数名：OLED_ShowCH
 * 描述  ：显示一个 16×16 汉字（从 bsp_oledfont.h 的 hz_index 中查找）
 * 输入  ：Line-行（1~4）, Column-起始列（1~8）, chs-汉字字符串
 * 输出  ：1-显示成功, 0-字库中没有该字
 */
uint8_t OLED_ShowCH(uint8_t Line, uint8_t Column, const char *chs)
{
    int16_t Index;

    if (Line < 1 || Line > OLED_LINE_MAX || Column < 1 || Column > 8)
    {
        return 0;
    }

    Index = OLED_FindCHIndex((const uint8_t *)chs);
    if (Index < 0)
    {
        return 0;       /* 字库中没有该字，跳过显示 */
    }

    /* 每个汉字 32 字节：前 16 字节上半页，后 16 字节下半页 */
    OLED_SetCursor((uint8_t)((Line - 1) * 2), (uint8_t)((Column - 1) * 16));
    OLED_WriteDataBuf(&hz[(uint16_t)Index * 32], 16);

    OLED_SetCursor((uint8_t)((Line - 1) * 2 + 1), (uint8_t)((Column - 1) * 16));
    OLED_WriteDataBuf(&hz[(uint16_t)Index * 32 + 16], 16);

    return 1;
}
