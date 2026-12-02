#ifndef LCD_H
#define LCD_H

#include "main.h"
#include "spi.h"
#include "lcdfont.h"

#define USE_dirction 2 //设置横屏或者竖屏显示 0或1为竖屏 2或3为横屏

#if USE_dirction == 0 || USE_dirction == 1
#define LCD_WIDTH  240u
#define LCD_HEIGHT 280u

#elif USE_dirction == 2 || USE_dirction == 3
#define LCD_WIDTH  280u
#define LCD_HEIGHT 240u

#endif

/* LCD 相关的 GPIO 引脚定义 */
//低电平复位，高电平不复位
#define LCD_RES_enable() HAL_GPIO_WritePin(LCD_RES_GPIO_Port, LCD_RES_Pin, GPIO_PIN_RESET)
#define LCD_RES_disable() HAL_GPIO_WritePin(LCD_RES_GPIO_Port, LCD_RES_Pin, GPIO_PIN_SET)
//低电平为命令，高电平为数据
#define LCD_DC_cmd()  HAL_GPIO_WritePin(LCD_DC_GPIO_Port, LCD_DC_Pin, GPIO_PIN_RESET)
#define LCD_DC_data()  HAL_GPIO_WritePin(LCD_DC_GPIO_Port, LCD_DC_Pin, GPIO_PIN_SET)
//低电平选中片选，高电平不选中
#define LCD_CS_enable() HAL_GPIO_WritePin(LCD_CS_GPIO_Port, LCD_CS_Pin, GPIO_PIN_RESET)
#define LCD_CS_disable() HAL_GPIO_WritePin(LCD_CS_GPIO_Port, LCD_CS_Pin, GPIO_PIN_SET)
//低电平关闭背光，高电平点亮背光
#define LCD_BLK_disable() HAL_GPIO_WritePin(LCD_BLK_GPIO_Port, LCD_BLK_Pin, GPIO_PIN_RESET)
#define LCD_BLK_enable() HAL_GPIO_WritePin(LCD_BLK_GPIO_Port, LCD_BLK_Pin, GPIO_PIN_SET)

/* 结构体定义 */
typedef struct {
    uint16_t x,y; //字段左上角坐标
    uint16_t width,height; //字段宽高
    uint16_t value; //字段值 
    uint16_t value_last; //字段上一次值
    uint16_t color; //字段颜色 
    uint16_t color_last; //字段上一次颜色
    bool valid; //字段是否有效
}LcdShowint;












#endif