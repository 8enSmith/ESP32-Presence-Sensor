#include "ssd1306.h"

#include <string.h>

#include "driver/i2c_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"

#include "font5x7.h"

#define SSD1306_I2C_FREQ_HZ 400000
#define SSD1306_ADDR_DEFAULT 0x3C
#define SSD1306_ADDR_ALT 0x3D
#define SSD1306_PROBE_TIMEOUT_MS 100

static const char *TAG = "ssd1306";

static esp_lcd_panel_handle_t s_panel;
static uint8_t s_framebuffer[SSD1306_WIDTH * SSD1306_HEIGHT / 8];

static void set_pixel(int x, int y, bool value) {
    if (x < 0 || x >= SSD1306_WIDTH || y < 0 || y >= SSD1306_HEIGHT) {
        return;
    }
    uint8_t *byte = &s_framebuffer[(y / 8) * SSD1306_WIDTH + x];
    const uint8_t mask = (uint8_t) (1u << (y % 8));
    *byte = value ? (*byte | mask) : (uint8_t) (*byte & ~mask);
}

static void draw_glyph(int x, int y, const uint8_t *glyph, bool invert) {
    for (int col = 0; col < FONT5X7_WIDTH; col++) {
        for (int row = 0; row < FONT5X7_HEIGHT; row++) {
            if ((glyph[col] >> row) & 0x01u) {
                set_pixel(x + col, y + row, !invert);
            }
        }
    }
}

esp_err_t ssd1306_init(gpio_num_t sda_pin, gpio_num_t scl_pin) {
    const i2c_master_bus_config_t bus_config = {
        .i2c_port = -1,
        .sda_io_num = sda_pin,
        .scl_io_num = scl_pin,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags = {
            .enable_internal_pullup = true,
        },
    };
    i2c_master_bus_handle_t bus = NULL;
    esp_err_t err = i2c_new_master_bus(&bus_config, &bus);
    if (err != ESP_OK) {
        return err;
    }

    uint16_t address = SSD1306_ADDR_DEFAULT;
    if (i2c_master_probe(bus, address, SSD1306_PROBE_TIMEOUT_MS) != ESP_OK) {
        if (i2c_master_probe(bus, SSD1306_ADDR_ALT, SSD1306_PROBE_TIMEOUT_MS) == ESP_OK) {
            address = SSD1306_ADDR_ALT;
        } else {
            i2c_del_master_bus(bus);
            return ESP_ERR_NOT_FOUND;
        }
    }

    esp_lcd_panel_io_handle_t io = NULL;
    const esp_lcd_panel_io_i2c_config_t io_config = {
        .dev_addr = address,
        .scl_speed_hz = SSD1306_I2C_FREQ_HZ,
        .control_phase_bytes = 1,
        .dc_bit_offset = 6,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    err = esp_lcd_new_panel_io_i2c(bus, &io_config, &io);
    if (err != ESP_OK) {
        i2c_del_master_bus(bus);
        return err;
    }

    esp_lcd_panel_handle_t panel = NULL;
    const esp_lcd_panel_dev_config_t panel_config = {
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 1,
        .reset_gpio_num = GPIO_NUM_NC,
    };
    err = esp_lcd_new_panel_ssd1306(io, &panel_config, &panel);
    if (err != ESP_OK) {
        esp_lcd_panel_io_del(io);
        i2c_del_master_bus(bus);
        return err;
    }

    err = esp_lcd_panel_init(panel);
    if (err != ESP_OK) {
        esp_lcd_panel_del(panel);
        esp_lcd_panel_io_del(io);
        i2c_del_master_bus(bus);
        return err;
    }
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel, true, true));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));

    memset(s_framebuffer, 0, sizeof(s_framebuffer));
    s_panel = panel;
    ESP_LOGI(TAG, "online at 0x%02X", address);
    return ESP_OK;
}

bool ssd1306_ready(void) {
    return s_panel != NULL;
}

void ssd1306_clear(void) {
    memset(s_framebuffer, 0, sizeof(s_framebuffer));
}

void ssd1306_fill(int x0, int y0, int x1, int y1, bool value) {
    if (x0 > x1) {
        const int tmp = x0;
        x0 = x1;
        x1 = tmp;
    }
    if (y0 > y1) {
        const int tmp = y0;
        y0 = y1;
        y1 = tmp;
    }
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            set_pixel(x, y, value);
        }
    }
}

void ssd1306_text(int x, int y, const char *text) {
    for (const char *p = text; *p != '\0'; p++, x += FONT5X7_WIDTH + 1) {
        if (x >= SSD1306_WIDTH) {
            break;
        }
        const uint8_t code = (uint8_t) *p;
        if (code < FONT5X7_FIRST || code > FONT5X7_LAST) {
            continue;
        }
        draw_glyph(x, y, font5x7_glyphs[code - FONT5X7_FIRST], false);
    }
}

void ssd1306_text_inverted(int x, int y, const char *text) {
    for (const char *p = text; *p != '\0'; p++, x += FONT5X7_WIDTH + 1) {
        if (x >= SSD1306_WIDTH) {
            break;
        }
        const uint8_t code = (uint8_t) *p;
        if (code < FONT5X7_FIRST || code > FONT5X7_LAST) {
            continue;
        }
        draw_glyph(x, y, font5x7_glyphs[code - FONT5X7_FIRST], true);
    }
}

void ssd1306_flush(void) {
    if (s_panel == NULL) {
        return;
    }
    ESP_ERROR_CHECK(
        esp_lcd_panel_draw_bitmap(s_panel, 0, 0, SSD1306_WIDTH, SSD1306_HEIGHT, s_framebuffer));
}