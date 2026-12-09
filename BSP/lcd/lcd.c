/**
 * 代码结构
 * 屏幕外设初始化
 * app层调用的绘图写字函数，数据变脏才将绘图的信息放在1bpp画布
 * 运行找矩形的算法，决定哪些区域需要刷新，计算出刷新区域的坐标和大小
 * 将1bpp画布结合配色表，转换成16位RGB565数据，放在DMA缓冲区
 * 调用DMA发送函数，将数据通过SPI发送到屏幕
 * 
 */

#include "lcd.h"

/* 缓冲区 */
static uint8_t onebppCanva[LCD_HEIGHT][(LCD_WIDTH + 7u) / 8u]; //1bpp画布，按行存储，行末补齐到字节边界

/* SPI1 TX：35 KiB 可存 64 行横屏 RGB565。填入有效数据后再发送；
 * 若启用 D-Cache，提交前清理对应缓存行，DMA 读完前不要覆写。 */
static uint8_t lcd_tx_buffer[35u * 1024u]
    __attribute__((section(".dma_buffer.lcd_tx"), aligned(32), used));

/* 发送相关全局变量 */
//发送矩形相关
static LcdRect rects[LCD_REGION_COUNT];//本轮全部的发送矩形
static uint8_t rect_count;//发送矩形的数量
static uint8_t rect_index;//当前处理的发送矩形索引

static uint16_t rows_done;//当前矩形已发送的行数，竖屏最多280行
static LcdRect current_block;//这个发送矩形中，本次DMA能装下的那一块

static bool refresh_pending;

static volatile LcdTxStatus tx_state = LCD_SPI_TX_IDLE;//初始发送空闲状态

static const uint16_t LCD_BLOCK_OVERHEAD = 90;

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
void LCD_ShowChar(uint16_t x, uint16_t y, char c,uint8_t size_y)
{
    //检查坐标是否在屏幕范围内，如果不在则直接返回
    uint8_t size_x = size_y / 2u;
    if (x > LCD_WIDTH - size_x || y > LCD_HEIGHT - size_y) return;      
    //检查字符是否在可显示范围内，如果不在则替换为问号
    if(c < ' ' || c > '~') c = '?';
    
    //根据字符编码获取字模数据
    uint16_t index = (c - ' ');
    const uint8_t *glyph;

    switch (size_y){
        case 12:glyph = ascii_1206[index];break;
        case 16:glyph = ascii_1608[index];break;
        case 24:glyph = ascii_2412[index];break;
        case 32:glyph = ascii_3216[index];break;
        default: return;
    }

    uint8_t glyph_RowBytes = (size_x + 7u) / 8u; //字模每行的字节数，字模每行会补齐到8的倍数，即一行12位会补齐到16位（2字节）
    uint8_t StartByte_index = x / 8u; //画布起始字节下标
    uint8_t StartByte_offset = x % 8u; //画布起始字节偏移
    uint16_t canva_RowBytes = (StartByte_offset + size_x + 7u) / 8u;//计算画布每行的字节数

    uint32_t glyphMask = (1u << size_x) - 1u;//字模覆盖掩码
    uint32_t canvaMask = glyphMask << StartByte_offset;//画布覆盖掩码

    for(uint16_t rowIndex = 0; rowIndex < size_y; ++rowIndex)
    {
        const uint8_t *rowValue_Start = &glyph[rowIndex * glyph_RowBytes];
        uint32_t rowValue = rowValue_Start[0];
        if(glyph_RowBytes == 2u) rowValue = rowValue | (rowValue_Start[1] << 8);
        //去掉补齐位,左移与画布对齐
        rowValue = (rowValue & glyphMask) << StartByte_offset;
        
        for(uint8_t byteIndex = 0; byteIndex < canva_RowBytes; ++byteIndex)
        {
            //右移位数           
            uint8_t shift = byteIndex * 8u;
            uint8_t currentByteMask = (canvaMask >> shift) & 0xFFu;
            uint8_t currentByteValue = (rowValue >> shift) & 0xFFu;

            onebppCanva[y+rowIndex][StartByte_index + byteIndex] = 
            (onebppCanva[y+rowIndex][StartByte_index + byteIndex] & ~currentByteMask) | (currentByteValue & currentByteMask);
        }
    }
}

/**
 * 显示字符串
 */
