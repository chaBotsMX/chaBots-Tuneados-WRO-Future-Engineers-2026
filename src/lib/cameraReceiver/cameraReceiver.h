#pragma once

#include <Arduino.h>
#include "DataTypes.h"

// Obstacle v2: AA 55, seven uint16 BE values (2..15), flags (16), tracker
// state (17), target ID uint16 BE (18..19), command epoch (20), XOR (21).
// Values: obstacle X/Y, parking X/Y, blue-line Y, yellow X/Y.
// Flags: bit 0 obstacle, bit 1 parking, bits 2..3 effective color, 4..5 physical color.
constexpr uint8_t OPENMV_START_HIGH = 0xAA;
constexpr uint8_t OPENMV_START_LOW = 0x55;
constexpr size_t OPENMV_PACKET_SIZE = 22;
// Teensy -> OpenMV: prefix, operation, epoch, target ID high, target ID low.
constexpr uint8_t OPENMV_COMMAND_PREFIX = 0xA0;
constexpr uint8_t OPENMV_RESET_TRACKER = 0x10;
constexpr uint8_t OPENMV_RELEASE_TARGET = 0x11;
constexpr uint8_t OPENMV_DISABLE_TRACKER = 0x12;
constexpr uint8_t OPENMV_REACQUIRE_TARGET = 0x13; // New lock, retaining the released-object exclusion.
// Open-round frame: AA 55 followed by line ID (1 = blue, 2 = orange).
constexpr size_t OPENMV_OPEN_PACKET_SIZE = 3;
constexpr uint32_t OPENMV_BAUDRATE = 115200;

class cameraReceiver{
    public:
    cameraReceiver();
    bool update(HardwareSerial &serialPort, OpenMVData &data);
    bool updateOpen(HardwareSerial &serialPort, OpenMVData &data);
    static uint16_t readUint16BigEndian(const uint8_t *bytes);

    private:




};
