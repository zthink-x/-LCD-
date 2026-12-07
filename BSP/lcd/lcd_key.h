/* 本模组的五向电阻键。HAL 和 ADC DMA 缓冲均封装在实现文件中。 */
#ifndef LCD_KEY_H
#define LCD_KEY_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    LCD_KEY_NONE,
    LCD_KEY_UP, 
    LCD_KEY_DOWN, 
    LCD_KEY_LEFT, 
    LCD_KEY_RIGHT, 
    LCD_KEY_CENTER
} LcdKey;

extern volatile uint16_t adc_raw[16];
bool LcdKey_init(void);
void LcdKey_Scan(void);
LcdKey LcdKey_ReadKey(void);

#endif
