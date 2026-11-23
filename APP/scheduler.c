/* TIM6 驱动控制环，TIM7 分频调度扫键、菜单刷新，并检查传输超时。 */
#include "scheduler.h"
#include "tim.h"

#if APP_LCD_ENABLE
#include "lcd_key.h"
#include "lcd_transmit.h"
#include "menu.h"

/* TIM7 中断置位，主循环清零。同一标志上积压的请求合并执行一次。 */
static volatile uint8_t scan_flag = 0;
static volatile uint8_t frame_flag = 0;
#endif

/* 调试器可观察控制环调用次数，仅由 TIM6 中断写入。 */
static volatile uint32_t control_ticks = 0;

/* 500 Hz 控制环占位。由 TIM6 中断直接调用，后续控制逻辑放在这里。 */
static void ControlLoop_Step(void)
{
    ++control_ticks;
}

bool Scheduler_Init(void)
{
#if APP_LCD_ENABLE
    if (!Menu_Init() || !LcdKey_Init()) {
        return false;
    }

    /* 丢弃外设初始化期间的更新标志，从正常的定时周期开始调度。 */
    __HAL_TIM_CLEAR_FLAG(&htim7, TIM_FLAG_UPDATE);
    if (HAL_TIM_Base_Start_IT(&htim7) != HAL_OK) {
        return false;
    }
#endif
    __HAL_TIM_CLEAR_FLAG(&htim6, TIM_FLAG_UPDATE);
    if (HAL_TIM_Base_Start_IT(&htim6) != HAL_OK) {
#if APP_LCD_ENABLE
        (void)HAL_TIM_Base_Stop_IT(&htim7);
#endif
        return false;
    }
    return true;
}

void Scheduler_RunOnce(void)
{
#if APP_LCD_ENABLE
    /* 先清标志再执行任务，任务执行期间到来的请求留给下一轮。 */
    if (scan_flag) {
        scan_flag = 0;
        Menu_HandleKey(LcdKey_Scan());
    }

    if (frame_flag) {
        frame_flag = 0;
        Menu_Refresh();
    }
#endif
}

/* TIM6 每 2 ms 执行控制环。TIM7 每 10 ms 检查活动传输的截止时间并分频。 */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6) {
        ControlLoop_Step();
        return;
    }

#if APP_LCD_ENABLE
    static uint8_t scan_divider, frame_divider;
    if (htim->Instance != TIM7) {
        return;
    }

    LcdTransmit_CheckTimeout();
    if (++scan_divider == 2) {
        scan_divider = 0;
        scan_flag = 1;
    }

    if (++frame_divider == 5) {
        frame_divider = 0;
        frame_flag = 1;
    }
#endif
}
