/* ADC1/PA5 五向键。DMA 连续覆盖最新样本，50 Hz 扫描负责译码和消抖。 */
#include "lcd_key.h"
#include "adc.h"

/* DMA 只写首个半字。整个缓存行独占，失效操作不会丢弃相邻变量。 */
static volatile uint16_t adc_line[16] __attribute__((section(".dma_buffer"), aligned(32)));
static bool started;
static LcdKey previous, held;

/* 保留本板 16 位 ADC 的实测区间和开区间端点。键间空隙视为松开。 */
static LcdKey decode(uint16_t raw)
{
    if (raw < 500u) return LCD_KEY_CENTER;
    if (raw > 8000u  && raw < 18000u) return LCD_KEY_DOWN;
    if (raw > 21000u && raw < 31000u) return LCD_KEY_UP;
    if (raw > 33000u && raw < 43000u) return LCD_KEY_LEFT;
    if (raw > 46000u && raw < 56000u) return LCD_KEY_RIGHT;
    return LCD_KEY_NONE;
}

bool LcdKey_Init(void)
{
    if (started) return true;
    if (HAL_ADCEx_Calibration_Start(&hadc1, ADC_CALIB_OFFSET, ADC_SINGLE_ENDED) != HAL_OK ||
        HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_line, 1) != HAL_OK) {
        return false;
    }
    /* 周期扫描只取最新值，DMA 错误中断仍由 HAL 处理。 */
    __HAL_DMA_DISABLE_IT(hadc1.DMA_Handle, DMA_IT_HT | DMA_IT_TC);
    started = true;
    return true;
}

LcdKeySample LcdKey_Scan(void)
{
    if (!started || HAL_ADC_GetError(&hadc1) != HAL_ADC_ERROR_NONE) {
        held = previous = LCD_KEY_NONE;
        return (LcdKeySample){0};
    }
    if (SCB->CCR & SCB_CCR_DC_Msk) {
        SCB_InvalidateDCache_by_Addr((void *)adc_line, sizeof(adc_line));
    }
    uint16_t raw = adc_line[0];
    LcdKey current = decode(raw);
    LcdKey pressed = LCD_KEY_NONE;
    if (current == previous && current != held) {
        held = current;
        pressed = held;  /* 按下报告新键，松开报告 NONE。 */
    }
    previous = current;
    return (LcdKeySample){.raw = raw, .held = held, .pressed = pressed};
}
