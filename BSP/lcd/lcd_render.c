/* 绘图与配色留在主循环。按字段显示值及范围标脏，按脏矩形分块展开 RGB565。 */
#include "lcd_render.h"
#include "lcdfont.h"
#include "main.h"
#include <string.h>

enum {
    STRIDE = (LCD_WIDTH + 7) / 8, MAX_TINTS = 24
};

typedef struct {
    LcdRect rect;
    uint16_t fg, bg;
} Tint;

typedef struct {
    uint8_t bits[LCD_HEIGHT][STRIDE];  /* 1bpp，每字节最高位在左。 */
    Tint tints[MAX_TINTS];             /* 后加入的色区优先。 */
    uint8_t tint_count;
    uint16_t fg, bg;
} Frame;

/* 同一份画布用于裁剪绘制与展开。最后一块交给 DMA 后，下一页才可改写。 */
static Frame canvas;
static const LcdRenderPage *active_page;
/* 只在页面的 fields 回调执行期间接受登记。 */
static const LcdRenderWorkspace *collecting;
static const LcdRect screen = {0, 0, LCD_WIDTH, LCD_HEIGHT};
static LcdRect clip = {0, 0, LCD_WIDTH, LCD_HEIGHT};
static bool initialized, force_full;
/* 只有发布后的画布、配色与窗口允许 IRQ 访问。末块提交后即可准备下一页。 */
static volatile bool published;
static void buffer_free_irq(void);
static void wire_done_irq(void);
static bool publish_frame(uint32_t pixels);

/* 启动 DMA 前登记当前块并推进矩形游标。prepared_block.w 为 0 时缓冲没有待发数据。 */
static LcdRect static_page_window;
static LcdRect *windows;
static unsigned window_index, window_count;
static LcdRect prepared_block;
static uint32_t wire_pixels;
static bool last_block_on_wire;
static LcdRenderStats stats;

/* 用有符号宽坐标求交，越过左上边界或尺寸超过整屏时也不会回绕。 */
static LcdRect intersect(int32_t x, int32_t y, int32_t w, int32_t h, LcdRect limit)
{
    int32_t right = x + w, bottom = y + h;
    if (x < limit.x) x = limit.x;
    if (y < limit.y) y = limit.y;
    if (right > limit.x + limit.w) right = limit.x + limit.w;
    if (bottom > limit.y + limit.h) bottom = limit.y + limit.h;
    if (right <= x || bottom <= y) return (LcdRect){0};
    return (LcdRect){x, y, right - x, bottom - y};
}

uint16_t LcdRender_Width(void)  { return LCD_WIDTH; }
uint16_t LcdRender_Height(void) { return LCD_HEIGHT; }

void LcdRender_SetClip(int16_t x, int16_t y, uint16_t w, uint16_t h)
{
    clip = intersect(x, y, w, h, screen);
}

void LcdRender_ClearClip(void) { clip = screen; }
void LcdRender_ResetTints(void) { canvas.tint_count = 0; }

void LcdRender_Clear(void)
{
    memset(canvas.bits, 0, sizeof(canvas.bits));
    LcdRender_ResetTints();
}

bool LcdRender_TintRect(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t fg, uint16_t bg)
{
    LcdRect rect = intersect(x, y, w, h, screen);
    if (!rect.w || canvas.tint_count == MAX_TINTS) return false;
    canvas.tints[canvas.tint_count++] = (Tint){rect, fg, bg};
    return true;
}

/* 写一个笔画像素。无符号范围检查同时排除负坐标和裁剪窗外坐标。 */
static void put_pixel(int32_t x, int32_t y, bool ink)
{
    if ((uint32_t)(x - clip.x) >= clip.w || (uint32_t)(y - clip.y) >= clip.h) return;
    uint8_t *byte = &canvas.bits[y][(unsigned)x / 8];
    uint8_t mask = 0x80u >> ((unsigned)x % 8);
    if (ink) *byte |= mask;
    else *byte &= (uint8_t)~mask;
}

