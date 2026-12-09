#ifndef LCD_H
#define LCD_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "main.h"
#include "spi.h"
#include "lcdfont.h"
#include "lcd_config.h"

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
    uint16_t x, y; //字段左上角坐标
    uint8_t size_y; //字体高度，宽度为高度的一半
    const char *str; //字符串内容
    char str_last[LCD_WIDTH / 6u + 1u]; //上次显示的文字副本
    uint8_t len; //预留字位数
    uint16_t Fcolor; 
    uint16_t Bcolor;  
    uint8_t ColorRegion_index; //配色表索引
}LcdShowStr;

typedef struct {
    uint16_t x,y; //字段左上角坐标
    uint8_t size_y;//字体高度，宽度为高度的一半
    uint16_t value; //字段值 
    uint16_t value_last; //字段上一次值
    uint8_t len; //预留字位数
    uint16_t Fcolor; 
    uint16_t Bcolor; 
    uint8_t ColorRegion_index; //配色表索引
}LcdShowInt;

typedef struct {
    uint16_t x,y; //字段左上角坐标
    uint8_t size_y;//字体高度，宽度为高度的一半
    uint8_t  precision; //绘制时使用的小数位数，单独修改不触发重画
    float value; //字段值 
    float value_last; //字段上一次值
    uint8_t len; //预留字位数，包括负号和小数点
    uint16_t Fcolor; 
    uint16_t Bcolor; 
    uint8_t ColorRegion_index; //配色表索引
}LcdShowFloat;

typedef struct {
    uint16_t x, y; //区域左上角坐标
    uint16_t width, height; //区域宽度和高度
    uint16_t color[2]; //区域颜色
    uint16_t color_last[2]; //区域上一次颜色
    bool done_flag; //标记该配色区域是否已刷新
    bool dity_flag; //标记该配色区域是否脏
}LcdColorRegion;

//配色表区域数组
extern LcdColorRegion color_region[];
extern const uint8_t lcd_region_count;


typedef struct {
    uint16_t x, y; 
    uint16_t width, height; 
}LcdRect;


typedef enum {
    LCD_SPI_TX_IDLE,
    LCD_SPI_TX_READY,
    LCD_SPI_TX_BUSY,
    LCD_SPI_TX_SKIPPED,
    LCD_SPI_TX_DONE,
    LCD_SPI_TX_ERROR,
    LCD_SPI_TX_CLEARING
}LcdTxStatus;


/* GPIO 和 SPI 就绪后调用，初始化期间包含面板复位和唤醒延时。 */
void LCD_init(void);
/* 主循环立即清屏，旧DMA中止失败或写屏失败时返回false。 */
bool LCD_Clear(void);
/* 在 1bpp 画布上绘制 ASCII 字符或字符串，size_y 为字高（像素）。 */
void LCD_ShowChar(uint16_t x, uint16_t y, char c, uint8_t size_y);
void LCD_ShowString(LcdShowStr *showstr);
void LCD_ShowIntNum(LcdShowInt *showint);
void LCD_ShowFloatNum(LcdShowFloat *showfloat);

/* 画布刷新入口 */
void LCD_updata(void);
void LCD_CheckLoop(void);


#define WHITE         	 0xFFFF
#define BLACK         	 0x0000	  
#define BLUE           	 0x001F  
#define BRED             0XF81F
#define GRED 			 0XFFE0
#define GBLUE			 0X07FF
#define RED           	 0xF800
#define MAGENTA       	 0xF81F
#define GREEN         	 0x07E0
#define CYAN          	 0x7FFF
#define YELLOW        	 0xFFE0
#define BROWN 			 0XBC40 //棕色
#define BRRED 			 0XFC07 //棕红色
#define GRAY  			 0X8430 //灰色
#define DARKBLUE      	 0X01CF	//深蓝色
#define LIGHTBLUE      	 0X7D7C	//浅蓝色
#define GRAYBLUE       	 0X5458 //灰蓝色
#define LIGHTGREEN     	 0X841F //浅绿色
#define LGRAY 			 0XC618 //浅灰色(PANNEL),窗体背景色
#define LGRAYBLUE        0XA651 //浅灰蓝色(中间层颜色)
#define LBBLUE           0X2B12 //浅棕蓝色(选择条目的反色)



#endif
