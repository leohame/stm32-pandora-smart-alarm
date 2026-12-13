#ifndef LCD_ST7789_H
#define LCD_ST7789_H

#include <stdint.h>
#include <stdbool.h>

#define LCD_WIDTH   240U
#define LCD_HEIGHT  240U

/* RGB565 Color Palette */
#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8U) << 8) | (((g) & 0xFCU) << 3) | (((b) & 0xF8U) >> 3)))

#define COL_BLACK       0x0000U
#define COL_WHITE       0xFFFFU
#define COL_NAVY        RGB565(12, 18, 36)
#define COL_CARD        RGB565(22, 33, 62)
#define COL_CARD_HI     RGB565(36, 54, 98)
#define COL_BORDER      RGB565(56, 82, 138)
#define COL_CYAN        RGB565(56, 217, 255)
#define COL_BLUE        RGB565(45, 130, 255)
#define COL_GREEN       RGB565(46, 229, 132)
#define COL_YELLOW      RGB565(255, 204, 51)
#define COL_ORANGE      RGB565(255, 136, 34)
#define COL_RED         RGB565(255, 68, 85)
#define COL_DARK_RED    RGB565(90, 12, 22)
#define COL_GRAY        RGB565(138, 154, 184)
#define COL_DARK_GRAY   RGB565(50, 62, 86)

typedef enum {
    ARROW_UP = 0,
    ARROW_DOWN,
    ARROW_LEFT,
    ARROW_RIGHT
} LCD_ArrowDir;

void LCD_Init(void);
void LCD_Backlight(bool on);
void LCD_FillScreen(uint16_t color);
void LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void LCD_DrawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void LCD_DrawHLine(uint16_t x, uint16_t y, uint16_t w, uint16_t color);
void LCD_DrawVLine(uint16_t x, uint16_t y, uint16_t h, uint16_t color);
void LCD_FillCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color);
void LCD_DrawCircle(int16_t cx, int16_t cy, int16_t r, uint16_t color);

void LCD_DrawChar(uint16_t x, uint16_t y, char ch, uint16_t fg, uint16_t bg, uint8_t scale);
void LCD_DrawString(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg, uint8_t scale);
void LCD_DrawStringCentered(uint16_t y, const char *str, uint16_t fg, uint16_t bg, uint8_t scale);
void LCD_DrawTextUtf8(uint16_t x, uint16_t y, const char *utf8, uint16_t fg, uint16_t bg, uint8_t cn_size);
void LCD_DrawTextUtf8Centered(uint16_t y, const char *utf8, uint16_t fg, uint16_t bg, uint8_t cn_size);

void LCD_DrawArrow(uint16_t cx, uint16_t cy, uint16_t size, LCD_ArrowDir dir, uint16_t fg, uint16_t bg);
void LCD_DrawProgressBar(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint8_t pct, uint16_t fg, uint16_t bg, uint16_t border);

#endif /* LCD_ST7789_H */
