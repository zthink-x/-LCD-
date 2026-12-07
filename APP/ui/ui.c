#include "ui.h"

float angle = 0.0f;
float angle_last;

static UiMode mode;
static uint8_t MENU_ALL_COUNT = 3;
static uint8_t menu_count = 0;

/* 屏幕显示变量 */
//配色表
LcdColorRegion color_region[LCD_REGION_COUNT];//配色区数量自定`
const uint8_t lcd_region_count = LCD_REGION_COUNT;

//menu显示字段
LcdShowInt int_num={.x=20, .y=30, .size_y=16, .value= 0, .value_last=0, .Fcolor=0xFFFF, .Bcolor=0x0000, .ColorRegion_index=0};
LcdShowStr helloworld={.x=20, .y=60, .size_y=32, .str="Hello World", .str_last=NULL, .Fcolor=0xFFE0, .Bcolor=0x0000, .ColorRegion_index=1};

//mode1显示字段
LcdShowStr mode1_str={.x=20, .y=30, .size_y=24, .str="Mode 1", .str_last=NULL, .Fcolor=0xFFE0, .Bcolor=0x0000, .ColorRegion_index=2};
//mode2显示字段
LcdShowStr mode2_str={.x=20, .y=30, .size_y=24, .str="Mode 2", .str_last=NULL, .Fcolor=0xFFE0, .Bcolor=0x0000, .ColorRegion_index=3};
//mode3显示字段
LcdShowStr mode3_str={.x=20, .y=30, .size_y=16, .str="Mode 3", .str_last=NULL, .Fcolor=0xFFE0, .Bcolor=0x0000, .ColorRegion_index=4};



void ui_init(void)
{
    LCD_Clear();
    mode = MODE_MENU;
    menu_count = 0;
}

/**
 * 更新UI界面
 */
void ui_updata(LcdKey keynum)
{
     switch (mode)
     {
        case MODE_MENU:
            if (keynum == LCD_KEY_UP)        menu_count = (menu_count - 1 + MENU_ALL_COUNT) % MENU_ALL_COUNT;
            else if (keynum == LCD_KEY_DOWN) menu_count = (menu_count + 1) % MENU_ALL_COUNT;
            else if (keynum == LCD_KEY_CENTER) {
                switch (menu_count) {
                    case 0: mode = MODE_MODE1; LCD_Clear(); break;
                    case 1: mode = MODE_MODE2; LCD_Clear(); break;
                    case 2: mode = MODE_MODE3; LCD_Clear(); break;                                  
                }
                break;
            }
            menu_render(keynum);
        break;

        case MODE_MODE1:
            if (keynum == LCD_KEY_LEFT){
                mode = MODE_MENU;
                LCD_Clear();
                break;
            }
            mode1_render(keynum);
        break;

        case MODE_MODE2:
            if (keynum == LCD_KEY_LEFT){
                mode = MODE_MENU;
                LCD_Clear();
                break;
            }
            mode2_render(keynum);
        break;

        case MODE_MODE3:
            if (keynum == LCD_KEY_LEFT){
                mode = MODE_MENU;
                LCD_Clear();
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