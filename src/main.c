#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "ld2410.h"
#include "ssd1306.h"

#define PRESENCE_UART_PORT UART_NUM_1
#define PRESENCE_UART_TX_PIN 5
#define PRESENCE_UART_RX_PIN 6
#define PRESENCE_UART_BAUD 256000
#define PRESENCE_LED_PIN 2
#define PRESENCE_HEARTBEAT_MS 5000
#define PRESENCE_OLED_SDA_PIN 8
#define PRESENCE_OLED_SCL_PIN 9

static const char *TAG = "presence";

static void send_command(uint16_t command, const uint8_t *value, size_t value_len) {
    uint8_t frame[24];
    const size_t length = ld2410_encode_command(frame, command, value, value_len);
    uart_write_bytes(PRESENCE_UART_PORT, frame, length);
}

static void draw_status(bool seen, bool occupied, const ld2410_report_t *report, const char *version,
                        uint32_t rx_bytes, uint32_t frames) {
    char line[24];
    ssd1306_clear();
    if (version[0] != '\0') {
        snprintf(line, sizeof(line), "LD2410C %s", version);
    } else {
        snprintf(line, sizeof(line), "LD2410C");
    }
    ssd1306_text(0, 0, line);

    const char *state = !seen ? "NO DATA" : occupied ? "OCCUPIED" : "EMPTY";
    ssd1306_fill(0, 8, SSD1306_WIDTH - 1, 15, true);
    ssd1306_text_inverted((SSD1306_WIDTH - (int) strlen(state) * 6 + 1) / 2, 8, state);

    snprintf(line, sizeof(line), "MOV %3ucm E%02u", report->moving_distance_cm, report->moving_energy);
    ssd1306_text(0, 16, line);
    snprintf(line, sizeof(line), "STL %3ucm E%02u", report->still_distance_cm, report->still_energy);
    ssd1306_text(0, 24, line);
    snprintf(line, sizeof(line), "DET %3ucm", report->detection_distance_cm);
    ssd1306_text(0, 32, line);
    snprintf(line, sizeof(line), "RX %" PRIu32, rx_bytes);
    ssd1306_text(0, 40, line);
    snprintf(line, sizeof(line), "FR %" PRIu32, frames);
    ssd1306_text(0, 48, line);
    ssd1306_flush();
}

void app_main(void) {
    const gpio_config_t led_config = {
        .pin_bit_mask = 1ULL << PRESENCE_LED_PIN,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&led_config));
    gpio_set_level(PRESENCE_LED_PIN, 0);

    const gpio_config_t rx_probe = {
        .pin_bit_mask = 1ULL << PRESENCE_UART_RX_PIN,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&rx_probe));
    ESP_LOGI(TAG, "rx line (GPIO%d) idle level: %d", PRESENCE_UART_RX_PIN,
             gpio_get_level(PRESENCE_UART_RX_PIN));

    const uart_config_t uart_config = {
        .baud_rate = PRESENCE_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_param_config(PRESENCE_UART_PORT, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(PRESENCE_UART_PORT, PRESENCE_UART_TX_PIN, PRESENCE_UART_RX_PIN, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(PRESENCE_UART_PORT, 4096, 0, 0, NULL, 0));

    ESP_LOGI(TAG, "radar online, reading firmware version");
    const uint8_t enable_value[] = {0x01, 0x00};
    send_command(LD2410_CMD_ENABLE_CONFIG, enable_value, sizeof(enable_value));
    vTaskDelay(pdMS_TO_TICKS(100));
    send_command(LD2410_CMD_QUERY_VERSION, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(100));
    send_command(LD2410_CMD_END_CONFIG, NULL, 0);

    ld2410_parser_t parser = {0};
    bool occupied = false;
    bool seen = false;
    uint32_t rx_bytes = 0;
    uint32_t frames = 0;
    TickType_t last_heartbeat = xTaskGetTickCount();
    uint8_t rx[128];
    ld2410_report_t latest = {0};
    char radar_version[24] = "";

    const esp_err_t oled_err = ssd1306_init(PRESENCE_OLED_SDA_PIN, PRESENCE_OLED_SCL_PIN);
    const bool oled = oled_err == ESP_OK;
    if (!oled) {
        ESP_LOGW(TAG, "oled init failed: %s, running without display", esp_err_to_name(oled_err));
    } else {
        draw_status(false, false, &latest, "", 0, 0);
    }

    for (;;) {
        const int count = uart_read_bytes(PRESENCE_UART_PORT, rx, sizeof(rx), pdMS_TO_TICKS(50));
        rx_bytes += (uint32_t)(count > 0 ? count : 0);
        for (int i = 0; i < count; i++) {
            ld2410_report_t report;
            ld2410_ack_t ack;
            if (!ld2410_feed(&parser, rx[i], &report, &ack)) {
                continue;
            }
            frames++;
            if (report.valid) {
                latest = report;
                const bool now = report.moving || report.still;
                if (!seen || now != occupied) {
                    seen = true;
                    occupied = now;
                    gpio_set_level(PRESENCE_LED_PIN, now ? 1 : 0);
                    ESP_LOGI(TAG, "presence: %s (moving=%u %ucm energy=%u, still=%u %ucm energy=%u, detect=%ucm)",
                             now ? "In room" : "Not in room", report.moving, report.moving_distance_cm,
                             report.moving_energy, report.still, report.still_distance_cm, report.still_energy,
                             report.detection_distance_cm);
                    if (oled) {
                        draw_status(seen, occupied, &latest, radar_version, rx_bytes, frames);
                    }
                }
            } else if (ack.valid) {
                char version[20];
                if (ld2410_version_from_ack(&ack, version, sizeof(version))) {
                    ESP_LOGI(TAG, "radar firmware %s", version);
                    snprintf(radar_version, sizeof(radar_version), "%s", version);
                    if (oled) {
                        draw_status(seen, occupied, &latest, radar_version, rx_bytes, frames);
                    }
                } else {
                    ESP_LOGI(TAG, "ack command=0x%02X ok=%d", ack.command, ack.ok);
                }
            }
        }
        if (xTaskGetTickCount() - last_heartbeat >= pdMS_TO_TICKS(PRESENCE_HEARTBEAT_MS)) {
            last_heartbeat = xTaskGetTickCount();
            ESP_LOGI(TAG, "heartbeat: %s (rx=%u bytes, %u frames)", occupied ? "In room" : "Not in room", rx_bytes, frames);
            if (oled) {
                draw_status(seen, occupied, &latest, radar_version, rx_bytes, frames);
            }
        }
    }
}