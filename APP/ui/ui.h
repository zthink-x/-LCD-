#ifndef UI_H
#define UI_H

#include "main.h"
#include "lcd.h"
#include "lcd_key.h"
#include "lcd_config.h"

typedef enum {
    MODE_MENU,
    MODE_MODE1,
    MODE_MODE2,
    MODE_MODE3
}UiMode;

void ui_init(void);
void ui_updata(LcdKey keynum);
void menu_render(LcdKey keynum);
void mode1_render(LcdKey keynum);
void mode2_render(LcdKey keynum);
void mode3_render(LcdKey keynum);

#endif