/* 矩形内部支持清位、置位和反相。 */
typedef enum { ERASE, PAINT, INVERT } Brush;

/* 在首尾字节中只改选中的位，保留同一字节中的邻居。 */
static uint8_t apply_mask(uint8_t old, uint8_t mask, Brush brush)
{
    if (brush == INVERT) return old ^ mask;
    if (brush == PAINT) return old | mask;
    return old & (uint8_t)~mask;
}

/* 裁剪后按字节操作矩形内部，线段、边框和实心圆复用这条路径。 */
static void paint_rect(int32_t x, int32_t y, int32_t w, int32_t h, Brush brush)
{
    LcdRect r = intersect(x, y, w, h, clip);
    if (!r.w) return;
    unsigned right = r.x + r.w - 1u;
    unsigned first = r.x / 8, last = right / 8;
    uint8_t left_mask = 0xffu >> (r.x % 8);
    uint8_t right_mask = (uint8_t)(0xffu << (7u - right % 8u));
    for (unsigned row = r.y; row < r.y + r.h; ++row) {
        uint8_t *p = canvas.bits[row];
        if (first == last) {
            p[first] = apply_mask(p[first], left_mask & right_mask, brush);
            continue;
        }
        p[first] = apply_mask(p[first], left_mask, brush);
        p[last] = apply_mask(p[last], right_mask, brush);
        if (brush == INVERT) {
            for (unsigned i = first + 1; i < last; ++i) p[i] ^= 0xff;
        } else {
            memset(p + first + 1, brush == PAINT ? 0xff : 0, last - first - 1);
        }
    }
}

void LcdRender_FillRect(int16_t x, int16_t y, uint16_t w, uint16_t h, bool ink)
{
    paint_rect(x, y, w, h, ink ? PAINT : ERASE);
}

void LcdRender_InvertRect(int16_t x, int16_t y, uint16_t w, uint16_t h)
{
    paint_rect(x, y, w, h, INVERT);
}

void LcdRender_HLine(int16_t x, int16_t y, uint16_t w, bool ink)
{
    LcdRender_FillRect(x, y, w, 1, ink);
}

void LcdRender_VLine(int16_t x, int16_t y, uint16_t h, bool ink)
{
    LcdRender_FillRect(x, y, 1, h, ink);
}

void LcdRender_FrameRect(int16_t x, int16_t y, uint16_t w, uint16_t h, bool ink)
{
    if (!w || !h) return;
    Brush brush = ink ? PAINT : ERASE;
    paint_rect(x, y, w, 1, brush);
    paint_rect(x, y + h - 1, w, 1, brush);
    paint_rect(x, y, 1, h, brush);
    paint_rect(x + w - 1, y, 1, h, brush);
}

/* 画关于 cx 对称的一对端点或一条实心弦，坐标在裁剪前保持 32 位。 */
static void circle_span(int32_t cx, int32_t y, int32_t extent, bool ink, bool filled)
{
    if (filled) {
        paint_rect(cx - extent, y, 2 * extent + 1, 1, ink ? PAINT : ERASE);
    } else {
        put_pixel(cx - extent, y, ink);
        put_pixel(cx + extent, y, ink);
    }
}

/* 中点圆只遍历一个八分圆，利用对称性写出其余点。 */
static void draw_circle(int32_t cx, int32_t cy, int32_t radius, bool ink, bool filled)
{
    int32_t side = 2 * radius + 1;
    if (!intersect(cx - radius, cy - radius, side, side, clip).w) return;
    int32_t x = radius, y = 0, error = 1 - radius;
    while (x >= y) {
        circle_span(cx, cy + y, x, ink, filled);
        if (y) circle_span(cx, cy - y, x, ink, filled);
        if (x != y) {
            circle_span(cx, cy + x, y, ink, filled);
            circle_span(cx, cy - x, y, ink, filled);
        }
        ++y;
        if (error >= 0) {
            --x;
            error -= 2 * x;
        }
        error += 2 * y + 1;
    }
}

