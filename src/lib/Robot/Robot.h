 /**
 * @file Robot.h
 * @brief Robot instance to make it clearer.
 * 
 * @author Roy Barron / chaBotsMX
 * @date 11/08/26
 */

#ifndef ROBOT_H
#define ROBOT_H

#include <Arduino.h>
#include <HardwareSerial.h>
#include "AckermannController.h"
#include "HCI.h"
#include <Move.h>
#include "IMU.h"
#include "TrajectoryController.h"
#include "ControlValues.h"
#include "DataTypes.h"
#include "TOF4Walls.h"
#include <SPI.h>
#include <elapsedMillis.h>
#include "cameraReceiver.h"
#include "OpenDirectionMonitor.h"

#define IMU_BAUD_RATE 115200
#define XIAO_BAUD_RATE 2000000
#define PC_SERIAL_BAUD_RATE 115200


#define IMU_SERIAL Serial4

#define CAM_SERIAL Serial3
#define CAM_SERIAL_BAUDRATE 1000000

#define CS_FRONT 7
#define CS_RIGHT 6
#define CS_LEFT 4
#define CS_BACK 5

#define TOFS_HZ 15 // The configured 8x8 resolution supports at most 15 Hz.

#define  TEENSY_SOFT_REBOOT 0x05FA0004

static uint8_t bnoRxBuffer[1024];

// High-level facade: each loop updates sensors and runs exactly one state
// machine (open round or obstacles).
class Robot {
public:
    Move move;
    SensorData data;
    SensorData validData;
    HCI ui;
    AckermannController ackermann;
    IMU imu;
    TrajectoryController tc;
    TOF4Walls tofs;
    cameraReceiver camera;

    Robot();
    void updateCam();
    // Disable line memorization when polling only for debug before the start button.
    void updateCamOpen(bool rememberLine = true);

    void beginComms();

    // Updates ToF data and returns true when at least one side has a new reading.
    bool updateSensors();
    void printData();
    // Consume 10 fresh right-ToF readings below 1000 mm before choosing direction.
    void decideDirParking();

    void steerByStanley(float stanleyWallGain, float stanleyHeadingGain);

    // Advances the IMU reference by one quarter turn in the selected direction.
    void setImuSetPoint();

    void beginData();

    void begin();

    // Runs one non-blocking step of the open round.
    void executeTaskOpen();

    // Runs one non-blocking step of evasion, blue-line, and parking logic.
    void executeTaskObstacles();

    // Open's first turn prefers a confirmed gap, falling back to side distances.
    void decideDir();

    // Non-blocking obstacle startup: reverse until parking identifies the outer wall.
    void decideDirObstacles();

    bool isParkingInterrupted();
    bool doingTask();
    int frontDistance = 0;
    float initialSetPoint = 0.0f;
    
    DIRECTIONS direction = DIRECTIONS::COUNTERCLOCKWISE;

    // Open round states

    void executeGoStraightToEdge();
    void setGoStraightToEdge();

    void executeGetCloseToEdge();
    void setGetCloseToEdge();

    void executeFollowWall();
    void setFollowWall();

    void executeFollowUntilEdge();
    void setFollowUntilEdge();

    void executeOpenTurn();
    void setOpenTurn();

    void executeOpenEnding();
    void setOpenEnding();

    // Obstacle avoidance states
    // TODO: Refactor this states into classes

    void exceuteRecoveryTurn();
    void setRecoveryTurn(float steeringTarget);

    void executeEvadeUntilEdge();
    void setEvadeUntilEdge();

    void executePostObstacleStraight();
    void setPostObstacleStraight();
    void executeStraightToSectionEnd();
    void setStraightToSectionEnd();

    void executeApproachBlueLine();
    void setApproachBlueLine();


    void executeReverseAfterBlueLine();
    void setReverseAfterBlueLine();

    void executeForwardAfterReverse();
    void setForwardAfterReverse();

    void executeObstaclesEnding();
    void setObstaclesEnding();

    void executeParkingInit();
    void setParkingInit();

    void executeStopCross();
    void setStopCross();

    void executeAfterCross();
    void setAfterCross();

    void executeInitialParkObstacle();
    void setInitialParkObstacle();

    void executeParallelParking();
    void setParallelParking();

    void executeFollowWallUntilParking();
    void setFollowWallUntilParking();

    void setFastTurn();
    void executeFastTurn();

    void setFinalAdjustment();
    void executeFinalAdjustment();
    OpenMVData vision;
private:
    static constexpr uint8_t GREEN_OBSTACLE = 2;

    // At 15 Hz a new reading arrives every ~67 ms. Allow three frame periods.

    uint16_t SENSOR_DATA_TIMEOUT_MS = 200;
    uint16_t CAMERA_DATA_TIMEOUT_MS = 500;
    uint16_t INVALID_DISTANCE = MAX_VALID_DISTANCE + 1;
    uint8_t CAMERA_NOT_FOUND = 250;
    static constexpr int OBSTACLE_DRIVE_PWM = -150;
    static constexpr uint16_t BLUE_LINE_FRONT_TARGET_MM = 200;
    static constexpr uint32_t BLUE_LINE_REVERSE_TIME_MS = 5000;
    static constexpr float POST_REVERSE_STRAIGHT_DISTANCE_MM = 30.0f;
    static constexpr int PARKING_SEARCH_REVERSE_PWM = 50;
    static constexpr uint32_t PARKING_SEARCH_TIMEOUT_MS = 5000;
    static constexpr uint16_t PARKING_SEARCH_REAR_STOP_MM = 100;
    static constexpr int PARKING_DIRECTION_CENTER_MARGIN_PX = 5;
    static constexpr uint8_t PARKING_DIRECTION_CONFIRM_SAMPLES = 3;
    static constexpr uint8_t PARKING_DIRECTION_TOF_SAMPLES = 10;
    static constexpr uint16_t PARKING_DIRECTION_MAX_DISTANCE_MM = 1000;


