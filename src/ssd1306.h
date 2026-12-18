#pragma once

#include <stdbool.h>

#include "driver/gpio.h"
#include "esp_err.h"

#define SSD1306_WIDTH 128
#define SSD1306_HEIGHT 64

esp_err_t ssd1306_init(gpio_num_t sda_pin, gpio_num_t scl_pin);
bool ssd1306_ready(void);
void ssd1306_clear(void);
void ssd1306_fill(int x0, int y0, int x1, int y1, bool value);
void ssd1306_text(int x, int y, const char *text);
void ssd1306_text_inverted(int x, int y, const char *text);
void ssd1306_flush(void);