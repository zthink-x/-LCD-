#include "ui.h"

float angle = 0.0f;
float angle_last;

static UiMode mode;
static bool clear_pending;//整屏清除失败时，下一帧先完成清屏再画页面
static uint8_t MENU_ALL_COUNT = 3;
static uint8_t menu_count = 0;

/* 屏幕显示变量 */
//配色表
LcdColorRegion color_region[LCD_REGION_COUNT];//配色区数量自定`
const uint8_t lcd_region_count = LCD_REGION_COUNT;

//menu显示字段
LcdShowInt int_num={.x=20, .y=30, .size_y=16, .value= 0, .value_last=0, .len=1, .Fcolor=0xFFFF, .Bcolor=0x0000, .ColorRegion_index=0};
LcdShowStr helloworld={.x=20, .y=60, .size_y=32, .str="Hello World", .len=11, .Fcolor=0xFFE0, .Bcolor=0x0000, .ColorRegion_index=1};

//mode1显示字段
LcdShowStr mode1_str={.x=20, .y=30, .size_y=24, .str="Mode 1", .len=6, .Fcolor=0xFFE0, .Bcolor=0x0000, .ColorRegion_index=2};
//mode2显示字段
LcdShowStr mode2_str={.x=20, .y=30, .size_y=24, .str="Mode 2", .len=6, .Fcolor=0xFFE0, .Bcolor=0x0000, .ColorRegion_index=3};
//mode3显示字段
LcdShowStr mode3_str={.x=20, .y=30, .size_y=16, .str="Mode 3", .len=6, .Fcolor=0xFFE0, .Bcolor=0x0000, .ColorRegion_index=4};



void ui_init(void)
{
    clear_pending = !LCD_Clear();
    mode = MODE_MENU;
    menu_count = 0;
}

/**
 * 更新UI界面
 */
void ui_updata(LcdKey keynum)
{
     if(clear_pending)
     {
         clear_pending = !LCD_Clear();
         if(clear_pending) return;
     }
     switch (mode)
     {
        case MODE_MENU:
            if (keynum == LCD_KEY_UP)        menu_count = (menu_count - 1 + MENU_ALL_COUNT) % MENU_ALL_COUNT;
            else if (keynum == LCD_KEY_DOWN) menu_count = (menu_count + 1) % MENU_ALL_COUNT;
            else if (keynum == LCD_KEY_CENTER) {
                switch (menu_count) {
                    case 0: mode = MODE_MODE1; break;
                    case 1: mode = MODE_MODE2; break;
                    case 2: mode = MODE_MODE3; break;
                }
                clear_pending = !LCD_Clear();
                break;
            }
            menu_render(keynum);
        break;

        case MODE_MODE1:
            if (keynum == LCD_KEY_LEFT){
                mode = MODE_MENU;
                clear_pending = !LCD_Clear();
                break;
            }
            mode1_render(keynum);
        break;

        case MODE_MODE2:
            if (keynum == LCD_KEY_LEFT){
                mode = MODE_MENU;
                clear_pending = !LCD_Clear();
                break;
            }
            mode2_render(keynum);
        break;

        case MODE_MODE3:
            if (keynum == LCD_KEY_LEFT){
                mode = MODE_MENU;
                clear_pending = !LCD_Clear();
                break;
            }
            mode3_render(keynum);
        break;
        default:
        break;
     }
}

/**
 * 菜单渲染
 */
void menu_render(LcdKey keynum)
{
    LCD_ShowString(&helloworld);
    int_num.value = menu_count;
    LCD_ShowIntNum(&int_num);
    LCD_updata();
}
/**
 * mode1渲染
 */
void mode1_render(LcdKey keynum)
{
    LCD_ShowString(&mode1_str);
    LCD_updata();
}
/**
 * mode2渲染
 */
void mode2_render(LcdKey keynum)
{
    LCD_ShowString(&mode2_str);
    LCD_updata();
}
/**
 * mode3渲染
 */
void mode3_render(LcdKey keynum)
{
    LCD_ShowString(&mode3_str);
    LCD_updata();
}