void LCD_ShowString(LcdShowStr *showstr)
{
    //安全检查
    if(showstr->ColorRegion_index >= lcd_region_count) return;
    if(showstr->len == 0u || showstr->len > LCD_WIDTH / 6u) return;
    if(showstr->x >= LCD_WIDTH || showstr->y >= LCD_HEIGHT) return;
    if(showstr->str == NULL) return;

    LcdColorRegion *region = &color_region[showstr->ColorRegion_index];
    //判断数据是否脏
    if(region->done_flag 
        && strncmp(showstr->str, showstr->str_last, showstr->len) == 0
        && showstr->Fcolor == region->color[0]
        && showstr->Bcolor == region->color[1]){
        return;
    }
    //检查字体高度是否合法
    if (showstr->size_y != 12u && showstr->size_y != 16u &&
        showstr->size_y != 24u && showstr->size_y != 32u) {
        return;
    }

    uint8_t size_x = showstr->size_y / 2u;
    size_t text_len = strnlen(showstr->str, showstr->len);
    //按预留字位绘制，短字符串的尾部补空格
    for(uint16_t i = 0; i < showstr->len; ++i)
    {
        char c = ' ';
        if(i < text_len) c = showstr->str[i];
        LCD_ShowChar(showstr->x + i * size_x, showstr->y, c, showstr->size_y);
    }
    memcpy(showstr->str_last, showstr->str, text_len);
    showstr->str_last[text_len] = '\0';

    //更新配色表
    region->done_flag = 1; //标记该配色区域已刷新   
    region->dity_flag = 1; //标记该配色区域为脏
    //配色曲大小
    region->x = showstr->x;
    region->y = showstr->y;
    region->width = showstr->len * size_x;
    region->height = showstr->size_y;
    //配色信息
    region->color_last[0] = region->color[0];
    region->color_last[1] = region->color[1];
    region->color[0] = showstr->Fcolor;
    region->color[1] = showstr->Bcolor;
}
/**
 * 显示整数
 */
void LCD_ShowIntNum(LcdShowInt *showint)
{
    if(showint->ColorRegion_index >= lcd_region_count) return;
    if(showint->len == 0u || showint->len > LCD_WIDTH / 6u) return;
    if(showint->x >= LCD_WIDTH || showint->y >= LCD_HEIGHT) return;

    LcdColorRegion *region = &color_region[showint->ColorRegion_index];
    //判断数据是否脏
     if (region->done_flag 
        && showint->value == showint->value_last
        && showint->Fcolor == region->color[0]
        && showint->Bcolor == region->color[1]) {
        return;
    }
    //检查字体高度是否合法
    if(showint->size_y != 12 && 
        showint->size_y != 16 &&
        showint->size_y != 24 && 
        showint->size_y != 32)
        return;

    uint8_t size_x = showint->size_y / 2u;
    //将整数转换为字符串
    char buf[6];
    uint16_t text_len = snprintf(buf, sizeof(buf), "%u", showint->value);
    if(text_len < 0) return;

    //短数字补空格，数字放不下时整栏显示横线
    for(uint16_t i = 0; i < showint->len; ++i)
    {
        char c = ' ';
        if(text_len > showint->len) c = '-';
        else if(i < text_len) c = buf[i];
        LCD_ShowChar(showint->x + i * size_x, showint->y, c, showint->size_y);
    }

    showint->value_last = showint->value;
   
    //更新配色表
    region->done_flag = 1; //标记该配色区域已刷新
    region->dity_flag = 1; //标记该配色区域为脏
    //配色区大小
    region->x = showint->x;
    region->y = showint->y;
    region->width = size_x * showint->len;
    region->height = showint->size_y;
    //配色信息
    region->color_last[0] = region->color[0];
    region->color_last[1] = region->color[1];
    region->color[0] = showint->Fcolor;
    region->color[1] = showint->Bcolor;
}
/**
 * 显示浮点数
 */