void LcdRender_Circle(int16_t cx, int16_t cy, uint16_t radius, bool ink)
{
    draw_circle(cx, cy, radius, ink, false);
}

void LcdRender_FillCircle(int16_t cx, int16_t cy, uint16_t radius, bool ink)
{
    draw_circle(cx, cy, radius, ink, true);
}

/* 字模低位在左，画布高位在左。透明字只遍历置位的笔画。 */
static void draw_glyph(int32_t x, int32_t y, char ch, uint8_t height, bool ink)
{
    unsigned index = (unsigned char)ch;
    if (index < ' ' || index > '~') return;
    index -= ' ';
    const uint8_t *glyph;
    switch (height) {
    case 12: glyph = ascii_1206[index]; break;
    case 16: glyph = ascii_1608[index]; break;
    case 24: glyph = ascii_2412[index]; break;
    default: return;
    }
    LcdRect visible = intersect(x, y, height / 2, height, clip);
    if (!visible.w) return;
    unsigned row_bytes = (height / 2 + 7) / 8;
    glyph += (visible.y - y) * row_bytes;
    for (unsigned py = visible.y; py < visible.y + visible.h; ++py, glyph += row_bytes) {
        unsigned strokes = glyph[0];
        if (row_bytes == 2) strokes |= (unsigned)glyph[1] << 8;
        strokes &= (1u << (height / 2)) - 1u;
        while (strokes) {
            put_pixel(x + __builtin_ctz(strokes), (int32_t)py, ink);
            strokes &= strokes - 1u;
        }
    }
}

void LcdRender_Char(int16_t x, int16_t y, char ch, uint8_t height, bool ink)
{
    draw_glyph(x, y, ch, height, ink);
}

void LcdRender_Text(int16_t x, int16_t y, const char *text, uint8_t height, bool ink)
{
    if (!text || (height != 12 && height != 16 && height != 24)) return;
    for (int32_t pen = x; *text && pen < clip.x + clip.w; pen += height / 2) {
        draw_glyph(pen, y, *text++, height, ink);
    }
}

void LcdRender_Number(int16_t x, int16_t y, int32_t value, uint8_t min_digits, uint8_t height, bool ink)
{
    char digits[12];  /* 十位数字、负号、结束符；无符号取模覆盖 INT32_MIN。 */
    char *end = digits + sizeof(digits) - 1, *p = end;
    *end = '\0';
    uint32_t magnitude = value < 0 ? 0u - (uint32_t)value : (uint32_t)value;
    if (min_digits > 10) min_digits = 10;
    do {
        *--p = (char)('0' + magnitude % 10u);
        magnitude /= 10u;
    } while (magnitude || end - p < min_digits);
    if (value < 0) *--p = '-';
    LcdRender_Text(x, y, p, height, ink);
}

void LcdRender_Snapshot(uint8_t *dst, uint16_t y, uint16_t h)
{
    if (!dst || y >= LCD_HEIGHT) return;
    if (h > LCD_HEIGHT - y) h = LCD_HEIGHT - y;
    memcpy(dst, canvas.bits[y], (size_t)h * STRIDE);
}

void LcdRender_SlideBlit(const uint8_t *src, uint16_t y, uint16_t h, int16_t dx, int16_t dy)
{
    if (!src || y >= LCD_HEIGHT) return;
    if (h > LCD_HEIGHT - y) h = LCD_HEIGHT - y;
    LcdRect dest = intersect(dx, (int32_t)y + dy, LCD_WIDTH, h, clip);
    for (int32_t py = dest.y; py < dest.y + dest.h; ++py) {
        const uint8_t *row = src + (size_t)(py - y - dy) * STRIDE;
        for (int32_t px = dest.x; px < dest.x + dest.w; ++px) {
            unsigned sx = (unsigned)(px - dx);
            if (row[sx / 8] & (0x80u >> (sx % 8))) put_pixel(px, py, true);
        }
    }
}

/* 以下矩形都已裁到屏内。规划直接写入随后用于 DMA 分块的窗口表。 */
static bool contains(LcdRect a, LcdRect b)
{
    return a.x <= b.x && a.y <= b.y && a.x + a.w >= b.x + b.w && a.y + a.h >= b.y + b.h;
}

