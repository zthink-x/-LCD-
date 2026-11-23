/* 本模组的五向电阻键。HAL 和 ADC DMA 缓冲均封装在实现文件中。 */
#ifndef LCD_KEY_H
#define LCD_KEY_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    LCD_KEY_NONE, LCD_KEY_UP, LCD_KEY_DOWN, LCD_KEY_LEFT, LCD_KEY_RIGHT, LCD_KEY_CENTER
} LcdKey;

typedef struct {
    uint16_t raw;     /* 本次扫描读到的 16 位 ADC 码。 */
    LcdKey held;      /* 消抖后的当前键，松开为 NONE。 */
    LcdKey pressed;   /* 仅在新的稳定按下沿有效，长按期间为 NONE。 */
} LcdKeySample;

/* ADC1 和 DMA1 由 CubeMX 配置后调用，校准并启动连续采集。失败返回 false。 */
bool LcdKey_Init(void);
/* 主循环每 20 ms 扫描一次，连续两次相同译码才更新状态。
 * 未启动或 ADC 报错时返回空样本，并丢弃上一次的消抖历史。 */
LcdKeySample LcdKey_Scan(void);

#endif