void LCD_ShowFloatNum(LcdShowFloat *showfloat)
{
    if(showfloat->ColorRegion_index >= lcd_region_count) return;
    if(showfloat->len == 0u || showfloat->len > LCD_WIDTH / 6u) return;
    if(showfloat->x >= LCD_WIDTH || showfloat->y >= LCD_HEIGHT) return;

    LcdColorRegion *region = &color_region[showfloat->ColorRegion_index];
    //判断数据是否脏
    if (region->done_flag 
        && memcmp(&showfloat->value, &showfloat->value_last, sizeof(float)) == 0
        && showfloat->Fcolor == region->color[0] 
        && showfloat->Bcolor == region->color[1]) {
        return;
    }

    //检查字体高度是否合法
    if(showfloat->size_y != 12 && 
        showfloat->size_y != 16 &&
        showfloat->size_y != 24 && 
        showfloat->size_y != 32)
        return;

    uint8_t size_x = showfloat->size_y / 2u;
    
    char buf[showfloat->len + 1u]; //最多一行字符，另留结束符
    int text_len = snprintf(buf, showfloat->len + 1u, "%.*f", showfloat->precision, showfloat->value);
    if(text_len < 0) return;

    //短数字补空格，数字放不下时整栏显示横线
    for(uint16_t i = 0; i < showfloat->len; ++i)
    {
        char c = ' ';
        if(text_len > showfloat->len) c = '-';
        else if(i < text_len) c = buf[i];
        LCD_ShowChar(showfloat->x + i * size_x, showfloat->y, c, showfloat->size_y);
    }

    showfloat->value_last = showfloat->value;

    //更新配色表
    region->done_flag = 1;//标记该配色区域是否刷新过
    region->dity_flag = 1; //标记该配色区域为脏
    //配色区大小
    region->x = showfloat->x;
    region->y = showfloat->y;
    region->width = size_x * showfloat->len;
    region->height = showfloat->size_y;
    //配色信息
    region->color_last[0] = region->color[0];
    region->color_last[1] = region->color[1];
    region->color[0] = showfloat->Fcolor;
    region->color[1] = showfloat->Bcolor;
}


/**
 * 合并两个矩形区域，返回包含两个矩形的最小矩形
 */
static LcdRect LCD_UnionRect(LcdRect a, LcdRect b)
{
    uint16_t left = (a.x < b.x) ? a.x : b.x;

    uint16_t top = (a.y < b.y) ? a.y : b.y;

    uint16_t right_a = a.x + a.width;
    uint16_t right_b = b.x + b.width;
    uint16_t right = (right_a > right_b) ? right_a : right_b;

    uint16_t bottom_a = a.y + a.height;
    uint16_t bottom_b = b.y + b.height;
    uint16_t bottom = (bottom_a > bottom_b) ? bottom_a : bottom_b;

    return (LcdRect){
        .x = left,
        .y = top,
        .width = right - left,
        .height = bottom - top
    };
}

/**
 * 估算发送代价
 */
static uint32_t LCD_RectCost(LcdRect rect)
{
    uint16_t row_bytes = rect.width * 2u;
    uint16_t max_rows = sizeof(lcd_tx_buffer) / row_bytes;
    uint16_t blocks_count = (rect.height + max_rows - 1) / max_rows;
    
    return row_bytes * rect.height + blocks_count * LCD_BLOCK_OVERHEAD;
}


/**
 * 将多个配色区域构建为矩形发送窗口
 */
void LCD_FindBestRect(void)
{
    rect_count = 0;
    rect_index = 0;
    rows_done = 0;

    for(uint16_t i = 0; i < lcd_region_count; ++i) 
    {
        LcdColorRegion *region = &color_region[i];
        
        if(!region->dity_flag) continue;
        region->dity_flag = false;

        // 跳过无效的区域
        if (region->width == 0u || region->height == 0u ||
            region->x >= LCD_WIDTH || region->y >= LCD_HEIGHT) {
            continue;
        }

        LcdRect rect = {
            .x = region->x,
            .y = region->y,
            .width = region->width,
            .height = region->height
        };
        
        //裁剪，确保矩形不会超出屏幕边界
        uint16_t max_width  = LCD_WIDTH  - rect.x;
        uint16_t max_height = LCD_HEIGHT - rect.y;
        if (rect.width  > max_width)  rect.width  = max_width;
        if (rect.height > max_height) rect.height = max_height;

        rects[rect_count++] = rect;
    }

    //贪心算法，合并矩形
    while (rect_count > 1u)
    {
        uint32_t best_saving = 0;
        uint16_t best_a = 0;
        uint16_t best_b = 0;
        LcdRect best_rect = {0};

        for (uint16_t a = 0; a < rect_count; ++a) {
            for (uint16_t b = a + 1u; b < rect_count; ++b) {
                LcdRect merged = LCD_UnionRect(rects[a], rects[b]);

                uint32_t separate_cost = LCD_RectCost(rects[a])
                                        + LCD_RectCost(rects[b]);
                uint32_t merged_cost = LCD_RectCost(merged);

                // 先比较再做减法，避免无符号数下溢。
                if (merged_cost < separate_cost) {
                    uint32_t saving = separate_cost - merged_cost;

                    if (saving > best_saving) {
                        best_saving = saving;
                        best_a = a;
                        best_b = b;
                        best_rect = merged;
                    }
                }
            }
        }

        if (best_saving == 0u) break;

        rects[best_a] = best_rect;
        // 删除 best_b：用最后一个窗口填补它的位置。
        --rect_count;
        rects[best_b] = rects[rect_count];
    }
}

/**
 * 展开一行
 */
