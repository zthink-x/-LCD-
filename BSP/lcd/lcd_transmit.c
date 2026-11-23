/* ST7789V2 的复位、窗口协议与 SPI1 TX DMA。DMA TC 归还缓冲，SPI EOT 归还总线。 */
#include "lcd_transmit.h"
#include "main.h"
#include "spi.h"
#include <stddef.h>

/* 8 µs 是整组窗口头的共用预算，50 ms 是每块像素的故障时限。 */
#ifndef LCD_HEADER_TIMEOUT_US
#define LCD_HEADER_TIMEOUT_US 8u
#endif
enum { PIXEL_TIMEOUT_MS = 50 };

static uint8_t pixels[LCD_TX_CAPACITY] __attribute__((section(".dma_buffer"), aligned(32)));
_Static_assert(LCD_TX_CAPACITY >= 2u * LCD_WIDTH && LCD_TX_CAPACITY <= UINT16_MAX &&
               LCD_TX_CAPACITY % 32u == 0, "DMA buffer must fit a row, count and cache lines");

/* 两个完成中断同优先级。TIM7 超时检查与主循环可观察传输状态。 */
static void (*on_buffer_free)(void);
static void (*on_wire_done)(void);
static volatile LcdTxState state;
static LcdTransmitStats stats;
static uint32_t transfer_start_ms, window_start_cycles;
static void (*hal_dma_complete)(DMA_HandleTypeDef *);
#if defined(__CORTEX_M) && (__CORTEX_M == 7U)
static uint32_t header_budget_cycles;
#endif

