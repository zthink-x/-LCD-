/**
 * 代码结构
 * 屏幕外设初始化
 * app层调用的绘图写字函数，数据变脏才将绘图的信息放在1bpp画布
 * 脏页刷新检测逻辑放在app调用层
 * 运行找矩形的算法，决定哪些区域需要刷新，计算出刷新区域的坐标和大小
 * 将1bpp画布结合配色表，转换成16位RGB565数据，放在DMA缓冲区
 * 调用DMA发送函数，将数据通过SPI发送到屏幕
 * 
 */

#include "lcd.h"


static uint8_t onebppCanva[LCD_HEIGHT][LCD_WIDTH + 7u / 8u]; //1bpp画布，按行存储，行末补齐到字节边界


//堵塞发送命令
void LCD_SendCmd(uint8_t cmd)
{
    LCD_CS_enable();
    LCD_DC_cmd();
    HAL_SPI_Transmit(&hspi1, &cmd, 1, 100);
    LCD_CS_disable();
}
//堵塞发送数据
void LCD_SendData(uint8_t *data, uint16_t size)
{
    LCD_CS_enable();
    LCD_DC_data();
    HAL_SPI_Transmit(&hspi1, data, size, 100);
    LCD_CS_disable();
}

//ST7789V2屏幕初始化（阻塞）
void LCD_init(void)
{
    LCD_RES_enable();//复位
    HAL_Delay(100);
    LCD_RES_disable();
    HAL_Delay(100);

    LCD_BLK_enable();//打开背光
    HAL_Delay(100);

    LCD_SendCmd(0x11);//推出睡眠
    HAL_Delay(120);
    LCD_SendCmd(0x36);//设置显存的行列顺序和读写方向
    if(USE_dirction == 0) {
        LCD_SendData((uint8_t[]){0x00}, 1);
    } else if (USE_dirction == 1) {
        LCD_SendData((uint8_t[]){0xC0}, 1);
    } else if (USE_dirction == 2) {
        LCD_SendData((uint8_t[]){0x70}, 1);
    } else if (USE_dirction == 3) {
        LCD_SendData((uint8_t[]){0xA0}, 1);
    }

    LCD_SendCmd(0x3A);//设置像素格式
    LCD_SendData((uint8_t[]){0x05}, 1);	//设置 SPI 写入的像素格式为 RGB565。

    LCD_SendCmd(0xB2);//设置帧率
    LCD_SendData((uint8_t[]){0x0C, 0x0C, 0x00, 0x33, 0x33}, 5);

    LCD_SendCmd(0xB7);//配置面板工作所需的驱动电压和电源参数
    LCD_SendData((uint8_t[]){0x35}, 1);
    LCD_SendCmd(0xBB);//配置面板工作所需的驱动电压和电源参数
    LCD_SendData((uint8_t[]){0x32}, 1);
    LCD_SendCmd(0xC2);//配置面板工作所需的驱动电压和电源参数
    LCD_SendData((uint8_t[]){0x01}, 1);
    LCD_SendCmd(0xC3);//配置面板工作所需的驱动电压和电源参数
    LCD_SendData((uint8_t[]){0x15}, 1);
    LCD_SendCmd(0xC4);//配置面板工作所需的驱动电压和电源参数
    LCD_SendData((uint8_t[]){0x20}, 1);

    LCD_SendCmd(0xC6);//设置面板正常模式的扫描帧率
    LCD_SendData((uint8_t[]){0x0F}, 1);
    LCD_SendCmd(0xD0);//设置面板正常模式的扫描帧率
    LCD_SendData((uint8_t[]){0xA4, 0xA1}, 2);

    LCD_SendCmd(0xE0);//分别设置正、负极性的 Gamma 曲线，影响不同灰阶显示出来的亮度。每组 14 个字节共同描述一条曲线。
    LCD_SendData((uint8_t[]){0xD0, 0x08, 0x0E, 0x09, 0x09, 0x05, 0x31, 0x33, 0x48, 0x17, 0x14, 0x15, 0x31, 0x34}, 14);
    LCD_SendCmd(0xE1);//分别设置正、负极性的 Gamma 曲线，影响不同灰阶显示出来的亮度。每组 14 个字节共同描述一条曲线。
    LCD_SendData((uint8_t[]){0xD0, 0x08, 0x0E, 0x09, 0x09, 0x05, 0x31, 0x33, 0x48, 0x17, 0x14, 0x15, 0x31, 0x34}, 14);

    LCD_SendCmd(0x21);//开启显示反色模式
    LCD_SendCmd(0x29);//开启显示输出
}


/**
 * 显示字符
 */
void LCD_ShowChar(uint16_t x, uint16_t y, char c,uint8_t size const uint16_t *color)
{
    //检查坐标是否在屏幕范围内，如果不在则直接返回
    if (x > LCD_WIDTH - 8u || y > LCD_HEIGHT - 16u) return;   
    //检查字符是否在可显示范围内，如果不在则替换为问号
    if(c < " " || c > "~") c = '?';
    //根据字符编码获取字模数据
    const uint8_t *glyph = asc2_1608[c - ' '];

    uint8_t column = x / 8u;
    uint8_t offset = x % 8u; 

    

    //遍历字模数据的每一行
    for (uint8_t row = 0; row < 16u; row++) {
        //遍历字模数据的每一列
        for (uint8_t col = 0; col < 8u; col++) {
            //检查当前像素是否需要绘制
            if (glyph[row] & (0x80u >> col)) {
                //如果需要绘制，则调用LCD_DrawPixel函数绘制像素
                LCD_DrawPixel(x + col, y + row, color);
            }
        }
    }





}
/**
 * 显示字符串
 */
void LCD_ShowString(uint16_t x, uint16_t y, const char *str, const uint16_t *color)
{

}
/**
 * 显示整数
 * 
 */
void LCD_ShowIntNum(LcdShowint *showint)
{
    //判断数据是否脏
     if (showint->valid && showint->value == showint->value_last &&
        showint->color == showint->color_last) {
        return;
    }
    



}
/**
 * 显示浮点数
 */
void LCD_ShowFloatNum(uint16_t x, uint16_t y, float num, const uint16_t *color)
{

}

/**
 * 1bpp画布绘制完成之后，调用此函数将画布内容刷新到屏幕上
 */
void LCD_updata()
{
    
}