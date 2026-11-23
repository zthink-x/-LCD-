/* 演示页面与五向键导航，仅在主循环使用。 */
#ifndef APP_MENU_H
#define APP_MENU_H

#include "lcd_key.h"
#include <stdbool.h>

/* 启动渲染层，由其绘制并提交菜单主页作为首帧。 */
bool Menu_Init(void);
/* 消费本次扫描的稳定按下沿，并给按键监视页保留原始值和稳定键。 */
void Menu_HandleKey(LcdKeySample sample);
/* 每 50 ms 调用，帧忙时保留菜单状态到下一节拍。 */
void Menu_Refresh(void);

#endif
