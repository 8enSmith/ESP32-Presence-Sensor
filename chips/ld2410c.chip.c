#include "wokwi-api.h"

#include <stdlib.h>
#include <string.h>

#define BAUD_RATE 256000
#define REPORT_INTERVAL_US 20000
#define FRAME_MAX 64
#define PENDING_MAX 128
#define VERSION_MAJOR 0x02
#define VERSION_MINOR 0x44
#define VERSION_BUILD 0x24073110u
#define CMD_ENABLE_CONFIG 0x00FF
#define CMD_END_CONFIG 0x00FE
#define CMD_QUERY_VERSION 0x00A0

static const uint8_t CMD_HEADER[4] = {0xFD, 0xFC, 0xFB, 0xFA};
static const uint8_t CMD_FOOTER[4] = {0x04, 0x03, 0x02, 0x01};
static const uint8_t DATA_HEADER[4] = {0xF4, 0xF3, 0xF2, 0xF1};
static const uint8_t DATA_FOOTER[4] = {0xF8, 0xF7, 0xF6, 0xF5};

typedef struct {
    uart_dev_t uart;
    pin_t out;
    uint32_t moving_attr;
    uint32_t moving_distance_attr;
    uint32_t moving_energy_attr;
    uint32_t still_attr;
    uint32_t still_distance_attr;
    uint32_t still_energy_attr;
    bool config_mode;
    bool busy;
    uint8_t rx[FRAME_MAX];
    uint16_t rx_length;
    uint8_t pending[PENDING_MAX];
    uint16_t pending_length;
    uint8_t sending[PENDING_MAX];
} chip_state_t;

static void flush(chip_state_t *chip) {
    if (chip->busy || chip->pending_length == 0) {
        return;
    }
    const uint32_t count = chip->pending_length;
    memcpy(chip->sending, chip->pending, count);
    chip->pending_length = 0;
    chip->busy = uart_write(chip->uart, chip->sending, count);
}

static void transmit(chip_state_t *chip, const uint8_t *data, uint16_t length) {
    if (chip->pending_length + length > PENDING_MAX) {
        return;
    }
    memcpy(chip->pending + chip->pending_length, data, length);
    chip->pending_length += length;
    flush(chip);
}

static uint16_t frame(uint8_t *buffer, const uint8_t *header, const uint8_t *footer, const uint8_t *body,
                      uint16_t length) {
    memcpy(buffer, header, 4);
    buffer[4] = (uint8_t)(length & 0xFF);
    buffer[5] = (uint8_t)(length >> 8);
    memcpy(buffer + 6, body, length);
    memcpy(buffer + 6 + length, footer, 4);
    return (uint16_t)(length + 10);
}

static void send_ack(chip_state_t *chip, uint16_t command, uint16_t status, const uint8_t *data,
                     uint16_t data_length) {
    const uint16_t ack = command | 0x0100;
    uint8_t body[FRAME_MAX - 10] = {
        (uint8_t)(ack & 0xFF), (uint8_t)(ack >> 8), (uint8_t)(status & 0xFF), (uint8_t)(status >> 8),
    };
    if (data_length > 0) {
        memcpy(body + 4, data, data_length);
    }
    uint8_t buffer[FRAME_MAX];
    transmit(chip, buffer, frame(buffer, CMD_HEADER, CMD_FOOTER, body, (uint16_t)(4 + data_length)));
}

static void handle_command(chip_state_t *chip, uint16_t command) {
    if (command == CMD_ENABLE_CONFIG) {
        chip->config_mode = true;
        const uint8_t data[] = {0x01, 0x00, 0x40, 0x00};
        send_ack(chip, command, 0, data, sizeof(data));
    } else if (!chip->config_mode) {
        return;
    } else if (command == CMD_END_CONFIG) {
        chip->config_mode = false;
        send_ack(chip, command, 0, NULL, 0);
    } else if (command == CMD_QUERY_VERSION) {
        const uint8_t data[] = {
            0x00, 0x01, VERSION_MINOR, VERSION_MAJOR, (uint8_t)(VERSION_BUILD & 0xFF),
            (uint8_t)((VERSION_BUILD >> 8) & 0xFF), (uint8_t)((VERSION_BUILD >> 16) & 0xFF),
            (uint8_t)(VERSION_BUILD >> 24),
        };
        send_ack(chip, command, 0, data, sizeof(data));
    } else {
        send_ack(chip, command, 1, NULL, 0);
    }
}