/* 面板片选低有效；每个运行期窗口从首个命令一直选通至最后一个像素 EOT。 */
static void chip_select(bool selected)
{
    HAL_GPIO_WritePin(LCD_CS_GPIO_Port, LCD_CS_Pin, selected ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

/* D/C 低为命令，高为参数或像素。 */
static void data_mode(bool data)
{
    HAL_GPIO_WritePin(LCD_DC_GPIO_Port, LCD_DC_Pin, data ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/* 故障时释放总线，保持缓冲内容，防止迟到的 DMA 读到下一块数据。 */
static void fail_transfer(void)
{
    chip_select(false);
    state = LCD_TX_FAULT;
    ++stats.errors;
}

uint32_t LcdTransmit_Cycles(void)
{
#if defined(__CORTEX_M) && (__CORTEX_M == 7U)
    return DWT->CYCCNT;
#else
    return 0;
#endif
}

/* 初始化沿用板上原有的逐字节片选时序。所有等待仅发生在开机阶段。 */
static bool init_byte(bool data, uint8_t byte)
{
    data_mode(data);
    chip_select(true);
    HAL_StatusTypeDef result = HAL_SPI_Transmit(&hspi1, &byte, 1, 2);
    chip_select(false);
    return result == HAL_OK;
}

/* 顺序及寄存器值来自本模组原有的 ST7789V2 初始化序列。 */
static bool init_panel(void)
{
    static const uint8_t madctl[] = {0x00, 0xc0, 0x70, 0xa0};
    static const struct {
        uint8_t command, count, data[14];
    } setup[] = {
        {0x3a, 1, {0x05}},                         /* RGB565 */
        {0xb2, 5, {0x0c, 0x0c, 0x00, 0x33, 0x33}},
        {0xb7, 1, {0x35}}, {0xbb, 1, {0x32}},
        {0xc2, 1, {0x01}}, {0xc3, 1, {0x15}}, {0xc4, 1, {0x20}},
        {0xc6, 1, {0x0f}}, {0xd0, 2, {0xa4, 0xa1}},
        {0xe0, 14, {0xd0,0x08,0x0e,0x09,0x09,0x05,0x31,0x33,0x48,0x17,0x14,0x15,0x31,0x34}},
        {0xe1, 14, {0xd0,0x08,0x0e,0x09,0x09,0x15,0x31,0x33,0x48,0x17,0x14,0x15,0x31,0x34}},
        {0x21, 0, {0}}, {0x29, 0, {0}}             /* 反显、开显示 */
    };

    chip_select(false);
    data_mode(true);
    HAL_GPIO_WritePin(LCD_RES_GPIO_Port, LCD_RES_Pin, GPIO_PIN_RESET);
    HAL_Delay(100);
    HAL_GPIO_WritePin(LCD_RES_GPIO_Port, LCD_RES_Pin, GPIO_PIN_SET);
    HAL_Delay(100);
    HAL_GPIO_WritePin(LCD_BLK_GPIO_Port, LCD_BLK_Pin, GPIO_PIN_SET);
    HAL_Delay(100);
    if (!init_byte(false, 0x11)) return false;
    HAL_Delay(120);
    if (!init_byte(false, 0x36) || !init_byte(true, madctl[LCD_ORIENTATION])) return false;

    for (size_t i = 0; i < sizeof(setup) / sizeof(setup[0]); ++i) {
        if (!init_byte(false, setup[i].command)) return false;
        for (uint8_t j = 0; j < setup[i].count; ++j) {
            if (!init_byte(true, setup[i].data[j])) return false;
        }
    }
    data_mode(true);
    return true;
}

bool LcdTransmit_Init(void (*buffer_free)(void), void (*wire_done)(void))
{
    if (state != LCD_TX_OFF) return state != LCD_TX_FAULT;
    on_buffer_free = buffer_free;
    on_wire_done = wire_done;
#if defined(__CORTEX_M) && (__CORTEX_M == 7U)
    /* 冷启动解锁 DWT；保留已有 CYCCNT 值，以回绕安全的差值测量窗口头。 */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = 0xc5acce55u;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    if (!(DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk)) {
        fail_transfer();
        return false;
    }
    header_budget_cycles = (SystemCoreClock / 1000000u) * LCD_HEADER_TIMEOUT_US;
#endif
    if (!init_panel()) {
        fail_transfer();
        return false;
    }
    state = LCD_TX_IDLE;
    return true;
}

#if defined(__CORTEX_M) && (__CORTEX_M == 7U)
/* 等单段的 TXP 或 EOT。五段共享一次截止时间，期间允许中断抢占。 */
static bool wait_spi(SPI_TypeDef *spi, uint32_t flag, uint32_t start)
{
    for (;;) {
        uint32_t status = spi->SR;
        if (status & (SPI_FLAG_UDR | SPI_FLAG_FRE | SPI_FLAG_MODF)) return false;
        if (status & flag) return true;
        if (LcdTransmit_Cycles() - start >= header_budget_cycles) return false;
    }
}
#endif

/* 一段短包发到 EOT 后才切换 D/C，AFCNTR 在段间保持时钟电平。 */
static bool send_segment(const uint8_t *data, uint16_t size, uint32_t start)
{
#if defined(__CORTEX_M) && (__CORTEX_M == 7U)
    SPI_TypeDef *spi = hspi1.Instance;
    if (LcdTransmit_Cycles() - start >= header_budget_cycles) return false;
    MODIFY_REG(spi->CR2, SPI_CR2_TSIZE, size);
    __HAL_SPI_ENABLE(&hspi1);
    SET_BIT(spi->CR1, SPI_CR1_CSTART);
    bool ok = true;
    for (uint16_t i = 0; i < size; ++i) {
        if (!wait_spi(spi, SPI_FLAG_TXP, start)) {
            ok = false;
            break;
        }
        *(__IO uint8_t *)&spi->TXDR = data[i];
    }
    if (ok) ok = wait_spi(spi, SPI_FLAG_EOT, start);
    spi->IFCR = SPI_IFCR_EOTC | SPI_IFCR_TXTFC | SPI_IFCR_UDRC | SPI_IFCR_TIFREC | SPI_IFCR_MODFC;
    __HAL_SPI_DISABLE(&hspi1);
    return ok;
#else
    (void)start;
    return HAL_SPI_Transmit(&hspi1, data, size, 0) == HAL_OK;
#endif
}

/* CASET、RASET 的末坐标为闭区间。保持同一片选，随后以 RAMWR 启动像素流。 */
static bool open_window(LcdRect r, uint32_t start)
{
    uint16_t x = r.x, y = r.y;
#if LCD_ORIENTATION < 2
    y += 20;
#else
    x += 20;
#endif
    uint16_t right = x + r.w - 1u, bottom = y + r.h - 1u;
    const uint8_t header[] = {0x2a, x >> 8, (uint8_t)x, right >> 8, (uint8_t)right,
                              0x2b, y >> 8, (uint8_t)y, bottom >> 8, (uint8_t)bottom, 0x2c};
    static const uint8_t sizes[] = {1, 4, 1, 4, 1};
    unsigned offset = 0;
    chip_select(true);
    for (unsigned i = 0; i < sizeof(sizes); ++i) {
        data_mode((i & 1u) != 0);
        if (!send_segment(header + offset, sizes[i], start)) return false;
        offset += sizes[i];
    }
    data_mode(true);
    return true;
}

/* HAL 的 TC 处理安装 SPI EOT 中断。此时像素已进 FIFO，可以交还发送缓冲。 */
static void dma_read_done(DMA_HandleTypeDef *dma)
{
    if (state != LCD_TX_DMA) return;  /* 忽略故障后的迟到事件。 */
    hal_dma_complete(dma);  /* HAL 先使能 SPI EOT，同级 IRQ 会在本回调返回后运行。 */
    if (dma->ErrorCode || hspi1.ErrorCode) {
        fail_transfer();
        return;
    }
    __DMB();
    state = LCD_TX_DRAINING;
    if (on_buffer_free) on_buffer_free();
}

/* 在放行中断前接好 TC 回调，避免小窗口在 HAL 返回与安装回调之间发完。 */
static bool start_dma(uint16_t size)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    uint32_t start = LcdTransmit_Cycles();
    ++stats.dma_submits;
    HAL_StatusTypeDef result = HAL_SPI_Transmit_DMA(&hspi1, pixels, size);
    if (result == HAL_OK) {
        hal_dma_complete = hspi1.hdmatx->XferCpltCallback;
        hspi1.hdmatx->XferCpltCallback = dma_read_done;
        __HAL_DMA_DISABLE_IT(hspi1.hdmatx, DMA_IT_HT);
        __HAL_DMA_CLEAR_FLAG(hspi1.hdmatx, __HAL_DMA_GET_HT_FLAG_INDEX(hspi1.hdmatx));
        transfer_start_ms = HAL_GetTick();
        stats.pixel_bytes += size;
        stats.wire_bytes += size;
        state = LCD_TX_DMA;
    }
    uint32_t elapsed = LcdTransmit_Cycles() - start;
    stats.submit_cycles += elapsed;
    if (elapsed > stats.submit_max_cycles) stats.submit_max_cycles = elapsed;
    __set_PRIMASK(mask);
    return result == HAL_OK;
}

bool LcdTransmit_Send(LcdRect window)
{
    if (state != LCD_TX_IDLE || !window.w || !window.h ||
        (uint32_t)window.x + window.w > LCD_WIDTH || (uint32_t)window.y + window.h > LCD_HEIGHT) {
        return false;
    }
    uint32_t size = (uint32_t)window.w * window.h * 2u;
    if (size > sizeof(pixels)) return false;
#if defined(__DCACHE_PRESENT) && (__DCACHE_PRESENT == 1U)
    if (SCB->CCR & SCB_CCR_DC_Msk) {
        SCB_CleanDCache_by_Addr(pixels, (int32_t)((size + 31u) & ~31u));
    }
#endif
    __DMB();
    window_start_cycles = LcdTransmit_Cycles();
    if (!open_window(window, window_start_cycles)) {
        ++stats.header_errors;
        fail_transfer();
        return false;
    }
    uint32_t elapsed = LcdTransmit_Cycles() - window_start_cycles;
    stats.header_cycles += elapsed;
    if (elapsed > stats.header_max_cycles) stats.header_max_cycles = elapsed;
    stats.wire_bytes += 11;

    if (start_dma((uint16_t)size)) return true;
    fail_transfer();
    return false;
}

/* HAL 已关闭上一笔传输并恢复 READY，可以在回调内设置下一窗口。 */
void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *spi)
{
    if (spi != &hspi1 || state != LCD_TX_DRAINING) return;
    if (spi->ErrorCode) {
        fail_transfer();
        return;
    }
    chip_select(false);
    uint32_t elapsed = LcdTransmit_Cycles() - window_start_cycles;
    if (elapsed > stats.window_max_cycles) stats.window_max_cycles = elapsed;
    ++stats.windows;
    state = LCD_TX_IDLE;
    if (on_wire_done) on_wire_done();
}

void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *spi)
{
    if (spi == &hspi1 && (state == LCD_TX_DMA || state == LCD_TX_DRAINING)) fail_transfer();
}

void LcdTransmit_CheckTimeout(void)
{
    if (state != LCD_TX_DMA && state != LCD_TX_DRAINING) return;
    /* TIM7 可能被完成中断抢占，并在返回前换到下一块。锁内核对当前块与当前时间。 */
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    if ((state == LCD_TX_DMA || state == LCD_TX_DRAINING) &&
        HAL_GetTick() - transfer_start_ms >= PIXEL_TIMEOUT_MS) fail_transfer();
    __set_PRIMASK(mask);
}

LcdTxState LcdTransmit_State(void) { return state; }

uint8_t *LcdTransmit_Buffer(void)
{
    return (state == LCD_TX_IDLE || state == LCD_TX_DRAINING) ? pixels : NULL;
}

LcdTransmitStats LcdTransmit_GetStats(void)
{
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    LcdTransmitStats snapshot = stats;
    __set_PRIMASK(mask);
    return snapshot;
}
