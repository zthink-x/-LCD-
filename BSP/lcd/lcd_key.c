/* ADC1/PA5 五向键。DMA 连续覆盖最新样本，50 Hz 扫描负责译码和消抖。 */
#include "lcd_key.h"
#include "adc.h"

/* DMA 只写首个半字。整个缓存行独占，失效操作不会丢弃相邻变量。 */
volatile uint16_t adc_raw[16] __attribute__((section(".dma_buffer"), aligned(32)));
LcdKey key_last = LCD_KEY_NONE;
LcdKey key_perss = LCD_KEY_NONE;
LcdKey key_hold = LCD_KEY_NONE;

/**
 * 先校准再启动连续采集，失败返回 false。
 */
bool LcdKey_init(void)
{
    //ADC校准然后启动DMA连续采集
    if (HAL_ADCEx_Calibration_Start(&hadc1, ADC_CALIB_OFFSET, ADC_SINGLE_ENDED) != HAL_OK ||
        HAL_ADC_Start_DMA(&hadc1, (uint32_t *)&adc_raw[0], 1) != HAL_OK) 
    {
        return false;
    }
    // 禁止 DMA 半传输和传输完成中断，避免主循环被频繁打断。
    __HAL_DMA_DISABLE_IT(hadc1.DMA_Handle, DMA_IT_HT | DMA_IT_TC);

    return true;
}

/**
 * 解析ADC值为按键值
 */
static LcdKey GetKey(uint16_t key_raw)
{
    if (key_raw < 500u) return LCD_KEY_CENTER;
    else if (key_raw > 8000u  && key_raw < 18000u) return LCD_KEY_DOWN;
    else if (key_raw > 21000u && key_raw < 31000u) return LCD_KEY_UP;
    else if (key_raw > 33000u && key_raw < 43000u) return LCD_KEY_LEFT;
    else if (key_raw > 46000u && key_raw < 56000u) return LCD_KEY_RIGHT;
    return LCD_KEY_NONE;
}

/**
 * 扫描按键。返回值包含原始 ADC 样本、当前按住的键和新按下的键。若 ADC 还未启动或 DMA 错误，则报告 NONE。
 */
void LcdKey_Scan(void)
{
    // 仅在 ADC 已启动且无错误时才使用 DMA 缓冲，否则丢弃历史消抖状态。
    if (HAL_ADC_GetError(&hadc1) != HAL_ADC_ERROR_NONE) {
        return;
    }
    // 读取 ADC 样本前先失效缓存，避免 DMA 写入被 CPU 缓存覆盖。
    if (SCB->CCR & SCB_CCR_DC_Msk) 
    {
        SCB_InvalidateDCache_by_Addr((void *)adc_raw, sizeof(adc_raw));
    }

    LcdKey key_current = GetKey(adc_raw[0]);

    if (key_current == key_last && key_current != key_hold)
    {
        key_hold = key_current;
        if(key_hold != LCD_KEY_NONE && key_perss == LCD_KEY_NONE)//当按住值不为空值，并且菜单已将上次按键读取，才推送新键值，避免空值占据导致有效值被忽略
        {
            key_perss = key_hold;
        }
    }
    key_last = key_current;
}

/**
 * 读取上一次扫描到的新按键值，并清空该值。
 */
LcdKey LcdKey_ReadKey()
{
    LcdKey temp = key_perss;
    key_perss = LCD_KEY_NONE;
    return temp;
}
