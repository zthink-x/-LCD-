/* 280×240 五向键演示菜单，使用 BSP 的 ASCII 字库、1bpp 画布和 RGB565 配色。 */
#include "menu.h"
#include "lcd_render.h"
#include <stddef.h>

typedef enum { PAGE_HOME, PAGE_COLORS, PAGE_MOTION, PAGE_KEYS } MenuPage;
static const char *const titles[] = {"LCD demo", "Color bars", "Motion test", "Key monitor"};

/* 从主页进入子页再返回时保留选中行。所有状态仅由主循环访问。 */
static MenuPage page = PAGE_HOME;
static MenuPage selected = PAGE_COLORS;
static bool hold_motion_step; /* 进入动画页或切换暂停的当帧保留位置。 */
static bool paused;
static uint16_t phase;
static LcdKeySample keys;

enum {
    PAPER = 0x1084, INK = 0xef7d, ACCENT = 0x5e79,
    ROW_BG = 0x2147, MUTED = 0xae18,
    TRACK_X = 20, TRACK_Y = 114, TRACK_W = 240, TRACK_H = 24,
    DOT_W = 16, TRAVEL = TRACK_W - DOT_W
};

/* 稳定按下沿触发一次操作，长按保持当前选择。 */
static void press_key(LcdKey key)
{
    if (page == PAGE_HOME) {
        switch (key) {
        case LCD_KEY_UP:
            selected = selected == PAGE_COLORS ? PAGE_KEYS : selected - 1;
            break;
        case LCD_KEY_DOWN:
            selected = selected == PAGE_KEYS ? PAGE_COLORS : selected + 1;
            break;
        case LCD_KEY_CENTER:
        case LCD_KEY_RIGHT:
            page = selected;
            phase = 0;
            paused = false;
            break;
        default:
            return;
        }
    } else if (key == LCD_KEY_LEFT) {
        page = PAGE_HOME;
    } else if (page == PAGE_MOTION && key == LCD_KEY_CENTER) {
        paused = !paused;
    } else {
        return;
    }
    hold_motion_step = true;
}

void Menu_HandleKey(LcdKeySample sample)
{
    keys = sample;
    if (sample.pressed != LCD_KEY_NONE) press_key(sample.pressed);
}

static uint16_t row_y(MenuPage item) { return 56 + (item - PAGE_COLORS) * 48; }
static uint16_t dot_x(void) { return TRACK_X + (phase <= TRAVEL ? phase : 2 * TRAVEL - phase); }

/* 每页独立使用字段编号。移动元素报告当前位置，旧位置由渲染层缓存。 */
static void home_fields(void)
{
    LcdRender_Field(0, selected, 12, row_y(selected), 256, 40);
}

static const char pause_hint[] = "LEFT  Back     OK  Pause";
static const char resume_hint[] = "LEFT  Back     OK  Resume";
enum { MOTION_HINT_WIDTH = (sizeof(resume_hint) - 1u) * 6u };

static void motion_fields(void)
{
    LcdRender_Field(0, paused, 20, 72, 7 * 8, 16);
    LcdRender_Field(1, paused, 12, 218, MOTION_HINT_WIDTH, 12);
    LcdRender_Field(2, 1, dot_x(), TRACK_Y, DOT_W, TRACK_H);
}

static void key_fields(void)
{
    LcdRender_Field(0, keys.raw, 124, 80, 5 * 12, 24);
    LcdRender_Field(1, keys.held, 124, 132, 8 * 12, 24);
}

/* 按整页重建色区，与裁剪绘图分开，避免多窗口重复追加同一色区。 */
static void page_palette(void)
{
    static const uint16_t bars[] = {LCD_WHITE, LCD_YELLOW, LCD_CYAN, LCD_GREEN,
                                     LCD_MAGENTA, LCD_RED, LCD_BLUE, LCD_BLACK};
    if (page == PAGE_HOME) {
        for (MenuPage item = PAGE_COLORS; item <= PAGE_KEYS; ++item) {
            bool active = item == selected;
            LcdRender_TintRect(12, row_y(item), 256, 40, active ? PAPER : INK, active ? ACCENT : ROW_BG);
        }
    } else if (page == PAGE_COLORS) {
        for (unsigned i = 0; i < 8; ++i) {
            LcdRender_TintRect(12 + 32 * i, 68, 32, 100, bars[i], bars[i]);
        }
    } else if (page == PAGE_MOTION) {
        LcdRender_TintRect(TRACK_X, TRACK_Y, TRACK_W, TRACK_H, ACCENT, ROW_BG);
    }
    LcdRender_TintRect(0, 208, LcdRender_Width(), 32, MUTED, ROW_BG);
}

