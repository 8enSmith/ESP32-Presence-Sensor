#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LD2410_MAX_FRAME 64

#define LD2410_CMD_ENABLE_CONFIG 0x00FF
#define LD2410_CMD_END_CONFIG 0x00FE
#define LD2410_CMD_QUERY_VERSION 0x00A0

typedef struct {
    bool valid;
    bool moving;
    bool still;
    uint16_t moving_distance_cm;
    uint8_t moving_energy;
    uint16_t still_distance_cm;
    uint8_t still_energy;
    uint16_t detection_distance_cm;
} ld2410_report_t;

typedef struct {
    bool valid;
    uint8_t command;
    bool ok;
    const uint8_t *data;
    size_t len;
} ld2410_ack_t;

typedef struct {
    uint8_t stage;
    bool is_data;
    uint8_t head[4];
    uint8_t head_index;
    uint16_t length;
    uint8_t body[LD2410_MAX_FRAME];
    uint16_t index;
} ld2410_parser_t;

bool ld2410_feed(ld2410_parser_t *parser, uint8_t byte, ld2410_report_t *report, ld2410_ack_t *ack);

size_t ld2410_encode_command(uint8_t *buffer, uint16_t command, const uint8_t *value, size_t value_len);

bool ld2410_version_from_ack(const ld2410_ack_t *ack, char *out, size_t out_len);