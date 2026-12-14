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
    bool done_flag; //画布上已有该字段，不能据此判断 SPI 发送成功
    bool dity_flag; //等待纳入下一批发送矩形
}LcdColorRegion;

//配色表区域数组
extern LcdColorRegion color_region[];
extern const uint8_t lcd_region_count;


typedef struct {
    uint16_t x, y; 
    uint16_t width, height; 
}LcdRect;


/* LCD 分块发送状态。主循环负责启动、超时、重发和清屏。
 * SPI 回调仅在 BUSY 时发布本块结果，不修改画布、矩形队列或发送进度。 */
typedef enum {
    LCD_SPI_TX_IDLE,     // 可以接收下一批脏区，画布上仍可能有尚未提交的变化
    LCD_SPI_TX_READY,    // 当前块待展开，发送缓冲区已可写
    LCD_SPI_TX_BUSY,     // 已准备启动或正在执行 DMA，禁止复用发送缓冲区
    LCD_SPI_TX_SKIPPED,  // 窗口头失败、启动失败、传输报错或超时，保留当前行号
    LCD_SPI_TX_DONE,     // SPI 已完成当前块，主循环尚未把本块高度计入进度
    LCD_SPI_TX_ERROR,    // 清屏失败，等待应用再次调用 LCD_Clear()
    LCD_SPI_TX_CLEARING, // 主循环正在同步清屏，忽略旧传输的回调
    LCD_SPI_TX_BACKOFF   // 未完成区域已重新标脏，延时后再检查总线并提交
}LcdTxStatus;


/* GPIO 和 SPI 就绪后调用，初始化期间包含面板复位和唤醒延时。 */
void LCD_init(void);
/* 主循环同步清屏，取消旧页面尚未完成的发送与重试。
 * 返回 true 表示黑屏数据已发送完毕，可以绘制新页面。
 * 返回 false 表示中止旧传输或写屏失败，应用应先重试清屏再绘制。 */
bool LCD_Clear(void);
/* 在 1bpp 画布上绘制 ASCII 字符或字符串，size_y 为字高（像素）。 */
void LCD_ShowChar(uint16_t x, uint16_t y, char c, uint8_t size_y);
void LCD_ShowString(LcdShowStr *showstr);
void LCD_ShowIntNum(LcdShowInt *showint);
void LCD_ShowFloatNum(LcdShowFloat *showfloat);

/* 主循环绘制完一帧后调用。空闲时将脏区整理成发送队列，返回时尚未发完。
 * 若上一批仍在发送，本次调用保留脏标志，应用应在后续帧继续调用。 */
void LCD_updata(void);
/* 每轮主循环调用一次，即使没有新画面也要持续调用。
 * DMA 超时检查和重试均在这里执行。若主循环长时间阻塞，
 * 到期的处理会推迟到主循环恢复后，TIM7 中断不会代为执行。 */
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
