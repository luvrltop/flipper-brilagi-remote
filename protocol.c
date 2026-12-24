#include "protocol.h"
#include <string.h>

uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc) {
    for(size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)(data[i] << 8); /* bring the byte into the top bits */
        for(int bit = 0; bit < 8; bit++) {
            if(crc & 0x8000) {
                crc = (uint16_t)((crc << 1) ^ 0x1021);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

/* ---------------- LampSmart Pro v2 ---------------- */

static const uint8_t XBOX[32] = {
    0xB7, 0xFD, 0x93, 0x26, 0x36, 0x3F, 0xF7, 0xCC, 0x34, 0xA5, 0xE5, 0xF1, 0x71, 0xD8, 0x31, 0x15,
    0x04, 0xC7, 0x23, 0xC3, 0x18, 0x96, 0x05, 0x9A, 0x07, 0x12, 0x80, 0xE2, 0xEB, 0x27, 0xB2, 0x75};

void lampsmart_build(
    uint8_t out[ADV_LEN],
    uint32_t remote_id,
    uint8_t counter,
    uint16_t seed,
    LampAction action) {
    uint8_t cmd = 0x21; /* 0x21 = adjust, arg tells what */
    uint8_t arg = 0;
    switch(action) {
    case LampOn:
        cmd = 0x10;
        break;
    case LampOff:
        cmd = 0x11;
        break;
    case LampBrighter:
        arg = 0x14;
        break;
    case LampDimmer:
        arg = 0x28;
        break;
    case LampWarmer:
        arg = 0x18;
        break;
    case LampColder:
        arg = 0x24;
        break;
    }

    memset(out, 0, ADV_LEN);
    /* BLE flags, then "list of 16-bit services" that really holds our data */
    const uint8_t header[7] = {0x02, 0x01, 0x02, 0x1B, 0x03, 0xF0, 0x08};
    memcpy(out, header, sizeof(header));

    uint8_t* b = &out[7];
    b[0] = 0x10;
    b[1] = 0x80;
    b[3] = counter;
    b[5] = 0x01; /* device type 0x0100, low byte first */
    b[6] = remote_id & 0xFF;
    b[7] = (remote_id >> 8) & 0xFF;
    b[8] = (remote_id >> 16) & 0xFF;
    b[9] = (remote_id >> 24) & 0xFF;
    b[11] = cmd;
    b[14] = arg;

    /* Scramble bytes 2..19 with XOR */
    uint8_t s = seed & 0xFF;
    for(int i = 0; i < 18; i++) {
        b[2 + i] ^= XBOX[(s + i + 9) & 0x1F] ^ s;
    }
    b[20] = seed & 0xFF;
    b[21] = seed >> 8;

    /* CRC comes last, over the already scrambled bytes */
    uint16_t crc = crc16(b, 22, seed ^ 0xFFFF);
    b[22] = crc & 0xFF;
    b[23] = crc >> 8;
}

/* ---------------- Zhi Mei v1 ---------------- */

static const uint8_t MATRIX[16] =
    {29, 4, 17, 32, 152, 117, 40, 70, 11, 175, 67, 172, 214, 190, 137, 142};

/* Scramble: XOR with a pivot, then add a table value. The pivot comes from data[1]. */
static void zhimei_scramble(uint8_t* data, size_t len, uint8_t key) {
    uint8_t pivot = MATRIX[(data[1] >> 4) ^ (data[1] & 0x0F)];
    for(size_t i = 0; i < len; i++) {
        data[i] = (uint8_t)((data[i] ^ pivot) + MATRIX[(key + i) & 0x0F]);
    }
}

void zhimei_build(
    uint8_t out[ADV_LEN],
    uint32_t remote_id,
    uint8_t counter,
    uint8_t seed,
    LampAction action,
    uint16_t level) {
    uint8_t cmd = 0;
    switch(action) {
    case LampOn:
        cmd = 0xB3;
        level = 0;
        break;
    case LampOff:
        cmd = 0xB2;
        level = 0;
        break;
    case LampBrighter:
    case LampDimmer:
        cmd = 0xB5;
        break;
    case LampWarmer:
    case LampColder:
        cmd = 0xB7;
        break;
    }

    /* Length, "manufacturer data", fixed prefix */
    const uint8_t header[9] = {0x1E, 0xFF, 0x58, 0x55, 0x18, 0x48, 0x46, 0x4B, 0x4A};
    memcpy(out, header, sizeof(header));

    uint8_t* b = &out[9];
    b[0] = 0xFF;
    b[1] = seed;
    b[2] = counter;
    b[3] = remote_id & 0xFF; /* this protocol uses only the low 16 bits */
    b[4] = (remote_id >> 8) & 0xFF;
    b[5] = 0;
    b[6] = 0;
    b[7] = cmd;
    b[8] = 0xFF;
    b[9] = 0xFF;
    b[10] = counter;
    b[11] = 0;
    b[12] = level >> 8;
    b[13] = level & 0xFF;

    zhimei_scramble(&b[9], 5, 10);
    uint16_t crc = crc16(b, 13, 0); /* leaves b[13] out, as the protocol does */
    b[14] = crc & 0xFF;
    b[15] = crc >> 8;
    zhimei_scramble(b, 16, 6);

    for(int i = 0; i < 6; i++) {
        out[25 + i] = 0x10 + i; /* padding */
    }
}
