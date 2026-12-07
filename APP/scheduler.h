/* 裸机应用调度入口。由 main 在完成外设配置后调用。 */
#ifndef SCHEDULER_H
#define SCHEDULER_H

#include <stdbool.h>
#include "lcd_key.h"
#include "lcd.h"
#include "ui.h"

/* 启动时调用一次。启用界面时初始化菜单、按键和 TIM7，两种构建都启动 TIM6。失败返回 false。 */
bool Scheduler_Init(void);
/* 初始化成功后由主循环反复调用。处理到期的菜单和按键任务。 */
void Scheduler_Run(void);

#endif