/* 画布已在本次裁剪区内清底，只需按正常层序重画页面内容。 */
static void draw_home(void)
{
    for (MenuPage item = PAGE_COLORS; item <= PAGE_KEYS; ++item) {
        uint16_t y = row_y(item);
        bool active = item == selected;
        LcdRender_Text(26, y + 8, titles[item], 24, true);
        if (active) LcdRender_Text(242, y + 8, ">", 24, true);
    }
}

/* 标准八色条由白至黑排列，标签与色块按列对齐。 */
static void draw_colors(void)
{
    static const char *const labels[] = {"W", "Y", "C", "G", "M", "R", "B", "K"};
    for (unsigned i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i) {
        uint16_t x = 12 + 32 * i;
        LcdRender_Text(x + 12, 176, labels[i], 16, true);
    }
}

/* 原始 ADC 用五位十进制表示，覆盖上一次的数字和键名。 */
static void draw_keys(void)
{
    static const char *const names[] = {"Released", "Up", "Down", "Left", "Right", "Center"};
    LcdRender_Number(124, 80, keys.raw, 5, 24, true);
    LcdRender_Text(124, 132, names[keys.held], 24, true);
}

/* 每个脏矩形使用相同的页面描述；渲染层裁剪文字、线段与填充。 */
static void draw_page(void)
{
    const char *hint = "LEFT  Back";
    LcdRender_Text(12, 10, titles[page], 24, true);
    LcdRender_HLine(12, 43, 256, true);
    switch (page) {
    case PAGE_HOME:
        draw_home();
        hint = "UP/DOWN  Select     OK/RIGHT  Open";
        break;
    case PAGE_COLORS:
        draw_colors();
        break;
    case PAGE_MOTION:
        LcdRender_Text(20, 72, paused ? "Paused" : "Running", 16, true);
        LcdRender_FrameRect(TRACK_X - 2, TRACK_Y - 2, TRACK_W + 4, TRACK_H + 4, true);
        LcdRender_FillRect(dot_x(), TRACK_Y, DOT_W, TRACK_H, true);
        hint = paused ? resume_hint : pause_hint;
        break;
    case PAGE_KEYS:
        LcdRender_Text(20, 84, "ADC raw", 16, true);
        LcdRender_Text(20, 136, "Key", 16, true);
        draw_keys();
        break;
    }
    LcdRender_Text(12, 218, hint, 12, true);
}

/* 合并估价只需列出可能落在多个动态字段之间的文字区域。 */
static const LcdRenderTextLayer home_text[] = {
    {26, 64, 120, 24, 120 * 24}, {26, 112, 132, 24, 132 * 24}, {26, 160, 132, 24, 132 * 24}
};
static const LcdRenderTextLayer motion_text[] = {
    {20, 72, 56, 16, 56 * 16}, {12, 218, MOTION_HINT_WIDTH, 12, MOTION_HINT_WIDTH * 12}
};
static const LcdRenderTextLayer key_text[] = {
    {124, 80, 60, 24, 60 * 24}, {124, 132, 96, 24, 96 * 24}
};

#define LAYER_COUNT(array) (sizeof(array) / sizeof((array)[0]))
static const LcdRenderPage pages[] = {
    [PAGE_HOME]   = {INK, PAPER, home_fields, page_palette, draw_page, home_text, LAYER_COUNT(home_text), LCD_RENDER_WORKSPACE(1)},
    [PAGE_COLORS] = {INK, PAPER, NULL, page_palette, draw_page, NULL, 0, {0}},
    [PAGE_MOTION] = {INK, PAPER, motion_fields, page_palette, draw_page, motion_text, LAYER_COUNT(motion_text), LCD_RENDER_WORKSPACE(3)},
    [PAGE_KEYS]   = {INK, PAPER, key_fields, page_palette, draw_page, key_text, LAYER_COUNT(key_text), LCD_RENDER_WORKSPACE(2)}
};

bool Menu_Init(void)
{
    return LcdRender_Init(&pages[page]);
}

void Menu_Refresh(void)
{
    if (!LcdRender_CanPresent()) return;
    if (page == PAGE_MOTION && !paused && !hold_motion_step) {
        phase = (phase + 4u) % (2u * TRAVEL);
    }
    hold_motion_step = false;
    LcdRender_Present(&pages[page]);
}
