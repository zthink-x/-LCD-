#include "ui.h"

float angle = 0.0f;
float angle_last;

static UiMode mode;
static uint8_t MENU_ALL_COUNT = 3;
static uint8_t menu_count = 0;


/**
 * 更新UI界面
 */
void ui_updata(LcdKey keynum)
{
     switch (mode)
     {
        case MODE_MENU:
            if (keynum == UI_KEY_UP)        menu_count = (menu_count + MENU_ALL_COUNT - 1) % MENU_ALL_COUNT;
            else if (keynum == UI_KEY_DOWN) menu_count = (menu_count + 1) % MENU_ALL_COUNT;
            else if (keynum == UI_KEY_CENTER) {
                switch (menu_count) {
                    case 0: mode = MODE_MODE1   break;
                    case 1: mode = MODE_MODE2;  break;
                    case 2: mode = MODE_MODE3;   break;                                  
                }
                break;
            }
            menu_render(keynum);
        break;

        case MODE_MODE1:
            if (keynum == UI_KEY_LEFT){
                mode = MODE_MENU;
                break;
            }
            mode1_render(keynum);
        break;

        case MODE_MODE2:
            if (keynum == UI_KEY_LEFT){
                mode = MODE_MENU;
                break;
            }
            mode2_render(keynum);
        break;

        case MODE_MODE3:
            if (keynum == UI_KEY_LEFT){
                mode = MODE_MENU;
                break;
            }
            mode3_render(keynum);
        break;
        default
        break;
     }
}

/**
 * 菜单渲染
 */
void menu_render(keynum)
{
    
}
/**
 * mode1渲染
 */
void mode1_render(keynum)
{

}
/**
 * mode2渲染
 */
void mode2_render(keynum)
{

}
/**
 * mode3渲染
 */
void mode3_render(keynum)
{

}