static void LCD_ExpandRow(uint8_t *dst, uint16_t x, uint16_t y, uint16_t width, uint16_t fg, uint16_t bg) 
{
    for (uint16_t i = 0; i < width; ++i) 
    {
        uint16_t px = x + i;

        uint8_t canvas_byte = onebppCanva[y][px / 8u];
        uint8_t bit = (canvas_byte >> (px % 8u)) & 0x01u;

        uint16_t rgb = bit ? fg : bg;

        *dst++ = (rgb >> 8u) & 0xFFu;
        *dst++ = rgb & 0xFFu;
    }
}

/**
 * 展开发送矩形的一块，如果该发送矩形大于DMA缓冲区可容纳的大小，则分块发送，将其内容填充到DMA传输缓冲区
 */
static void LCD_ExpandRect(LcdRect *rect)
{
    // 根据发送矩形的宽度，算出35KB的发送缓冲区可以放下几行
    uint16_t row_bytes = rect->width * 2u;
    uint16_t max_rows = (uint16_t)(sizeof(lcd_tx_buffer) / row_bytes);
    uint16_t remaining = rect->height - rows_done;//剩余未发送的行数

    // 当前发送块的坐标和尺寸
    current_block = (LcdRect){
        .x = rect->x,
        .y = rect->y + rows_done,
        .width = rect->width,
        .height = (remaining < max_rows) ? remaining : max_rows
    };
    uint16_t block_right = current_block.x + current_block.width;
    uint16_t block_bottom = current_block.y + current_block.height;
    uint16_t block_bytes = row_bytes * current_block.height;

    // 清空当前块的传输缓冲区，默认为黑色0x0000
    memset(lcd_tx_buffer, 0, block_bytes);

    // 遍历每个缓冲区,对当前块配色
    for(uint16_t i=0; i < lcd_region_count; ++i)
    {
        const LcdColorRegion *region = &color_region[i];
        if (!region->done_flag) continue;
        //当前配色区尺寸
        uint16_t region_left = region->x;
        uint16_t region_top = region->y;
        uint16_t region_right = region->x + region->width;
        uint16_t region_bottom = region->y + region->height;

        // 计算当前块与配色区的交集
        uint16_t intersect_left = (current_block.x > region_left) ? current_block.x : region_left;
        uint16_t intersect_top = (current_block.y > region_top) ? current_block.y : region_top;
        uint16_t intersect_right = (block_right < region_right) ? block_right : region_right;
        uint16_t intersect_bottom = (block_bottom < region_bottom) ? block_bottom : region_bottom;
        // 如果交集为空，跳过
        if (intersect_left >= intersect_right || intersect_top >= intersect_bottom) continue;

        // 计算交集的行宽
        uint16_t intersectRow_width = intersect_right - intersect_left;
        
        // 交集左上角在DMA缓冲区中的字节偏移
        uint16_t offset = (intersect_top - current_block.y) * row_bytes + (intersect_left - current_block.x) * 2u;

        for (uint16_t y = intersect_top; y < intersect_bottom; ++y)
        {
            LCD_ExpandRow(&lcd_tx_buffer[offset], intersect_left, y, intersectRow_width, region->color[0], region->color[1]);
            offset += row_bytes;
        }
    }
}


/**
 * 发送LCD传输的头部信息
 */
HAL_StatusTypeDef LCD_txHeader(uint16_t x, uint16_t y, uint16_t width, uint16_t height)
{
    uint8_t column[4] = { (x >> 8) & 0xFF, x & 0xFF, ((x + width - 1) >> 8) & 0xFF, (x + width - 1) & 0xFF };
    uint8_t row[4] = { (y >> 8) & 0xFF, y & 0xFF, ((y + height - 1) >> 8) & 0xFF, (y + height - 1) & 0xFF };
    
    LCD_CS_enable();

    LCD_DC_cmd();
    if(HAL_SPI_Transmit(&hspi1, (uint8_t[]){0x2A}, 1, 1u) != HAL_OK) return HAL_ERROR;
    LCD_DC_data();
    if(HAL_SPI_Transmit(&hspi1, column, 4, 1u) != HAL_OK) return HAL_ERROR;
    LCD_DC_cmd();
    if(HAL_SPI_Transmit(&hspi1, (uint8_t[]){0x2B}, 1, 1u) != HAL_OK) return HAL_ERROR;
    LCD_DC_data();
    if(HAL_SPI_Transmit(&hspi1, row, 4, 1u) != HAL_OK) return HAL_ERROR;
    LCD_DC_cmd();
    if(HAL_SPI_Transmit(&hspi1, (uint8_t[]){0x2C}, 1, 1u) != HAL_OK) return HAL_ERROR; // 发送内存写入命令
    LCD_DC_data();
    return HAL_OK;
}

