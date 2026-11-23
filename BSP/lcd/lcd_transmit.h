/* ST7789V2 屏幕发送接口。按窗口提交大端 RGB565 字节。 */
#ifndef LCD_TRANSMIT_H
#define LCD_TRANSMIT_H

#include <stdbool.h>
#include <stdint.h>

/* 本模组默认横屏。四种方向对应面板的 MADCTL 设置和 20 像素偏移。 */
#ifndef LCD_ORIENTATION
#define LCD_ORIENTATION 2
#endif
#if LCD_ORIENTATION == 0 || LCD_ORIENTATION == 1
#define LCD_WIDTH  240u
#define LCD_HEIGHT 280u
#elif LCD_ORIENTATION == 2 || LCD_ORIENTATION == 3
#define LCD_WIDTH  280u
#define LCD_HEIGHT 240u
#else
#error "LCD_ORIENTATION must be 0..3"
#endif

/* 一个 DMA 块的字节数。默认容纳 64 行 280 像素，计数须能放进 16 位。 */
#ifndef LCD_TX_CAPACITY
#define LCD_TX_CAPACITY 35840u
#endif

typedef struct {
    uint16_t x, y, w, h;       /* 逻辑屏幕坐标，右边界和下边界不包含在内。 */
} LcdRect;

typedef enum {
    LCD_TX_OFF,                /* 尚未初始化。 */
    LCD_TX_IDLE,               /* 缓冲和 SPI 总线均可用。 */
    LCD_TX_DMA,                /* DMA 正在读像素缓冲。 */
    LCD_TX_DRAINING,           /* DMA 已读完，SPI 正在发送 FIFO 尾部。 */
    LCD_TX_FAULT               /* 已释放片选，故障锁存至复位。 */
} LcdTxState;

/* 累计值按 uint32_t 回绕。cycles 以 CPU 周期计，windows 在 SPI EOT 后增加。 */
typedef struct {
    uint32_t windows, dma_submits, wire_bytes, pixel_bytes, errors;
    uint32_t header_cycles, header_max_cycles, header_errors;
    uint32_t submit_cycles, submit_max_cycles, window_max_cycles;
} LcdTransmitStats;

/* 面板复位与退眠固定等待 420 ms。分别在 DMA TC、SPI EOT 回调状态更新后
 * 通知渲染层；两个 IRQ 同抢占优先级，回调内可以复用刚释放的资源。 */
bool LcdTransmit_Init(void (*buffer_free)(void), void (*wire_done)(void));
/* TIM7 每 10 ms 调用。活动像素传输满 50 ms 仍未完成时锁存故障。 */
void LcdTransmit_CheckTimeout(void);
LcdTxState LcdTransmit_State(void);
/* IDLE/DRAINING 可写像素缓冲。DMA 读取期间或故障时返回 NULL。 */
uint8_t *LcdTransmit_Buffer(void);
/* 只可在 IDLE 提交已填满的块。调用前须发布块的归属：极短传输可在返回前完成。 */
bool LcdTransmit_Send(LcdRect window);
/* 对主循环提供一致的统计快照，周期计数在主机模型中为 0。 */
LcdTransmitStats LcdTransmit_GetStats(void);
uint32_t LcdTransmit_Cycles(void);

#endif