static LcdRect bounds(LcdRect a, LcdRect b)
{
    uint16_t x = a.x < b.x ? a.x : b.x, y = a.y < b.y ? a.y : b.y;
    uint16_t right = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    uint16_t bottom = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    return (LcdRect){x, y, right - x, bottom - y};
}

/* 去掉被包含的矩形。每个合法字段只登记一次，最多贡献两个框；
 * 显式全屏框会包含本帧所有其余矩形，因此不会额外占一个位置。 */
static void add_damage(LcdRect rect)
{
    if (!rect.w) return;
    for (unsigned i = 0; i < window_count; ++i) {
        if (contains(windows[i], rect)) return;
    }
    unsigned kept = 0;
    for (unsigned i = 0; i < window_count; ++i) {
        if (!contains(rect, windows[i])) windows[kept++] = windows[i];
    }
    windows[kept] = rect;
    window_count = kept + 1;
}

void LcdRender_Field(unsigned slot, int32_t value, int16_t x, int16_t y, uint16_t w, uint16_t h)
{
    if (!collecting) return;
    if (slot >= collecting->field_count || collecting->history[slot].seen) {
        /* 页面的编号越界或重复时全屏重画，避免错绘或越界写入窗口表。 */
        add_damage(screen);
        return;
    }
    LcdRenderFieldState *field = &collecting->history[slot];
    field->seen = true;
    LcdRect rect = intersect(x, y, w, h, screen);
    if (field->valid) {
        LcdRect old = field->rect;
        if (old.x != rect.x || old.y != rect.y || old.w != rect.w || old.h != rect.h) {
            add_damage(old);
        } else if (field->value == value) {
            return;
        }
    }
    field->value = value;
    field->rect = rect;
    add_damage(rect);
}

/* 沿用 dj_motor 的相对权重，包含清底、字模、色区覆盖和实际 DMA 块数。
 * 系数来自原板的计时，仅用于排序，并非本板耗时测量。 */
static uint32_t paint_cost(LcdRect r, const LcdRenderPage *page)
{
    uint32_t pixels = (uint32_t)r.w * r.h, expanded = pixels, glyphs = 0;
    for (unsigned i = 0; i < canvas.tint_count; ++i) {
        LcdRect overlap = intersect(r.x, r.y, r.w, r.h, canvas.tints[i].rect);
        expanded += (uint32_t)overlap.w * overlap.h;
    }
    for (unsigned i = 0; i < page->text_layer_count; ++i) {
        const LcdRenderTextLayer *t = &page->text_layers[i];
        if (intersect(t->x, t->y, t->w, t->h, r).w) glyphs += t->glyph_pixels;
    }
    unsigned rows = LCD_TX_CAPACITY / (2u * r.w);
    unsigned blocks = (r.h + rows - 1u) / rows;
    unsigned cleared_bytes = ((r.x + r.w + 7u) / 8u - r.x / 8u) * r.h;
    return 1800u + 3u * glyphs + 2u * cleared_bytes + 10u * expanded + 26u * pixels +
           (46u + 9u * canvas.tint_count) * r.h + 6600u * blocks;
}