/**
 * 启动LCD DMA传输
 */
void LCD_txStart(void)
{
    uint16_t bytes = (uint16_t)(current_block.width * current_block.height * 2u);

    if(LCD_txHeader(current_block.x + ((USE_dirction >= 2) ? 20u : 0u), 
            current_block.y + ((USE_dirction < 2) ? 20u : 0u),
            current_block.width,
            current_block.height) != HAL_OK) 
            {
                LCD_CS_disable();
                tx_state = LCD_SPI_TX_SKIPPED;
                return;
            }

    tx_state = LCD_SPI_TX_BUSY;
    if(HAL_SPI_Transmit_DMA(&hspi1, lcd_tx_buffer, bytes) != HAL_OK)
        {
            LCD_CS_disable();
            tx_state = LCD_SPI_TX_SKIPPED;
        }
    
}



/**
 * 1bpp画布绘制完成之后，调用此函数将画布内容刷新到屏幕上
 */
void LCD_updata()
{   
    if(tx_state != LCD_SPI_TX_IDLE) return;

    LCD_FindBestRect();

    if(rect_count == 0u) return;

    tx_state = LCD_SPI_TX_READY;
}


/*
 * LCD发送状态机，循环检查
 */
void LCD_CheckLoop()
{
    switch(tx_state)
    {
        case LCD_SPI_TX_IDLE:
            break;

        case LCD_SPI_TX_READY:
            LCD_ExpandRect(&rects[rect_index]);
            LCD_txStart();
            break;

        case LCD_SPI_TX_BUSY:
            break;

        case LCD_SPI_TX_SKIPPED:
        case LCD_SPI_TX_DONE:
            rows_done += current_block.height;
            // 检查当前矩形是否传输完成
            if (rows_done == rects[rect_index].height) 
            {
                ++rect_index;
                rows_done = 0;
            }
            // 检查是否还有未传输的矩形
            if (rect_index < rect_count) tx_state = LCD_SPI_TX_READY;
            else tx_state = LCD_SPI_TX_IDLE;
       
            break;

        case LCD_SPI_TX_CLEARING:
        case LCD_SPI_TX_ERROR:
            break;        
    }
}


/**
 * 清空屏幕
 */
bool LCD_Clear(void)
{
    //先接管SPI，旧DMA停止后再切换DC和CS。这里由主循环调用。
    LcdTxStatus previous = tx_state;
    tx_state = LCD_SPI_TX_CLEARING;
    if(previous == LCD_SPI_TX_BUSY || previous == LCD_SPI_TX_ERROR)
    {
        if(HAL_SPI_Abort(&hspi1) != HAL_OK)
        {
            tx_state = LCD_SPI_TX_ERROR;
            return false;
        }
    }
    LCD_CS_disable();

    //清空1bpp画布
    memset(onebppCanva, 0, sizeof(onebppCanva));
    // 所有配色区域标记为未刷新
    for (uint8_t i = 0; i < lcd_region_count; ++i) {
        color_region[i].done_flag = 0;
        color_region[i].dity_flag = 0;
    }
    rect_count = 0;
    rect_index = 0;
    rows_done = 0;

    //传输全屏幕黑色
    static uint8_t black_row[LCD_WIDTH * 2u];
    uint16_t x = (USE_dirction >= 2) ? 20u : 0u;
    uint16_t y = (USE_dirction < 2) ? 20u : 0u;
    HAL_StatusTypeDef status = LCD_txHeader(x, y, LCD_WIDTH, LCD_HEIGHT);
    for (uint16_t i = 0; i < LCD_HEIGHT && status == HAL_OK; ++i) {
        status = HAL_SPI_Transmit(&hspi1, black_row, sizeof(black_row), 10u);
    }
    LCD_CS_disable();
    
    tx_state = (status == HAL_OK) ? LCD_SPI_TX_IDLE : LCD_SPI_TX_ERROR;
    return status == HAL_OK;
}


void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if(hspi == &hspi1 && tx_state == LCD_SPI_TX_BUSY)
    {
        LCD_CS_disable();
        tx_state = LCD_SPI_TX_DONE;
    }
}

//传输中途报错，释放片选，主循环跳过当前块后继续发送
void HAL_SPI_ErrorCallback(SPI_HandleTypeDef *hspi)
{
    if(hspi == &hspi1 && tx_state == LCD_SPI_TX_BUSY)
    {
        LCD_CS_disable();
        tx_state = LCD_SPI_TX_SKIPPED;
    }
}
