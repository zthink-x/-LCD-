/* 1bpp 画布、配色和局部刷新。页面接口由同一主循环调用，已发布窗口由 DMA/SPI 中断接力发送，坐标单位为像素。 */
#ifndef LCD_RENDER_H
#define LCD_RENDER_H

#include "lcd_transmit.h"  /* 画布与 DMA 窗口共用 LcdRect 像素坐标。 */
#include <stdbool.h>
#include <stdint.h>

enum {
    LCD_BLACK = 0x0000, LCD_BLUE = 0x001f, LCD_GREEN = 0x07e0, LCD_CYAN = 0x07ff,
    LCD_RED = 0xf800, LCD_MAGENTA = 0xf81f, LCD_YELLOW = 0xffe0, LCD_WHITE = 0xffff
};

/* convert_cycles 累计像素展开周期。pending_pixels 在 SPI EOT 中扣减。 */
typedef struct {
    uint32_t frames, convert_pixels, convert_cycles;
    uint32_t pending_pixels;
} LcdRenderStats;

/* 文字图层的范围及字模像素数，仅用于比较合并矩形的绘制代价。 */
typedef struct {
    uint16_t x, y, w, h, glyph_pixels;
} LcdRenderTextLayer;

/* 以下存储由渲染层填写。每个动态字段保留上一帧的显示值和裁剪后的范围。 */
typedef struct {
    LcdRect rect;
    int32_t value;
    bool valid, seen;
} LcdRenderFieldState;

typedef struct {
    unsigned field_count;
    LcdRenderFieldState *history;
    LcdRect *windows;
    uint32_t *costs;
} LcdRenderWorkspace;

/* 在文件作用域的页面描述中使用，n 是正的编译期字段数。每个移动字段最多
 * 贡献旧、新两个矩形。零字段页面将 workspace 置零，共用一个全屏窗口。 */
#define LCD_RENDER_WORKSPACE(n) {                    \
    .field_count = (n),                              \
    .history = (LcdRenderFieldState[(n)]){0},         \
    .windows = (LcdRect[2u * (n)]){0},                \
    .costs = (uint32_t[2u * (n)]){0}                  \
}

/* 每页提供一个长期有效、地址唯一的描述。fields 每帧登记当前可见的动态字段；
 * palette 登记整页色区；paint 按正常叠放顺序画页面，可被不同裁剪区多次调用。
 * paint 只用绘图原语，不修改裁剪窗、配色或业务状态。静态页可省略 fields。 */
typedef struct {
    uint16_t fg, bg;
    void (*fields)(void);
    void (*palette)(void);
    void (*paint)(void);
    const LcdRenderTextLayer *text_layers;
    uint8_t text_layer_count;
    LcdRenderWorkspace workspace;
} LcdRenderPage;

/* 初始化发送层，绘制并提交完整首帧。 */
bool LcdRender_Init(const LcdRenderPage *first_page);
uint16_t LcdRender_Width(void);
uint16_t LcdRender_Height(void);

/* 只在上一帧已完成展开并提交各块后接纳。忙时返回 false，不消费字段变化。
 * 画布由渲染层独占，页面只在回调内绘图。无显示变化也返回 true。 */
bool LcdRender_CanPresent(void);
bool LcdRender_Present(const LcdRenderPage *page);
/* 在 fields 内，每个可见字段每帧登记一次。slot 在本页内固定，范围为 0 至 field_count - 1。
 * value 是用户看见的值。范围须覆盖文字、底色等变化；移动或消失会擦除旧位置。 */
void LcdRender_Field(unsigned slot, int32_t value, int16_t x, int16_t y, uint16_t w, uint16_t h);
/* 主循环读取统计快照。frames 在最后一块的 SPI EOT 之后计数。 */
LcdRenderStats LcdRender_GetStats(void);

/* 清除像素与区域配色。Invalidate 强制下一次 Present 全屏同步。 */
void LcdRender_Clear(void);
void LcdRender_Invalidate(void);
/* 最多 24 个 RGB565 色区，后加的覆盖先加的。色区按屏幕裁剪，忽略绘图裁剪窗。
 * TintRect 在区域为空或表满时返回 false。位 1 使用 fg，位 0 使用 bg。 */
bool LcdRender_TintRect(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t fg, uint16_t bg);
void LcdRender_ResetTints(void);

/* 所有笔画受当前裁剪窗约束。ink 为 true 时置位，为 false 时擦除。 */
void LcdRender_SetClip(int16_t x, int16_t y, uint16_t w, uint16_t h);
void LcdRender_ClearClip(void);
void LcdRender_FillRect(int16_t x, int16_t y, uint16_t w, uint16_t h, bool ink);
void LcdRender_InvertRect(int16_t x, int16_t y, uint16_t w, uint16_t h);
void LcdRender_FrameRect(int16_t x, int16_t y, uint16_t w, uint16_t h, bool ink);
void LcdRender_HLine(int16_t x, int16_t y, uint16_t w, bool ink);
void LcdRender_VLine(int16_t x, int16_t y, uint16_t h, bool ink);
/* 空心/实心圆共用整数圆算法，半径为零时绘制圆心。 */
void LcdRender_Circle(int16_t cx, int16_t cy, uint16_t radius, bool ink);
void LcdRender_FillCircle(int16_t cx, int16_t cy, uint16_t radius, bool ink);

/* ASCII 字模高度为 12、16 或 24，宽度为高度的一半。字模空白处透明。 */
void LcdRender_Char(int16_t x, int16_t y, char ch, uint8_t height, bool ink);
void LcdRender_Text(int16_t x, int16_t y, const char *text, uint8_t height, bool ink);
/* 有符号十进制整数。min_digits 为数字最小位数（0..10），不足补零，负号另计。 */
void LcdRender_Number(int16_t x, int16_t y, int32_t value, uint8_t min_digits, uint8_t height, bool ink);

/* 整宽 1bpp 行区快照，用于转场。调用者提供 h * ((Width()+7)/8) 字节。
 * SlideBlit 仅叠加源中置位的像素，dx/dy 为相对于原屏幕位置的偏移。 */
void LcdRender_Snapshot(uint8_t *dst, uint16_t y, uint16_t h);
void LcdRender_SlideBlit(const uint8_t *src, uint16_t y, uint16_t h, int16_t dx, int16_t dy);

#endif