/* 逐次选择最省的一对，最后再与所有框的总外接矩形比较。 */
static void merge_damage(const LcdRenderPage *page)
{
    if (window_count < 2) return;
    LcdRect all = windows[0];
    uint32_t *costs = page->workspace.costs;
    uint64_t total = 0;
    for (unsigned i = 0; i < window_count; ++i) {
        costs[i] = paint_cost(windows[i], page);
        total += costs[i];
        all = bounds(all, windows[i]);
    }

    /* 缓存单框代价，按需估算配对，工作区随页面字段数线性增长。 */
    if (window_count > 2) {
        for (;;) {
            unsigned first = 0, second = 0;
            uint32_t saving = 0, merged_cost = 0;
            for (unsigned i = 0; i < window_count; ++i) {
                if (!windows[i].w) continue;
                for (unsigned j = i + 1; j < window_count; ++j) {
                    if (!windows[j].w) continue;
                    uint32_t joined = paint_cost(bounds(windows[i], windows[j]), page);
                    uint32_t separate = costs[i] + costs[j];
                    if (separate > joined + saving) {
                        saving = separate - joined;
                        merged_cost = joined;
                        first = i;
                        second = j;
                    }
                }
            }
            if (!saving) break;
            windows[first] = bounds(windows[first], windows[second]);
            costs[first] = merged_cost;
            windows[second].w = 0;
            total -= saving;
            for (unsigned i = 0; i < window_count; ++i) {
                if (i != first && windows[i].w && contains(windows[first], windows[i])) {
                    total -= costs[i];
                    windows[i].w = 0;
                }
            }
        }
        unsigned kept = 0;
        for (unsigned i = 0; i < window_count; ++i) {
            if (windows[i].w) windows[kept++] = windows[i];
        }
        window_count = kept;
    }
    if (paint_cost(all, page) <= total) {
        windows[0] = all;
        window_count = 1;
    }
}

bool LcdRender_Init(const LcdRenderPage *first_page)
{
    if (!LcdTransmit_Init(buffer_free_irq, wire_done_irq)) return false;
    if (initialized) return true;
    initialized = true;
    if (LcdRender_Present(first_page)) return true;
    initialized = false;
    return false;
}

void LcdRender_Invalidate(void) { force_full = true; }

bool LcdRender_CanPresent(void)
{
    return initialized && !published && LcdTransmit_State() != LCD_TX_FAULT;
}

bool LcdRender_Present(const LcdRenderPage *page)
{
    if (!page || !page->paint || (page->text_layer_count && !page->text_layers) ||
        !LcdRender_CanPresent()) return false;

    const LcdRenderWorkspace *work = &page->workspace;
    if (work->field_count && (!work->history || !work->windows || !work->costs)) return false;
    if (page->fields && !work->field_count) return false;

    /* 此时上一帧已交出所有块，才可切换窗口表。最后一块在途的像素独立保存在 DMA 缓冲。 */
    windows = work->field_count ? work->windows : &static_page_window;
    window_index = window_count = 0;
    if (active_page != page || force_full || canvas.fg != page->fg || canvas.bg != page->bg) {
        for (unsigned i = 0; i < work->field_count; ++i) work->history[i].valid = false;
        add_damage(screen);
    }
    active_page = page;
    force_full = false;
    canvas.fg = page->fg;
    canvas.bg = page->bg;
    collecting = work;
    if (page->fields) page->fields();
    collecting = NULL;

    /* 结算本次可见字段，同时为下次登记清除 seen；消失的字段仅擦除旧位置。 */
    for (unsigned i = 0; i < work->field_count; ++i) {
        LcdRenderFieldState *field = &work->history[i];
        if (field->valid && !field->seen) add_damage(field->rect);
        field->valid = field->seen;
        field->seen = false;
    }
    if (!window_count) return true;

    LcdRender_ResetTints();
    if (page->palette) page->palette();
    merge_damage(page);
    uint32_t pixels = 0;
    for (unsigned i = 0; i < window_count; ++i) {
        clip = windows[i];
        paint_rect(clip.x, clip.y, clip.w, clip.h, ERASE);
        page->paint();
        pixels += (uint32_t)windows[i].w * windows[i].h;
    }
    LcdRender_ClearClip();
    return publish_frame(pixels);
}

/* 展开一个水平交集，输出 RGB565 高字节在前。dst 对应屏幕列 origin。 */
static void expand_span(uint8_t *dst, const uint8_t *bits, unsigned origin,
                        unsigned left, unsigned right, uint16_t fg, uint16_t bg)
{
    dst += 2u * (left - origin);
    for (unsigned x = left; x < right; ++x) {
        uint16_t rgb = (bits[x / 8] & (0x80u >> (x % 8))) ? fg : bg;
        *dst++ = (uint8_t)(rgb >> 8);
        *dst++ = (uint8_t)rgb;
    }
}