static void on_rx_data(void *user_data, uint8_t byte) {
    chip_state_t *chip = user_data;
    if (chip->rx_length < 4 && byte != CMD_HEADER[chip->rx_length]) {
        chip->rx_length = 0;
        if (byte != CMD_HEADER[0]) {
            return;
        }
    }
    chip->rx[chip->rx_length++] = byte;
    if (chip->rx_length < 6) {
        return;
    }
    const uint16_t length = (uint16_t)(chip->rx[4] | (chip->rx[5] << 8));
    if (length < 2 || length + 10 > FRAME_MAX) {
        chip->rx_length = 0;
        return;
    }
    if (chip->rx_length < length + 10) {
        return;
    }
    chip->rx_length = 0;
    if (memcmp(chip->rx + 6 + length, CMD_FOOTER, 4) == 0) {
        handle_command(chip, (uint16_t)(chip->rx[6] | (chip->rx[7] << 8)));
    }
}

static void on_write_done(void *user_data) {
    chip_state_t *chip = user_data;
    chip->busy = false;
    flush(chip);
}

static bool read_flag(uint32_t attr) {
    return attr_read_float(attr) >= 0.5f;
}

static void on_report_timer(void *user_data) {
    chip_state_t *chip = user_data;
    const bool moving = read_flag(chip->moving_attr);
    const bool still = read_flag(chip->still_attr);
    pin_write(chip->out, moving || still ? HIGH : LOW);
    if (chip->config_mode || chip->busy || chip->pending_length > 0) {
        return;
    }
    const uint16_t moving_cm = moving ? (uint16_t)attr_read_float(chip->moving_distance_attr) : 0;
    const uint8_t moving_energy = moving ? (uint8_t)attr_read_float(chip->moving_energy_attr) : 0;
    const uint16_t still_cm = still ? (uint16_t)attr_read_float(chip->still_distance_attr) : 0;
    const uint8_t still_energy = still ? (uint8_t)attr_read_float(chip->still_energy_attr) : 0;
    const uint16_t detection_cm = moving_cm > still_cm ? moving_cm : still_cm;
    const uint8_t body[] = {
        0x02,
        0xAA,
        (uint8_t)((moving ? 0x01 : 0x00) | (still ? 0x02 : 0x00)),
        (uint8_t)(moving_cm & 0xFF),
        (uint8_t)(moving_cm >> 8),
        moving_energy,
        (uint8_t)(still_cm & 0xFF),
        (uint8_t)(still_cm >> 8),
        still_energy,
        (uint8_t)(detection_cm & 0xFF),
        (uint8_t)(detection_cm >> 8),
        0x55,
        0x00,
    };
    uint8_t buffer[FRAME_MAX];
    transmit(chip, buffer, frame(buffer, DATA_HEADER, DATA_FOOTER, body, sizeof(body)));
}

void chip_init(void) {
    chip_state_t *chip = calloc(1, sizeof(chip_state_t));
    chip->out = pin_init("OUT", OUTPUT_LOW);
    chip->moving_attr = attr_init_float("moving", 0);
    chip->moving_distance_attr = attr_init_float("movingDistance", 150);
    chip->moving_energy_attr = attr_init_float("movingEnergy", 60);
    chip->still_attr = attr_init_float("still", 0);
    chip->still_distance_attr = attr_init_float("stillDistance", 150);
    chip->still_energy_attr = attr_init_float("stillEnergy", 40);
    const uart_config_t uart_config = {
        .user_data = chip,
        .rx = pin_init("RX", INPUT),
        .tx = pin_init("TX", INPUT_PULLUP),
        .baud_rate = BAUD_RATE,
        .rx_data = on_rx_data,
        .write_done = on_write_done,
    };
    chip->uart = uart_init(&uart_config);
    const timer_config_t timer_config = {
        .user_data = chip,
        .callback = on_report_timer,
    };
    timer_start(timer_init(&timer_config), REPORT_INTERVAL_US, true);
}
