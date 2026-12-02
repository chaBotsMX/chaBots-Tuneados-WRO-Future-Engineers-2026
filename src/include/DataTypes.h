#pragma once

#include <Arduino.h>

struct SensorData {
    // ToF distances in millimeters, relative to the robot orientation.
    uint16_t front = 0; 
    uint16_t left = 0;
    uint16_t right = 0;
    uint16_t back = 0;
};

struct SteeringCalibration {
    float ackermannAngle;
    float servoOffset;
};

enum class DIRECTIONS {
    CLOCKWISE,
    COUNTERCLOCKWISE
};


// Must match the OpenMV obstacle tracker states (obstacle protocol v2).
enum class ObstacleTrackingState : uint8_t {
    SEARCH = 0, CONFIRM = 1, TRACK = 2, RECOVER = 3, DISABLED = 4
};

struct OpenMVData {
    // OpenMV image coordinates in pixels; 250 represents “not detected”.
    uint16_t obstacleX = 250;
    uint16_t obstacleY = 250;
    uint16_t wallX = 250;
    uint16_t wallY = 250;
    uint16_t blueLineBottomY = 250;
    uint16_t yellowY = 250;
    uint16_t yellowX = 250;
    uint8_t obstacleColor = 0;
    uint8_t obstaclePhysicalColor = 0; // Before height inversion: 0 unknown, 1 red, 2 green.
    uint8_t lineId = 0;
    ObstacleTrackingState obstacleState = ObstacleTrackingState::SEARCH;
    uint16_t obstacleId = 0;
    uint8_t commandEpoch = 0;
    uint32_t obstacleFrameSequence = 0; // Count received packets, not loop iterations.
    
    bool obstacleDetected = false;
    bool wallDetected = false;
    bool blueLineDetected = false;
    bool lineDetected = false;

    // Raw received flags; the booleans are their decoded form.
    uint8_t flags = 0;
    uint32_t receivedAtMs = 0;
};