/* 同一行先展开默认色，再按登记顺序覆盖相交色区，后者具有更高优先级。 */
static void expand_row(uint8_t *dst, LcdRect block, unsigned y)
{
    const uint8_t *bits = canvas.bits[y];
    unsigned right = block.x + block.w;
    expand_span(dst, bits, block.x, block.x, right, canvas.fg, canvas.bg);
    for (unsigned i = 0; i < canvas.tint_count; ++i) {
        const Tint *t = &canvas.tints[i];
        LcdRect r = t->rect;
        if (y < r.y || y >= (unsigned)r.y + r.h) continue;
        unsigned left = block.x > r.x ? block.x : r.x;
        unsigned end = r.x + r.w;
        if (end > right) end = right;
        if (left < end) expand_span(dst, bits, block.x, left, end, t->fg, t->bg);
    }
}

/* 发送层归还缓冲后，一次填满当前矩形能装入的完整行。 */
static bool prepare_block(void)
{
    LcdRect block = windows[window_index];
    unsigned row_bytes = 2u * block.w;
    unsigned max_rows = LCD_TX_CAPACITY / row_bytes;
    if (block.h > max_rows) block.h = (uint16_t)max_rows;

    uint32_t start = LcdTransmit_Cycles();
    uint8_t *dst = LcdTransmit_Buffer();
    if (!dst) return false;
    for (unsigned row = 0; row < block.h; ++row) {
        expand_row(dst, block, block.y + row);
        dst += row_bytes;
    }
    stats.convert_cycles += LcdTransmit_Cycles() - start;
    stats.convert_pixels += (uint32_t)block.w * block.h;
    prepared_block = block;
    return true;
}

/* 先发布在途块及下一窗口，再放行 DMA。极短窗口允许在 Send 返回前完成。 */
static bool send_prepared_block(void)
{
    LcdRect block = prepared_block;
    prepared_block.w = 0;
    LcdRect *remaining = &windows[window_index];
    remaining->y += block.h;
    remaining->h -= block.h;
    if (!remaining->h) ++window_index;
    wire_pixels = (uint32_t)block.w * block.h;
    last_block_on_wire = window_index == window_count;
    published = !last_block_on_wire;
    return LcdTransmit_Send(block);
}

/* DMA TC 归还缓冲后，为已发布的窗口展开下一块。 */
static void buffer_free_irq(void)
{
    if (!published) return;
    prepare_block();
}

/* 同级 DMA TC 回调已返回。若主循环还在画或准备首块，只结算上一块。 */
static void wire_done_irq(void)
{
    stats.pending_pixels -= wire_pixels;
    if (last_block_on_wire) ++stats.frames;
    if (published) send_prepared_block();
}

/* 主循环交接一帧。上一帧末块可能处于 DMA 正在读、等待 EOT 或已经空闲。
 * 仅保护发布步骤，整块转换和窗口头发送均允许 TIM6 抢占。 */
static bool publish_frame(uint32_t pixels)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    LcdTxState state = LcdTransmit_State();
    if (state != LCD_TX_FAULT) {
        stats.pending_pixels += pixels;
        if (state == LCD_TX_DMA) published = true;  /* 下一次 TC 负责首块。 */
    }
    __set_PRIMASK(mask);
    if (state == LCD_TX_FAULT) return false;
    if (state == LCD_TX_DMA) return true;

    /* 缓冲已空闲，主循环独占首块。上一帧的 EOT 可以在展开期间安全结算。 */
    if (!prepare_block()) return false;
    __disable_irq();
    state = LcdTransmit_State();
    published = state != LCD_TX_FAULT;
    __set_PRIMASK(mask);
    if (state == LCD_TX_IDLE) return send_prepared_block();
    return state == LCD_TX_DRAINING;  /* EOT 接力发送已备好的首块。 */
}

LcdRenderStats LcdRender_GetStats(void)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    LcdRenderStats snapshot = stats;
    __set_PRIMASK(mask);
    return snapshot;
}
