#pragma once
#include <stdint.h>
#include <stddef.h>

/* A BLE advertisement is at most 31 bytes. Both packets fill it exactly. */
#define ADV_LEN 31

typedef enum {
    LampOn,
    LampOff,
    LampBrighter,
    LampDimmer,
    LampWarmer,
    LampColder,
} LampAction;

/* CRC-16/CCITT: polynomial 0x1021, start value given by the caller. */
uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc);

void lampsmart_build(
    uint8_t out[ADV_LEN],
    uint32_t remote_id,
    uint8_t counter,
    uint16_t seed,
    LampAction action);

/* Zhi Mei sends brightness and colour as absolute levels, 0..1000.
 * level is ignored for on/off. Colour: 0 = warmest, 1000 = coldest. */
void zhimei_build(
    uint8_t out[ADV_LEN],
    uint32_t remote_id,
    uint8_t counter,
    uint8_t seed,
    LampAction action,
    uint16_t level);