    // States shared by both runs; each firmware uses a subset.
    enum class TASK {
        UNDEFINED,
        GO_STRAIGHT_TO_EDGE,
        GET_CLOSE_TO_EDGE,
        FOLLOW_WALL,
        FOLLOW_UNTIL_EDGE,
        OPEN_TURN,
        OPEN_ENDING,
        FINISHED,
        DECIDE_DIR_PARKING,
        DECIDE_DIR_OBSTACLES,
        EVADE_UNTIL_EDGE,
        POST_OBSTACLE_STRAIGHT,
        STRAIGHT_TO_SECTION_END,
        APPROACH_BLUE_LINE,
        REVERSE_AFTER_BLUE_LINE,
        FORWARD_AFTER_REVERSE,
        OBSTACLES_ENDING,
        PARKING_INIT,
        CROSS_OPEN,
        AFTER_CROSS,
        INITIAL_PARK_OBSTACLE,
        PARALLEL_PARKING,
        FOLLOW_WALL_UNTIL_PARKING,
        FAST_TURN,
        FINAL_ADJUSTMENT,
    };

    int wallDistance = 250;
    TASK taskStatus = TASK::UNDEFINED;
    TASK previousTaskStatus = TASK::UNDEFINED;
    int lapCount = 0;
    bool finish = false;
    int a = 0;
    bool doCross = false;
    float sectionDistanceMm = 2000.0f;
    elapsedMillis stopCross;
    elapsedMillis frontDataAge;
    elapsedMillis backDataAge;
    elapsedMillis leftDataAge;
    elapsedMillis rightDataAge;
    elapsedMillis recoverySteering;
    elapsedMillis blueLineStableAge;
    elapsedMillis blueLineReverseAge;
    elapsedMillis blueLineForwardTimeOut;
    elapsedMillis roiChangeTimer;
    elapsedMillis parkingSearchAge;
    elapsedMillis wallFilter;
    elapsedMillis finishMove;
    uint32_t parkingDirectionLastFrameMs = 0;
    uint8_t parkingDirectionSamples = 0;
    uint32_t parkingRightDistanceSum = 0;
    uint8_t parkingRightSampleCount = 0;
    bool parkingRightSamplePending = false;
    DIRECTIONS parkingDirectionCandidate = DIRECTIONS::COUNTERCLOCKWISE;
    bool obstacleDirectionKnown = false;
    bool parkingSearchStopped = false;
    int lineId = 0;
    bool recoveryTurn = false;
    float recoveryAngle = 0;
    uint16_t lastUsefulLeftDistance = MAX_VALID_DISTANCE + 1;
    uint16_t lastUsefulRightDistance = MAX_VALID_DISTANCE + 1;
    OpenDirectionMonitor openDirectionMonitor;
    bool blueLineArmed = true;
    bool blueLineLastSample = false;
    bool shouldHaveFilter = true;
    bool initObstacleDecisionReady = false;
    uint8_t initObstacleColor = 0; // Physical color; the initial obstacle is always normal.
    uint16_t initObstacleId = 0;
    uint8_t initObstacleColorSamples = 0;
    uint8_t initObstacleClearSamples = 0;
    uint32_t initObstacleLastCameraFrame = 0;

    // Independent baselines; never reset the movement controller for these states.
    float sectionStartDistanceMm = 0.0f;
    float postObstacleStartMm = 0.0f;
    bool postObstacleReacquireRequested = false;
    float obstacleNearStartMm = 0.0f;
    bool sectionObstaclesComplete = false;
    bool obstacleWasNear = false;
    uint16_t passingObstacleId = 0;
    uint8_t passingObstacleColor = 0; // Effective color retained during brief tracking loss.
    uint8_t lastPassedObstacleColor = 0; // Last confirmed pass in this section; 0 = none.
    uint16_t currentSectionObstacleId = 0;
    uint16_t releasedObstacleId = 0;
    uint8_t obstaclePassSamples = 0;
    uint8_t obstacleEmptySamples = 0;
    uint32_t passLastFrame = 0;
    uint32_t straightLastFrame = 0;
    uint8_t cameraCommandEpoch = 0;
    uint8_t cameraCommand = 0;
    uint16_t cameraCommandTarget = 0;
    elapsedMillis cameraCommandAge;
    uint8_t cameraLastRoi = 0;
    elapsedMillis cameraRoiAge;
    bool parkInterrumpted = false;
    void beginObstacleSection();
    float obstacleSectionDistanceMm();
    bool obstacleCameraReady() const;
    bool hasTrackedObstacle() const;
    bool isObstaclePassed(bool correctSide);
    bool checkObstacleSectionEnd();
    void driveObstacleStraight();
    void requestObstacleCamera(uint8_t command, uint16_t targetId = 0);
    void sendObstacleCameraCommand();
    void changeTask(TASK newTask);
    // Keep the motor stopped and report a boot failure instead of rebooting silently.
    [[noreturn]] void stopOnStartupError(const char* message);
    static const char* taskName(TASK task);
    // Converts invalid or expired ToF readings to the INVALID_DISTANCE sentinel.
    bool updateSide(TOF4Walls::Side side, uint16_t& rawDistance,
                    uint16_t& filteredDistance, elapsedMillis& dataAge);
    void invalidateStaleSensorData();
    void refreshDebugDisplay();
};


#endif
