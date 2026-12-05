#pragma once


//Constants 
#define MAX_VALID_DISTANCE 3000

// Print the complete 8x8 distance matrix from exactly one ToF sensor.
// Change FRONT to LEFT or RIGHT to inspect a different sensor.
#define DEBUG_PRINT_TOFS
#define DEBUG_PRINT_TOF_SIDE TOF4Walls::FRONT


//First lap open round

struct MotionTaskConfig {
    // Same units and field order as Move::setTask.
    float distanceCm;
    float maxSpeedCmS;
    float accelerationCmS2;
    float decelerationCmS2;
    float initialSpeedCmS;
    float finalSpeedCmS;
};

struct SpeedControlConfig {
    // ki is retained for a future integral controller; it is not applied yet.
    float targetSpeedCmS;
    float kp;
    float ki;
};

#define FIRST_GO_STRAIGHT_DISTANCE 95
#define FIRST_GO_STRAIGHT_SPEED 50
#define FIRST_GO_STRAIGHT_ACCEL_DECCEL 30


constexpr MotionTaskConfig OPEN_INITIAL_STRAIGHT_PROFILE = {
    95.0f, 50.0f, 30.0f, 30.0f, 0.0f, 0.0f
};

constexpr MotionTaskConfig OPEN_FOLLOW_WALL_PROFILE = {
    120.0f, 160.0f, 50.0f, 50.0f, 30.0f, 30.0f
};

constexpr MotionTaskConfig OPEN_ENDING_PROFILE = {
    90.0f, 160.0f, 70.0f, 70.0f, 0.0f, 0.0f
};

constexpr SpeedControlConfig OPEN_CRUISE_SPEED_CONTROL = {
    150.0f, 1.0f, 0.1f
};

constexpr MotionTaskConfig CROSS_PROFILE = {
    95.0f, 50.0f, 20.0f, 20.0f, 0.0f, 0.0f
};
#define EDGING_PWM -50
#define EDGING_TARGET_DISTANCE 200

#define INITIAL_REVERSE_TIME 1000
#define INITIAL_REVERSE_PWM 70

// follow until edge

#define CRUISE_MIN_DISTANCE_MM 600
#define TURN_MIN_DISTANCE_MM 300
#define TURN_MAX_DISTANCE_MM 600
#define INNER_WALL_MIN_DISTANCE_TO_TURN_MM 3000
#define INNER_WALL_MAX_DISTANCE_TO_CRUISE_MM 3000
#define FOLLOW_WALL_RECOVERY_PWM 100


// Open Turn controls

#define OPEN_TURN_ERROR_THRESHOLD_DEG 5
#define OPEN_TURN_PWM -150
#define OPEN_TURN_STEERING_GAIN 2.0f


// Tangential evasion controls. All distance values in this block are OpenMV pixels.
#define TAN_EVASION_SECURITY_RADIUS_PX 105
#define TAN_EVASION_ACTIVATION_DISTANCE_PX 200
#define TAN_EVASION_FULL_EVASION_DISTANCE_PX 180
#define TAN_EVASION_ORIENTATION_GAIN 1.0f // Gain for orientation error in tangent evasion
#define TAN_EVASION_EVASION_GAIN 0.85f // Gain for evasion
#define TAN_EVASION_KP 0.40f // Proportional gain for PD
#define TAN_EVASION_KD 0.02f // Derivative gain for PD
#define TAN_EVASION_DERIVATIVE_FILTER 0.10f // Derivative filter

// Rotated camera: smaller base Y means nearer. Multiplier 1 restores the old controller.
#ifndef TAN_EVASION_DEPTH_START_Y_PX
#define TAN_EVASION_DEPTH_START_Y_PX 90.0f
#endif
#ifndef TAN_EVASION_DEPTH_FULL_Y_PX
#define TAN_EVASION_DEPTH_FULL_Y_PX 70.0f
#endif
#ifndef TAN_EVASION_DEPTH_GAIN_MAX
#define TAN_EVASION_DEPTH_GAIN_MAX 2.5f
#endif
#ifndef TAN_EVASION_DEPTH_SMOOTH_MS
#define TAN_EVASION_DEPTH_SMOOTH_MS 30.0f
#endif

// Optional USB trace: Y, color, validity, control mode, gain and requested/applied steering.
#ifndef DEBUG_TANGENT_EVASION
#define DEBUG_TANGENT_EVASION 0
#endif

// Obstacle Controls   

constexpr MotionTaskConfig OBSTACLE_ENDING_PROFILE_COUNTERCLOCKWISE = {
    168.0f, 10.0f, 5.0f, 5.0f, 0.0f, 0.0f
};

constexpr MotionTaskConfig OBSTACLE_ENDING_PROFILE_CLOCKWISE = {
    120.0f, 10.0f, 5.0f, 5.0f, 0.0f, 0.0f
};


#define OBSTACLES_PWM_DRIVE -70 // Standar Drive PWM
#define OBSTACLES_RECOVERY_TIME_MS 350 // Recovery time when to close to obstacle
#define SIDE_WALLS_ACTIVATION_DISTANCE_MM 150 // Distance to activate tangent evasion maneuver
#define NO_OBSTACLE_IMU_GAIN 1.5f
#define OBSTACLE_CLOSE_RECOVERY_DISTANCE_PX 70 // Image-space distance that starts recovery
#define FINAL_OBSTACLE_DRIVE -70

// Section decisions only; existing PWM, speed feedback and motion profiles stay unchanged.
#define OBSTACLE_SECTION_DISTANCE_MM 2000.0f // Existing distance fallback for a corner.
#define OBSTACLE_LAST_PASS_DISTANCE_MM 1300.0f // Strictly greater: no more blocks in this section.
#define OBSTACLE_NEXT_SECTION_MIN_BASE_Y_PX 1005 // Beyond 1300 mm, ignore targets farther than this base Y.
#define POST_OBSTACLE_STRAIGHT_MM 300.0f // Initial configurable distance, owned only by Teensy.
#define OBSTACLE_PASS_NEAR_Y_PX 70
#define OBSTACLE_PASS_CONFIRM_FRAMES 3
#define OBSTACLE_PASS_ADVANCE_MM 50.0f // Forward travel after first observing a nearby block.
#define OBSTACLE_EMPTY_CONFIRM_FRAMES 3

// Normal obstacle directly ahead after the initial parking exit.
#define INITIAL_PARK_OBSTACLE_MAX_Y_PX 85 // Evade only when the observed base Y is smaller.
#define INITIAL_PARK_OBSTACLE_CONFIRM_FRAMES 3
#define INITIAL_PARK_CLEAR_CAMERA_FRAMES 3

// SIDE WALLS CONTROLS
#define SIDE_WALLS_ACTIVATION_DISTANCE_MM 100 // Distance to activate tangent evasion
#define SIDE_WALLS_STEERING_ANGLE_DEG 30 // Steering angle to avoid side walls


// BLUE LINE CONTROLS

#define BLUE_LINE_STABLE_TIME_MS 100 // Minimum time that the blue line must be detected to trigger a turn
#define BLUE_LINE_REARM_DISTANCE_MM 1400.0f // MM that the robot have to travel before trigger other turn


// Vision constants

#define VISION_WIDTH 320
#define VISION_HEIGHT 240

// final lap

#define PARKING_DISTANCE_MM 2100

#define CORNER_DETECTION_DISTANCE_MM 500

#define STANLEY_GAIN_OBSTACLES 0.009f
#define ENDING_LAP 12
// a;adir histeresis a la recuperaicon  de la rodna de obstaculos, 
// deteccion de giro en obstaculos
// checar que tan viable es hacer homografia  
