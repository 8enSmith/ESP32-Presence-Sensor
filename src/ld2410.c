#include "ld2410.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"

static const uint8_t CMD_HEADER[4] = {0xFD, 0xFC, 0xFB, 0xFA};
static const uint8_t CMD_FOOTER[4] = {0x04, 0x03, 0x02, 0x01};
static const uint8_t DATA_HEADER[4] = {0xF4, 0xF3, 0xF2, 0xF1};
static const uint8_t DATA_FOOTER[4] = {0xF8, 0xF7, 0xF6, 0xF5};
static const uint8_t DATA_MARK = 0xAA;
static const uint8_t DATA_TAIL = 0x55;
static const uint8_t DATA_CHECK = 0x00;

enum {
    STAGE_HEAD = 0,
    STAGE_LENGTH = 1,
    STAGE_BODY = 2,
    STAGE_TAIL = 3,
};

static const char *TAG = "ld2410";

static void reset_parser(ld2410_parser_t *parser) {
    parser->stage = STAGE_HEAD;
    parser->is_data = false;
    parser->head_index = 0;
    parser->length = 0;
    parser->index = 0;
}

static bool decode_report(const ld2410_parser_t *parser, ld2410_report_t *report) {
    const uint8_t *body = parser->body;
    const uint16_t len = parser->length;
    if (len < 11 || body[1] != DATA_MARK || body[len - 2] != DATA_TAIL || body[len - 1] != DATA_CHECK) {
        ESP_LOGW(TAG, "malformed report frame, dropping");
        return false;
    }
    const uint8_t state = body[2];
    report->valid = true;
    report->moving = (state & 0x01) != 0;
    report->still = (state & 0x02) != 0;
    report->moving_distance_cm = (uint16_t)(body[3] | (body[4] << 8));
    report->moving_energy = body[5];
    report->still_distance_cm = (uint16_t)(body[6] | (body[7] << 8));
    report->still_energy = body[8];
    report->detection_distance_cm = (uint16_t)(body[9] | (body[10] << 8));
    return true;
}

static bool decode_ack(const ld2410_parser_t *parser, ld2410_ack_t *ack) {
    const uint8_t *body = parser->body;
    if (parser->length < 2) {
        return false;
    }
    ack->valid = true;
    ack->command = body[0];
    ack->ok = body[1] == 0x01;
    ack->data = body + 2;
    ack->len = parser->length - 2;
    return true;
}

bool ld2410_feed(ld2410_parser_t *parser, uint8_t byte, ld2410_report_t *report, ld2410_ack_t *ack) {
    report->valid = false;
    ack->valid = false;
    switch (parser->stage) {
    case STAGE_HEAD:
        parser->head[parser->head_index++] = byte;
        if (parser->head_index < 4) {
            return false;
        }
        parser->head_index = 0;
        parser->is_data = memcmp(parser->head, DATA_HEADER, sizeof(parser->head)) == 0;
        if (!parser->is_data && memcmp(parser->head, CMD_HEADER, sizeof(CMD_HEADER)) != 0) {
            reset_parser(parser);
            return false;
        }
        parser->stage = STAGE_LENGTH;
        return false;
    case STAGE_LENGTH:
        parser->length |= (uint16_t)((uint16_t)byte << (8 * parser->head_index));
        parser->head_index++;
        if (parser->head_index < 2) {
            return false;
        }
        parser->head_index = 0;
        if (parser->length == 0 || parser->length > LD2410_MAX_FRAME) {
            reset_parser(parser);
            return false;
        }
        parser->stage = STAGE_BODY;
        return false;
    case STAGE_BODY:
        parser->body[parser->index++] = byte;
        if (parser->index == parser->length) {
            parser->index = 0;
            parser->stage = STAGE_TAIL;
        }
        return false;
    case STAGE_TAIL: {
        const uint8_t *want = parser->is_data ? DATA_FOOTER : CMD_FOOTER;
        if (byte != want[parser->head_index]) {
            reset_parser(parser);
            return false;
        }
        parser->head_index++;
        if (parser->head_index < 4) {
            return false;
        }
        const bool decoded = parser->is_data ? decode_report(parser, report) : decode_ack(parser, ack);
        reset_parser(parser);
        return decoded;
    }
    default:
        reset_parser(parser);
        return false;
    }
}

size_t ld2410_encode_command(uint8_t *buffer, uint16_t command, const uint8_t *value, size_t value_len) {
    size_t index = 0;
    memcpy(buffer + index, CMD_HEADER, sizeof(CMD_HEADER));
    index += sizeof(CMD_HEADER);
    const uint16_t length = (uint16_t)(2 + value_len);
    buffer[index++] = (uint8_t)(length & 0xFF);
    buffer[index++] = (uint8_t)(length >> 8);
    buffer[index++] = (uint8_t)(command & 0xFF);
    buffer[index++] = (uint8_t)(command >> 8);
    if (value_len > 0) {
        memcpy(buffer + index, value, value_len);
        index += value_len;
    }
    memcpy(buffer + index, CMD_FOOTER, sizeof(CMD_FOOTER));
    index += sizeof(CMD_FOOTER);
    return index;
}

bool ld2410_version_from_ack(const ld2410_ack_t *ack, char *out, size_t out_len) {
    if (!ack->valid || !ack->ok || ack->command != LD2410_CMD_QUERY_VERSION || ack->len < 10) {
        return false;
    }
    const uint8_t *version = ack->data + 4;
    snprintf(out, out_len, "%u.%02X%02X%02X%02X%02X", version[1], version[0], version[5], version[4], version[3],
             version[2]);
    return true;
}