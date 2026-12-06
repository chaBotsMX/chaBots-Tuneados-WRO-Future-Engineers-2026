/**
 * @file Robot.cpp
 * @brief Robot instance to make it clearer.
 * 
 * @author Roy Barron / chaBotsMX
 * @date 11/08/26
 */

 #include "Robot.h"
 #include "ObstacleEvasion.h"


 Robot::Robot()
    :  tofs(SPI, CS_FRONT, CS_RIGHT, CS_LEFT, CS_BACK)
    {}

 void Robot::beginComms(){
    Serial.begin(PC_SERIAL_BAUD_RATE);
    ui.printDebugDisplayStatus();
    IMU_SERIAL.addMemoryForRead(bnoRxBuffer, sizeof(bnoRxBuffer));
    Serial5.begin(XIAO_BAUD_RATE); // TX
    CAM_SERIAL.begin(CAM_SERIAL_BAUDRATE);

    delay(100);
    move.begin();
    move.driveAtPWM(0);
    delay(300);
    Serial.println("[BOOT] IMU");
    ui.showStartupStatus("INIT IMU");
    if(!imu.begin(IMU_SERIAL)){
        stopOnStartupError("ERROR IMU");
    }
    delay(300);
    delay(1000);
    Serial.println("[BOOT] TOF 8x8 / 15 Hz");
    ui.neoColor(255, 128, 0);
    ui.showStartupStatus("INIT TOF");
    if (!tofs.begin(TOFS_HZ)) {
        stopOnStartupError("ERROR TOF");
    }
    Serial.println("All TOFs ready");
    ui.neoColor(0, 255, 0);
    delay(1000);
 }

[[noreturn]] void Robot::stopOnStartupError(const char* message){
    move.driveAtPWM(0);
    Serial.println(message);
    ui.neoColor(255, 0, 0);
    ui.buzzSound(0, 500, 300);
    while (true) {
        ui.showDebug(message, INVALID_DISTANCE, INVALID_DISTANCE,
                     INVALID_DISTANCE, INVALID_DISTANCE, NAN, NAN, move.controller.getDistanceMM());
        delay(1); // Fault state only; never enter the driving loop after a failed boot.
    }
}

void Robot::updateCam(){
    camera.update(CAM_SERIAL,vision);
}

void Robot::updateCamOpen(bool rememberLine){
    if(!camera.updateOpen(CAM_SERIAL,vision)){
        vision.lineDetected = false;
    }
}

bool Robot::updateSensors(){
    tofs.update();

    bool hasFreshData = false;
    hasFreshData |= updateSide(TOF4Walls::FRONT, data.front, validData.front, frontDataAge);
    hasFreshData |= updateSide(TOF4Walls::BACK, data.back, validData.back, backDataAge);
    const bool leftFresh = updateSide(TOF4Walls::LEFT, data.left, validData.left, leftDataAge);
    const bool rightFresh = updateSide(TOF4Walls::RIGHT, data.right, validData.right, rightDataAge);
    parkingRightSamplePending = rightFresh;
    hasFreshData |= leftFresh | rightFresh;

    invalidateStaleSensorData();

    if (taskStatus == TASK::GO_STRAIGHT_TO_EDGE || taskStatus == TASK::GET_CLOSE_TO_EDGE) {
        const uint32_t nowMs = millis();
        if (leftFresh) {
            openDirectionMonitor.observe(OpenDirectionMonitor::Side::LEFT,
                validData.left, validData.left < MAX_VALID_DISTANCE, nowMs);
        }
        if (rightFresh) {
            openDirectionMonitor.observe(OpenDirectionMonitor::Side::RIGHT,
                validData.right, validData.right < MAX_VALID_DISTANCE, nowMs);
        }
    }

    refreshDebugDisplay(); // HCI limits frames to 100 ms and sends one small packet.

    return hasFreshData;
}

bool Robot::updateSide(TOF4Walls::Side side, uint16_t& rawDistance,
                       uint16_t& filteredDistance, elapsedMillis& dataAge){
    if (!tofs.hasFreshData(side)) {
        return false;
    }

    dataAge = 0;
    int16_t distance = tofs.getDistance(side);

    if (distance < 0) {
        rawDistance = INVALID_DISTANCE;
        filteredDistance = INVALID_DISTANCE;
        return true;
    }

    rawDistance = static_cast<uint16_t>(distance);
    filteredDistance = rawDistance < MAX_VALID_DISTANCE
        ? rawDistance
        : INVALID_DISTANCE;

    if(filteredDistance != INVALID_DISTANCE){
        if(side == TOF4Walls::LEFT){
            lastUsefulLeftDistance = filteredDistance;
        }
        else if(side == TOF4Walls::RIGHT){
            lastUsefulRightDistance = filteredDistance;
        }
    }
    return true;
}

void Robot::invalidateStaleSensorData(){
    if (frontDataAge > SENSOR_DATA_TIMEOUT_MS) {
        data.front = INVALID_DISTANCE;
        validData.front = INVALID_DISTANCE;
    }
    if (backDataAge > SENSOR_DATA_TIMEOUT_MS) {
        data.back = INVALID_DISTANCE;
        validData.back = INVALID_DISTANCE;
    }
    if (leftDataAge > SENSOR_DATA_TIMEOUT_MS) {
        data.left = INVALID_DISTANCE;
        validData.left = INVALID_DISTANCE;
    }
    if (rightDataAge > SENSOR_DATA_TIMEOUT_MS) {
        data.right = INVALID_DISTANCE;
        validData.right = INVALID_DISTANCE;
    }
}

void Robot::refreshDebugDisplay(){
    const char* state = finish ? "FINISHED" :
                        recoveryTurn ? "RECOVERY" : taskName(taskStatus);
    // Only complete, valid camera packets update receivedAtMs.
    const bool cameraUartOk = vision.receivedAtMs != 0 &&
        static_cast<uint32_t>(millis() - vision.receivedAtMs) <= CAMERA_DATA_TIMEOUT_MS;
    const int16_t obstacleBaseYPx = cameraUartOk && vision.obstacleDetected &&
        ObstacleEvasion::validPosition(vision.obstacleX, vision.obstacleY) &&
        ObstacleEvasion::validColor(vision.obstacleColor)
        ? static_cast<int16_t>(vision.obstacleY) : -1;
    ui.showDebug(state,
                 data.front, data.left, data.right, data.back,
                 imu.getYaw(), imu.setPoint, move.controller.getDistanceMM(), cameraUartOk,
                 obstacleBaseYPx);
}

void Robot::printData(){
#if DEBUG_TANGENT_EVASION
    return; // Use the structured evasion trace instead of the per-loop X print.
#endif
   /* Serial.print("validData { front: ");
    Serial.print(validData.front);
    Serial.print(", left: ");
    Serial.print(validData.left);
    Serial.print(", right: ");
    Serial.print(validData.right);
    Serial.print(", back: ");
    Serial.print(validData.back);
    Serial.println(" }");*/
    //Serial.println(move.controller.getDistanceMM());
    Serial.println(vision.obstacleX);
}

void Robot::steerByStanley(float stanleyWallGain,float stanleyHeadingGain){
    if(this->direction == DIRECTIONS::CLOCKWISE){
        float stanleyTheta = tc.stanley(wallDistance - validData.left,-imu.getError(),float(move.getCurrentSpeed()),    stanleyWallGain, stanleyHeadingGain);
        ackermann.setSteeringAngle(-stanleyTheta);
    }
    else{
        float stanleyTheta = tc.stanley(wallDistance - validData.right,imu.getError(),float(move.getCurrentSpeed()), stanleyWallGain, stanleyHeadingGain);
        ackermann.setSteeringAngle(stanleyTheta);
    }
}

void Robot::beginData(){
    this->validData.front = MAX_VALID_DISTANCE;
    this->validData.left = MAX_VALID_DISTANCE;
    this->validData.right = MAX_VALID_DISTANCE;
    this->validData.back = MAX_VALID_DISTANCE;
}

void Robot::begin(){
    this->ui.begin();
    this->beginComms();
    delay(1000);
    this->ackermann.begin();
    this->beginData();

    while (this->ui.buttonRead() == false) {
    if(this->updateSensors() == true){
    this->ui.neoColor(0,255,0);
    }
    }
    this->ui.neoColor(0,0,255);
    this->ui.buzzSound(1);
    this->imu.setSetPoint(0); 
}

void Robot::decideDirParking(){
    if (obstacleDirectionKnown || !parkingRightSamplePending) {
        return;
    }
    // Consume each sensor frame once, even when it contains an invalid distance.
    parkingRightSamplePending = false;
    if (validData.right >= PARKING_DIRECTION_MAX_DISTANCE_MM) {
        return;
    }

    parkingRightDistanceSum += validData.right;
    if (++parkingRightSampleCount < PARKING_DIRECTION_TOF_SAMPLES) {
        return;
    }

    const float averageMm = static_cast<float>(parkingRightDistanceSum) /
                            parkingRightSampleCount;
    direction = averageMm < 200.0f
        ? DIRECTIONS::COUNTERCLOCKWISE
        : DIRECTIONS::CLOCKWISE;
    obstacleDirectionKnown = true;

}
void Robot::decideDir(){
    if (taskStatus == TASK::GET_CLOSE_TO_EDGE) {
        const auto gap = openDirectionMonitor.gap(millis());
        if (gap == OpenDirectionMonitor::Gap::LEFT) {
            direction = DIRECTIONS::COUNTERCLOCKWISE;
            return;
        }
        if (gap == OpenDirectionMonitor::Gap::RIGHT) {
            direction = DIRECTIONS::CLOCKWISE;
            return;
        }
    }

    uint16_t leftDistance = validData.left;
    uint16_t rightDistance = validData.right;

    bool leftIsValid = leftDistance < 1000;
    bool rightIsValid = rightDistance < 1000;

    if(!leftIsValid && !rightIsValid){
        leftDistance = lastUsefulLeftDistance;
        rightDistance = lastUsefulRightDistance;

        // If neither side has ever been measured, keep the configured default.
        if(leftDistance > MAX_VALID_DISTANCE &&
           rightDistance > MAX_VALID_DISTANCE){
            return;
        }
    }

    if(rightDistance > leftDistance){
        direction = DIRECTIONS::CLOCKWISE;
    }
    else{
        direction = DIRECTIONS::COUNTERCLOCKWISE;
    }/*
    if(lineId == 2){
        direction = DIRECTIONS::CLOCKWISE;
    }
    else{
        direction = DIRECTIONS::COUNTERCLOCKWISE;
    }*/
}

const char* Robot::taskName(TASK task){
    switch (task) {
        case TASK::UNDEFINED:          return "UNDEFINED";
        case TASK::GO_STRAIGHT_TO_EDGE:return "GO_STRAIGHT";
        case TASK::GET_CLOSE_TO_EDGE:  return "GET_CLOSE";
        case TASK::FOLLOW_WALL:        return "FOLLOW_WALL";
        case TASK::FOLLOW_UNTIL_EDGE:  return "FOLLOW_EDGE";
        case TASK::OPEN_TURN:          return "OPEN_TURN";
        case TASK::OPEN_ENDING:        return "OPEN_END";
        case TASK::FINISHED:           return "FINISHED";
        case TASK::DECIDE_DIR_PARKING: return "PARKING_DIR";
        case TASK::DECIDE_DIR_OBSTACLES:return "FIND_PARKING";
        case TASK::EVADE_UNTIL_EDGE:   return "EVADE";
        case TASK::POST_OBSTACLE_STRAIGHT:return "POST_OBSTACLE";
        case TASK::STRAIGHT_TO_SECTION_END:return "SECTION_END";
        case TASK::APPROACH_BLUE_LINE: return "APPROACH_LINE";
        case TASK::REVERSE_AFTER_BLUE_LINE:return "REVERSE_LINE";
        case TASK::FORWARD_AFTER_REVERSE:return "FORWARD_LINE";
        case TASK::PARKING_INIT:       return "PARKING_INIT";
        case TASK::INITIAL_PARK_OBSTACLE:return "INITIAL_BLOCK";
        case TASK::FOLLOW_WALL_UNTIL_PARKING:return "FIND_FINAL_PARK";
        case TASK::PARALLEL_PARKING:   return "PARALLEL_PARK";
        case TASK::FAST_TURN:          return "FAST_TURN";
        default:                       return "UNKNOWN";
    }
}

void Robot::changeTask(TASK newTask){
    if (taskStatus == newTask) {
        return;
    }
    validData.front = INVALID_DISTANCE;

    previousTaskStatus = taskStatus;
    taskStatus = newTask;

    Serial.print("[STATE] ");
    Serial.print(taskName(previousTaskStatus));
    Serial.print(" -> ");
}

void Robot::setImuSetPoint(){
    int dirMultiplier = 0;
    direction == DIRECTIONS::COUNTERCLOCKWISE? dirMultiplier = 1: dirMultiplier = -1;
    int newOffset = 90 * dirMultiplier;
    initialSetPoint = wrap180(initialSetPoint + newOffset);
    imu.setSetPoint(initialSetPoint);
}

void Robot::executeTaskOpen(){
    //verify if rutine is ended
    if(finish == true){
        move.controller.brake();
        return;
    }    
    if(taskStatus == TASK::UNDEFINED){
        setGoStraightToEdge();
    }
    else if(taskStatus == TASK::GO_STRAIGHT_TO_EDGE){
        executeGoStraightToEdge();
    }
    else if( taskStatus == TASK::GET_CLOSE_TO_EDGE){
        executeGetCloseToEdge();
    }
    else if(taskStatus == TASK::OPEN_TURN){
        executeOpenTurn();
    }
    else if(taskStatus == TASK::FOLLOW_WALL){
        executeFollowWall();
    }
    else if(taskStatus == TASK::AFTER_CROSS){
        executeAfterCross();
    }
    else if(taskStatus == TASK::CROSS_OPEN){
        executeStopCross();
    }
    else if(taskStatus == TASK::FOLLOW_UNTIL_EDGE){
        executeFollowUntilEdge();
    }
    else if(taskStatus == TASK::OPEN_ENDING){
        executeOpenEnding();
    }
}


void Robot::executeGoStraightToEdge(){
    float error = imu.getError();
    float theta = error * 1.0f;
    ackermann.setSteeringAngle(theta);
    if(move.updateCM()){
        setGetCloseToEdge();
    }
}

void Robot::setGoStraightToEdge(){
    openDirectionMonitor.begin(millis());
    changeTask(TASK::GO_STRAIGHT_TO_EDGE);
    move.setTask(OPEN_INITIAL_STRAIGHT_PROFILE);
}


void Robot::executeGetCloseToEdge(){
    move.driveAtPWM(EDGING_PWM);
    if(validData.front < EDGING_TARGET_DISTANCE){
        decideDir();
        move.driveAtPWM(INITIAL_REVERSE_PWM);
        delay(INITIAL_REVERSE_TIME);
        setOpenTurn();
        setImuSetPoint();
    }
}

void Robot::setGetCloseToEdge(){
    changeTask(TASK::GET_CLOSE_TO_EDGE);
}


void Robot::executeFollowWall(){
    if(direction == DIRECTIONS::CLOCKWISE){
        float stanleyTheta = tc.stanley(wallDistance - validData.left,-imu.getError(),float(move.getCurrentSpeed()), 0.005f, 1.0f);
        ackermann.setSteeringAngle(-stanleyTheta);
        Serial.print("stanleyTheta: ");
        Serial.println(stanleyTheta);
    }
    else{
        float stanleyTheta = tc.stanley(wallDistance - validData.right,imu.getError(),float(move.getCurrentSpeed()), 0.005f, 1.0f);
        ackermann.setSteeringAngle(stanleyTheta);
        Serial.print("stanleyTheta: ");
        Serial.println(stanleyTheta);
    }
    if(vision.lineId == 1 && doCross|| vision.lineId == 2 && doCross){
        setStopCross();
        return;
    }
    if(move.updateCM()){
        setFollowUntilEdge();
    }
}

void Robot::setFollowWall(){
    changeTask(TASK::FOLLOW_WALL);
    move.setTask(OPEN_FOLLOW_WALL_PROFILE);
}


void Robot::executeFollowUntilEdge(){
    if (move.getCurrentSpeed() >= 0) {
        steerByStanley(0.002f, 1.0f);
    }

    frontDistance = validData.front;
    int innerWall = 0;
    if(direction == DIRECTIONS::COUNTERCLOCKWISE){
        innerWall = data.left;
    }
    else{
        innerWall = data.right;
    }
    if(frontDistance < 250 && innerWall > 2000){
        move.driveAtPWM(FOLLOW_WALL_RECOVERY_PWM);
        delay(1000);
        move.controller.brake();
        delay(100);
        move.driveAtPWM(0);
        delay(100);
        validData.front = MAX_VALID_DISTANCE;
        setOpenTurn();
        setImuSetPoint();
        return;
    }
    else if(frontDistance < TURN_MAX_DISTANCE_MM && frontDistance > TURN_MIN_DISTANCE_MM && innerWall > 1000){
        setOpenTurn();
        setImuSetPoint();
        return;
    }
    else if( frontDistance > CRUISE_MIN_DISTANCE_MM || innerWall < INNER_WALL_MAX_DISTANCE_TO_CRUISE_MM){
        move.driveAtSpeed(OPEN_CRUISE_SPEED_CONTROL, move.getCurrentSpeed());
        return;
    }
    move.driveAtPWM(FOLLOW_WALL_RECOVERY_PWM);
    delay(500);
    validData.front = MAX_VALID_DISTANCE;
}

void Robot::setFollowUntilEdge(){
    changeTask(TASK::FOLLOW_UNTIL_EDGE);
}


void Robot::executeOpenTurn(){
    float error = imu.getError();
    if(abs(error) < OPEN_TURN_ERROR_THRESHOLD_DEG){
        if(lapCount != 11){
            setFollowWall();
            lapCount++;
        }
        else{
            setOpenEnding();
        }
    }
    float theta = 0;
    if(direction == DIRECTIONS::COUNTERCLOCKWISE){
        theta = imu.getError() * OPEN_TURN_STEERING_GAIN;
    }
    else{
        theta = imu.getError() * OPEN_TURN_STEERING_GAIN;
    }
    ackermann.setSteeringAngle(theta);
    move.driveAtPWM(OPEN_TURN_PWM);
}

void Robot::setOpenTurn(){
    changeTask(TASK::OPEN_TURN);
}

void Robot::executeStopCross(){
    if (stopCross < 3000){
        move.smoothBrake(1000);
    }
    else{
        setAfterCross();
    }
}

void Robot::setStopCross(){
    changeTask(TASK::CROSS_OPEN);
    stopCross = 0;
}
void Robot::executeAfterCross(){
    if(direction == DIRECTIONS::CLOCKWISE){
        float stanleyTheta = tc.stanley(wallDistance - validData.left,-imu.getError(),float(move.getCurrentSpeed()), 0.005f, 1.0f);
        ackermann.setSteeringAngle(-stanleyTheta);
        Serial.print("stanleyTheta: ");
        Serial.println(stanleyTheta);
    }
    else{
        float stanleyTheta = tc.stanley(wallDistance - validData.right,imu.getError(),float(move.getCurrentSpeed()), 0.005f, 1.0f);
        ackermann.setSteeringAngle(stanleyTheta);
        Serial.print("stanleyTheta: ");
        Serial.println(stanleyTheta);
    }
    if(move.updateCM()){
        setFollowUntilEdge();
    }
}

void Robot::setAfterCross(){
    changeTask(TASK::AFTER_CROSS);
    stopCross = 0;
    move.setTask(CROSS_PROFILE);
}

void Robot::executeOpenEnding(){
    if(direction == DIRECTIONS::CLOCKWISE){
        float stanleyTheta = tc.stanley(wallDistance - validData.left,-imu.getError(),float(move.getCurrentSpeed()), 0.0015f, 1.0f);
        ackermann.setSteeringAngle(-stanleyTheta);
        Serial.print("stanleyTheta: ");
        Serial.println(stanleyTheta);
    }
    else{
        float stanleyTheta = tc.stanley(wallDistance - validData.right,imu.getError(),float(move.getCurrentSpeed()), 0.0015f, 1.0f);
        ackermann.setSteeringAngle(stanleyTheta);
        Serial.print("stanleyTheta: ");
        Serial.println(stanleyTheta);
    }
    if(move.updateCM()){
        finish = true;
        changeTask(TASK::FINISHED);
    }
}

void Robot::setOpenEnding(){
    changeTask(TASK::OPEN_ENDING);
    move.setTask(OPEN_ENDING_PROFILE);
}

// Obstacle avoidance states

void Robot::executeTaskObstacles(){
    // Boolean to finish robot movement
    if(finish == true){
        tc.resetDepthGain();
        move.controller.brake();
        return;
    }
    // Preserve the current wall/ROI policy, including in the new straight states.
    shouldHaveFilter = !(direction == DIRECTIONS::COUNTERCLOCKWISE
        ? validData.right < 400 : validData.left < 400);
    if (cameraCommand != 0 && vision.commandEpoch != cameraCommandEpoch &&
        cameraCommandAge >= 100) {
        sendObstacleCameraCommand();
    }
    const uint8_t cameraRoi = taskStatus == TASK::INITIAL_PARK_OBSTACLE ? 2
        : (wallFilter > 2000 && shouldHaveFilter
            ? (direction == DIRECTIONS::CLOCKWISE ? 4 : 1)
            : (roiChangeTimer > 750 ? 3 : 2));
    // Leave UART bandwidth for target lifecycle commands instead of flooding it.
    if (cameraRoi != cameraLastRoi || cameraRoiAge >= 100) {
        CAM_SERIAL.write(cameraRoi);
        cameraLastRoi = cameraRoi;
        cameraRoiAge = 0;
    }
    if(taskStatus == TASK::UNDEFINED){
        obstacleDirectionKnown = false;
        parkingDirectionSamples = 0;
        // Require new packets after starting, not an image saved before the button.
        parkingDirectionLastFrameMs = vision.receivedAtMs;
        parkingSearchAge = 0;
        wallFilter = 0;
        parkingRightDistanceSum = 0;
        parkingRightSampleCount = 0;
        parkingRightSamplePending = false; // Start with frames received after entry.
        changeTask(TASK::DECIDE_DIR_PARKING);
    }
    if(taskStatus == TASK::DECIDE_DIR_PARKING){
        move.controller.brake();
        decideDirParking();
        if(obstacleDirectionKnown){
            setParkingInit();
        }
        return;
    }
    if(taskStatus == TASK::DECIDE_DIR_OBSTACLES){
        decideDirObstacles();
        return;
    }
    if(recoveryTurn){
        exceuteRecoveryTurn();
        if(recoveryTurn){
            return;
        }
    }
    if (taskStatus == TASK::PARKING_INIT){
        executeParkingInit();
    }
    else if(taskStatus == TASK::EVADE_UNTIL_EDGE){
        executeEvadeUntilEdge();
    }
    else if(taskStatus == TASK::POST_OBSTACLE_STRAIGHT){
        executePostObstacleStraight();
    }
    else if(taskStatus == TASK::STRAIGHT_TO_SECTION_END){
        executeStraightToSectionEnd();
    }
    else if(taskStatus == TASK::APPROACH_BLUE_LINE){
        executeApproachBlueLine();
    }

    else if(taskStatus == TASK::REVERSE_AFTER_BLUE_LINE){
        executeReverseAfterBlueLine();
    }

    else if(taskStatus == TASK::FORWARD_AFTER_REVERSE){
        executeForwardAfterReverse();
    }
    else if(taskStatus == TASK::OBSTACLES_ENDING){
        executeObstaclesEnding();
    }
    else if(taskStatus == TASK::INITIAL_PARK_OBSTACLE){
        executeInitialParkObstacle();
    }
    else if(taskStatus == TASK::PARALLEL_PARKING){
        executeParallelParking();
    }
    else if(taskStatus == TASK::FOLLOW_WALL_UNTIL_PARKING){
        executeFollowWallUntilParking();
    }
    else if(taskStatus == TASK::FAST_TURN){
        executeFastTurn();
    }
    else if(taskStatus == TASK::FINAL_ADJUSTMENT){
        executeFinalAdjustment();
    }
}

void Robot::decideDirObstacles(){
    if (obstacleDirectionKnown) return;

    const bool cameraDataFresh = vision.receivedAtMs != 0 &&
        static_cast<uint32_t>(millis() - vision.receivedAtMs) <= CAMERA_DATA_TIMEOUT_MS;
    if (!cameraDataFresh) {
        parkingDirectionSamples = 0;
    }
    else if (vision.receivedAtMs != parkingDirectionLastFrameMs) {
        parkingDirectionLastFrameMs = vision.receivedAtMs;
        const int imageOffset = int(vision.wallX) - VISION_WIDTH / 2;
        if (!vision.wallDetected ||
            !ObstacleEvasion::validPosition(vision.wallX, vision.wallY) ||
            abs(imageOffset) <= PARKING_DIRECTION_CENTER_MARGIN_PX) {
            parkingDirectionSamples = 0;
        }
        else {
            // Camera rotated 180 degrees: image-left means parking on robot-right.
            const DIRECTIONS candidate = imageOffset < 0
                ? DIRECTIONS::COUNTERCLOCKWISE : DIRECTIONS::CLOCKWISE;
            if (parkingDirectionSamples == 0 || candidate != parkingDirectionCandidate) {
                parkingDirectionCandidate = candidate;
                parkingDirectionSamples = 1;
            }
            else if (parkingDirectionSamples < PARKING_DIRECTION_CONFIRM_SAMPLES) {
                ++parkingDirectionSamples;
            }
            if (parkingDirectionSamples >= PARKING_DIRECTION_CONFIRM_SAMPLES) {
                direction = parkingDirectionCandidate;
                obstacleDirectionKnown = true;
                move.driveAtPWM(0);
                move.controller.resetTicks();
                roiChangeTimer = 0;
                setEvadeUntilEdge();
                return;
            }
        }
    }

    // Same reverse heading correction as the existing reverse maneuver.
    ackermann.setSteeringAngle(-imu.getError());
    const bool rearWallClose = validData.back < PARKING_SEARCH_REAR_STOP_MM;
    const bool searchTimedOut = parkingSearchAge >= PARKING_SEARCH_TIMEOUT_MS;
    move.driveAtPWM(rearWallClose || searchTimedOut ? 0 : PARKING_SEARCH_REVERSE_PWM);
}

void Robot::exceuteRecoveryTurn(){
    if(recoveryTurn){
        if(recoverySteering < OBSTACLES_RECOVERY_TIME_MS){ // add constant
            ackermann.setSteeringAngle(recoveryAngle);
            move.driveAtPWM(-OBSTACLES_PWM_DRIVE + 20);
        }
        else{

            elapsedMillis WTF;
            WTF = 0;
            while(WTF < 500){
                ackermann.setSteeringAngle(-recoveryAngle);
                move.driveAtPWM(0);
            }
            CAM_SERIAL.flush();
            delay(100); 
            recoveryTurn = false;
        }
    }
}

void Robot::setRecoveryTurn(float steeringTarget){
    tc.resetDepthGain();
    elapsedMillis WTF;
    recoveryTurn = true;
    recoveryAngle = -steeringTarget;
    if(recoveryAngle < 0){
        recoveryAngle -= 15;
    }
    else{
        recoveryAngle += 15;
    }
    WTF = 0;
    while(WTF < 1000){
        ackermann.setSteeringAngle(recoveryAngle);
        //move.driveAtPWM(0);
        move.controller.brake();
    }
    recoverySteering = 0;
}

void Robot::sendObstacleCameraCommand(){
    const uint8_t command[] = {OPENMV_COMMAND_PREFIX, cameraCommand,
        cameraCommandEpoch, static_cast<uint8_t>(cameraCommandTarget >> 8),
        static_cast<uint8_t>(cameraCommandTarget & 0xFF)};
    CAM_SERIAL.write(command, sizeof(command));
    cameraCommandAge = 0;
}

void Robot::requestObstacleCamera(uint8_t command, uint16_t targetId){
    cameraCommand = command;
    cameraCommandTarget = targetId;
    ++cameraCommandEpoch;
    sendObstacleCameraCommand();
}

bool Robot::obstacleCameraReady() const{
    return vision.receivedAtMs != 0 &&
        static_cast<uint32_t>(millis() - vision.receivedAtMs) <= CAMERA_DATA_TIMEOUT_MS &&
        vision.commandEpoch == cameraCommandEpoch;
}

bool Robot::hasTrackedObstacle() const{
    return obstacleCameraReady() && !sectionObstaclesComplete &&
        vision.obstacleState == ObstacleTrackingState::TRACK &&
        vision.obstacleDetected && vision.obstacleId != 0 &&
        vision.obstacleId != releasedObstacleId &&
        ObstacleEvasion::validPosition(vision.obstacleX, vision.obstacleY) &&
        ObstacleEvasion::validColor(vision.obstacleColor);
}

void Robot::beginObstacleSection(){
    sectionStartDistanceMm = move.controller.getAbsoluteDistanceMM();
    postObstacleReacquireRequested = false;
    sectionObstaclesComplete = false;
    passingObstacleId = 0;
    passingObstacleColor = 0;
    lastPassedObstacleColor = 0;
    currentSectionObstacleId = 0;
    releasedObstacleId = 0;
    obstacleWasNear = false;
    obstaclePassSamples = 0;
    obstacleEmptySamples = 0;
    passLastFrame = vision.obstacleFrameSequence;
    straightLastFrame = vision.obstacleFrameSequence;
    requestObstacleCamera(OPENMV_RESET_TRACKER);
}

float Robot::obstacleSectionDistanceMm(){
    return fmaxf(0.0f, sectionStartDistanceMm - move.controller.getAbsoluteDistanceMM());
}

bool Robot::checkObstacleSectionEnd(){
    const float distanceMm = obstacleSectionDistanceMm();
    const bool cameraFresh = vision.receivedAtMs != 0 &&
        static_cast<uint32_t>(millis() - vision.receivedAtMs) <= CAMERA_DATA_TIMEOUT_MS;
    const bool lineVisible = cameraFresh && vision.blueLineDetected;
    if (lineVisible != blueLineLastSample) {
        blueLineLastSample = lineVisible;
        blueLineStableAge = 0;
    }
    const bool lineFilterReady = lapCount == 0 || distanceMm >= BLUE_LINE_REARM_DISTANCE_MM;
    if (distanceMm >= sectionDistanceMm || distanceMm >= 1000 && lapCount == 0 ||
        (lineVisible && blueLineArmed && lineFilterReady && blueLineStableAge >= 30 )) {
        setApproachBlueLine();
        return true;
    }
    if (!lineVisible && !blueLineArmed && blueLineStableAge >= BLUE_LINE_STABLE_TIME_MS &&
        distanceMm >= BLUE_LINE_REARM_DISTANCE_MM) {
        blueLineArmed = true;
    }
    // Shared by evasion and both straight states. Once classified as belonging
    // to the next section, do not reacquire it as its base gets closer.
    if (distanceMm > OBSTACLE_LAST_PASS_DISTANCE_MM && hasTrackedObstacle() &&
        vision.obstacleY > OBSTACLE_NEXT_SECTION_MIN_BASE_Y_PX) {
        sectionObstaclesComplete = true;
        requestObstacleCamera(OPENMV_DISABLE_TRACKER);
        setStraightToSectionEnd();
        driveObstacleStraight();
        return true; // Transition handled; do not run evasion in this iteration.
    }
    return false;
}

bool Robot::isObstaclePassed(bool correctSide){
    // Count actual observations of the same target; UART retries and held images
    // must not turn a single clearance sample into a completed pass.
    if (!obstacleCameraReady()) {
        obstaclePassSamples = 0;
        obstacleWasNear = false;
        return false;
    }
    if (vision.obstacleFrameSequence != passLastFrame) {
        passLastFrame = vision.obstacleFrameSequence;
        if (hasTrackedObstacle()) {
            if (passingObstacleId != vision.obstacleId) {
                passingObstacleId = vision.obstacleId;
                obstaclePassSamples = 0;
                obstacleWasNear = false;
            }
            passingObstacleColor = vision.obstacleColor;
            if (!obstacleWasNear && vision.obstacleY <= OBSTACLE_PASS_NEAR_Y_PX) {
                obstacleWasNear = true;
                obstacleNearStartMm = obstacleSectionDistanceMm();
            }
            if (obstacleWasNear && correctSide && vision.obstacleY <= OBSTACLE_PASS_NEAR_Y_PX) {
                if (obstaclePassSamples < OBSTACLE_PASS_CONFIRM_FRAMES) ++obstaclePassSamples;
            } else {
                obstaclePassSamples = 0;
            }
        } else if (vision.obstacleState != ObstacleTrackingState::RECOVER ||
                   vision.obstacleId != passingObstacleId) {
            obstaclePassSamples = 0;
            obstacleWasNear = false;
        }
    }
    // A brief loss can retain already established clearance, but cannot establish it.
    return obstacleWasNear && obstaclePassSamples >= OBSTACLE_PASS_CONFIRM_FRAMES &&
        fabsf(imu.getError()) < ObstacleEvasion::MAX_PASS_HEADING_ERROR_DEG &&
        obstacleSectionDistanceMm() - obstacleNearStartMm >= OBSTACLE_PASS_ADVANCE_MM;
}

void Robot::driveObstacleStraight(){
    float steering = imu.getError() * NO_OBSTACLE_IMU_GAIN;
    const bool cameraFresh = vision.receivedAtMs != 0 &&
        static_cast<uint32_t>(millis() - vision.receivedAtMs) <= CAMERA_DATA_TIMEOUT_MS;
    const float parkingSteering = cameraFresh && vision.wallDetected
        ? ObstacleEvasion::parkingSteering(vision.wallX, vision.wallY,
            direction == DIRECTIONS::CLOCKWISE, obstacleDirectionKnown) : 0.0f;
    // Preserve the existing parking/side-wall overrides while following the IMU.
    if (parkingSteering != 0.0f) steering = parkingSteering;
    else if (validData.left < SIDE_WALLS_ACTIVATION_DISTANCE_MM) steering = -SIDE_WALLS_STEERING_ANGLE_DEG;
    else if (validData.right < SIDE_WALLS_ACTIVATION_DISTANCE_MM) steering = SIDE_WALLS_STEERING_ANGLE_DEG;
    ackermann.setSteeringAngle(steering);
    move.driveAtPWM(OBSTACLE_DRIVE_PWM);
}

void Robot::setPostObstacleStraight(){
    // Evaluate the rule at the confirmed pass, not after the additional straight.
    lastPassedObstacleColor = passingObstacleColor;
    postObstacleStartMm = obstacleSectionDistanceMm();
    postObstacleReacquireRequested = false;
    releasedObstacleId = passingObstacleId;
    obstaclePassSamples = 0;
    obstacleWasNear = false;
    obstacleEmptySamples = 0;
    straightLastFrame = vision.obstacleFrameSequence;
    tc.resetTangentEvasion(imu.getError());
    if (postObstacleStartMm > OBSTACLE_LAST_PASS_DISTANCE_MM) {
        sectionObstaclesComplete = true;
        requestObstacleCamera(OPENMV_DISABLE_TRACKER);
        setStraightToSectionEnd();
    } else {
        requestObstacleCamera(OPENMV_RELEASE_TARGET, releasedObstacleId);
        changeTask(TASK::POST_OBSTACLE_STRAIGHT);
    }
    driveObstacleStraight();
}

void Robot::executePostObstacleStraight(){
    if (checkObstacleSectionEnd()) return;
    if (!postObstacleReacquireRequested) {
        const bool straightDone = obstacleSectionDistanceMm() - postObstacleStartMm >= POST_OBSTACLE_STRAIGHT_MM;
        const float x = float(vision.obstacleX) - VISION_WIDTH / 2.0f;
        const bool urgentTarget = hasTrackedObstacle() &&
            sqrtf(x * x + float(vision.obstacleY) * vision.obstacleY) < OBSTACLE_CLOSE_RECOVERY_DISTANCE_PX;
        if (!straightDone && !urgentTarget) {
            driveObstacleStraight();
            return;
        }
        move.controller.brake();
        // Finish the release handshake before replacing its pending UART command.
        if (!obstacleCameraReady()) return;
        postObstacleReacquireRequested = true;
        obstacleEmptySamples = 0;
        straightLastFrame = vision.obstacleFrameSequence;
        requestObstacleCamera(OPENMV_REACQUIRE_TARGET);
        return;
    }

    // Stay stopped after requesting a new lock, including an urgent early search.
    if (!obstacleCameraReady()) {
        obstacleEmptySamples = 0;
        move.controller.brake();
        return;
    }
    if (hasTrackedObstacle()) {
        setEvadeUntilEdge();
        executeEvadeUntilEdge();
        return;
    }
    // Count only empty SEARCH frames after the new-search acknowledgement.
    // Confirmation, recovery or a disconnected camera are not proof of a clear path.
    if (straightLastFrame != vision.obstacleFrameSequence) {
        straightLastFrame = vision.obstacleFrameSequence;
        if (vision.obstacleState == ObstacleTrackingState::SEARCH && !vision.obstacleDetected) {
            if (obstacleEmptySamples < OBSTACLE_EMPTY_CONFIRM_FRAMES) ++obstacleEmptySamples;
        } else {
            obstacleEmptySamples = 0;
        }
    }
    if (obstacleEmptySamples >= OBSTACLE_EMPTY_CONFIRM_FRAMES) {
        setStraightToSectionEnd();
        driveObstacleStraight();
    } else {
        move.controller.brake();
    }
}

void Robot::setStraightToSectionEnd(){
    tc.resetTangentEvasion(imu.getError());
    changeTask(TASK::STRAIGHT_TO_SECTION_END);
}

void Robot::executeStraightToSectionEnd(){
    if (checkObstacleSectionEnd()) return;
    if (!sectionObstaclesComplete && hasTrackedObstacle()) {
        setEvadeUntilEdge();
        executeEvadeUntilEdge();
        return;
    }
    if (!sectionObstaclesComplete && !obstacleCameraReady()) {
        move.controller.brake();
        return;
    }
    driveObstacleStraight();
}

void Robot::executeEvadeUntilEdge(){
        if (checkObstacleSectionEnd()) return;
        float imuError = imu.getError();

        bool cameraDataFresh = vision.receivedAtMs != 0 &&
            static_cast<uint32_t>(millis() - vision.receivedAtMs) <=
                CAMERA_DATA_TIMEOUT_MS;
        bool validObstacle = hasTrackedObstacle();
        const float obstacleAngle = validObstacle
            ? degrees(atan2f(vision.obstacleX - VISION_WIDTH/2, vision.obstacleY))
            : 0.0f;
        // Rotated camera: positive bearing is physical left. IMU error is target - yaw,
        // so subtract it to express the obstacle bearing relative to the new section.
        const float obstacleSectionAngle = wrap180(obstacleAngle - imuError);
        const bool previousSectionBearing = validObstacle && !blueLineArmed &&
            (direction == DIRECTIONS::COUNTERCLOCKWISE
                ? obstacleSectionAngle > ObstacleEvasion::PREVIOUS_SECTION_IGNORE_ANGLE_DEG
                : obstacleSectionAngle < -ObstacleEvasion::PREVIOUS_SECTION_IGNORE_ANGLE_DEG);
        if (validObstacle && !previousSectionBearing) {
            currentSectionObstacleId = vision.obstacleId;
        }
        // A current-section target moves toward the image edge as we pass it.
        // Its increasing bearing must not reclassify it as a previous-section block.
        const bool previousSectionObstacle = previousSectionBearing &&
            currentSectionObstacleId != vision.obstacleId;
        const bool correctSide = validObstacle && ObstacleEvasion::canIgnoreObstacle(
            vision.obstacleX, vision.obstacleY, vision.obstacleColor,
            imuError, TAN_EVASION_SECURITY_RADIUS_PX);
        const bool shouldEvade = validObstacle && !correctSide && !previousSectionObstacle;

        if (isObstaclePassed(correctSide && !previousSectionObstacle)) {
            setPostObstacleStraight();
            return;
        }

        const float parkingSteering = cameraDataFresh && vision.wallDetected
            ? ObstacleEvasion::parkingSteering(vision.wallX, vision.wallY,
                direction == DIRECTIONS::CLOCKWISE, obstacleDirectionKnown)
            : 0.0f;
        float steeringTarget = imuError * NO_OBSTACLE_IMU_GAIN;

        if(parkingSteering != 0.0f){
            tc.resetDepthGain();
            steeringTarget = parkingSteering;
        }
        else if(validData.left < SIDE_WALLS_ACTIVATION_DISTANCE_MM){
            tc.resetDepthGain();
            steeringTarget = -SIDE_WALLS_STEERING_ANGLE_DEG;
        }
        else if(validData.right < SIDE_WALLS_ACTIVATION_DISTANCE_MM){
            tc.resetDepthGain();
            steeringTarget = SIDE_WALLS_STEERING_ANGLE_DEG;
        }
        else if(shouldEvade){
            float distanceToObstacle = sqrtf((pow(vision.obstacleX - 160,2))+(pow(vision.obstacleY,2)));
            
            float evasionDirection =
                vision.obstacleColor == GREEN_OBSTACLE ? 1.0f : -1.0f;
            float output = tc.tangentEvasion(
                    imuError,
                    evasionDirection,
                    obstacleAngle,
                    TAN_EVASION_SECURITY_RADIUS_PX,
                    distanceToObstacle,
                    vision.obstacleY
            );
            if(validData.right < 300 && direction == DIRECTIONS::CLOCKWISE && output < 0){
                steeringTarget = steeringTarget;
            }
            else if(validData.left < 300 && direction == DIRECTIONS::COUNTERCLOCKWISE && output > 0){
                steeringTarget = steeringTarget;                
            }
            else{
                steeringTarget = output;
            }
            if(distanceToObstacle < OBSTACLE_CLOSE_RECOVERY_DISTANCE_PX){
                setRecoveryTurn(steeringTarget);
            }

        }
        else{
   
            tc.resetTangentEvasion(imuError);
        }

    ackermann.setSteeringAngle(steeringTarget);
    move.driveAtPWM(OBSTACLE_DRIVE_PWM);
}

void Robot::setEvadeUntilEdge(){
    const bool afterFastTurn = taskStatus == TASK::FAST_TURN;
    if (taskStatus == TASK::PARKING_INIT || taskStatus == TASK::DECIDE_DIR_OBSTACLES ||
        afterFastTurn) {
        // Start section distance after the exit/turn, not from the previous straight.
        roiChangeTimer = 0;
        wallFilter = 0;
        if (afterFastTurn) {
            move.controller.resetTicks();
            blueLineArmed = false;
            blueLineStableAge = 0;
            blueLineLastSample = vision.blueLineDetected;
            // Set the acquisition ROI before re-enabling the camera tracker.
            CAM_SERIAL.write(uint8_t(2));
            cameraLastRoi = 2;
            cameraRoiAge = 0;
        }
        beginObstacleSection();
    }
    tc.resetTangentEvasion(imu.getError());
    changeTask(TASK::EVADE_UNTIL_EDGE);
}

void Robot::executeApproachBlueLine(){
    float steeringTarget = imu.getError();
    if(lapCount != ENDING_LAP){
        move.driveAtPWM(-90);
    }
    else{
        move.driveAtPWM(-60);
    }
    if(validData.left < 300 && validData.right > 250){
        steeringTarget = -SIDE_WALLS_STEERING_ANGLE_DEG;
        
    }
    else if(validData.right < 300 && validData.left > 250){
        steeringTarget = SIDE_WALLS_STEERING_ANGLE_DEG;
    }
    if(validData.front < BLUE_LINE_FRONT_TARGET_MM  && lapCount != ENDING_LAP || blueLineForwardTimeOut > 4000){
        setReverseAfterBlueLine();
    }
    ackermann.setSteeringAngle(steeringTarget);
}

void Robot::setApproachBlueLine(){
    // Stop acquiring targets from the section being left; lines/parking stay active.
    requestObstacleCamera(OPENMV_DISABLE_TRACKER);
    tc.resetDepthGain();
    blueLineArmed = false;
    blueLineStableAge = 0;
    lapCount++;
    ui.buzzSound(4);
    blueLineForwardTimeOut = 0;
    changeTask(TASK::APPROACH_BLUE_LINE);
}

void Robot::executeReverseAfterBlueLine(){
    ackermann.setSteeringAngle(-imu.getError() * 2.0f);
    if(lapCount != ENDING_LAP){
        move.driveAtPWM(90);
    }   
    else{
        move.driveAtPWM(60);
    } 
    if(blueLineReverseAge >= BLUE_LINE_REVERSE_TIME_MS || validData.back < 200.0f && fabsf(imu.getError()) < 3.0f && lapCount != ENDING_LAP){
        setForwardAfterReverse();
   
    }
}

void Robot::setReverseAfterBlueLine(){
    if(direction == DIRECTIONS::CLOCKWISE && lapCount != ENDING_LAP){
        move.driveAtPWM(55);
        delay(10);
    }
    else if(lapCount != ENDING_LAP){
        move.driveAtPWM(65);
        delay(250);
    }  
    setImuSetPoint();
    blueLineReverseAge = 0;
    changeTask(TASK::REVERSE_AFTER_BLUE_LINE);
}

void Robot::executeForwardAfterReverse(){
    ackermann.setSteeringAngle(imu.getError() * 2.0);

    if(lapCount == ENDING_LAP){
        move.driveAtPWM(FINAL_OBSTACLE_DRIVE);   
    }
    else{
        move.driveAtPWM(OBSTACLE_DRIVE_PWM);
    }
    const float forwardDistanceMm =
        fabsf(move.controller.getDistanceMM());

    if(forwardDistanceMm >= POST_REVERSE_STRAIGHT_DISTANCE_MM && lapCount != ENDING_LAP){
        setEvadeUntilEdge();
        roiChangeTimer = 0;

    }
    else if(lapCount >= ENDING_LAP ){
        setFollowWallUntilParking();
    }
}

void Robot::setForwardAfterReverse(){
    move.controller.resetTicks();
    if (lapCount < ENDING_LAP) beginObstacleSection();
    tc.resetTangentEvasion(imu.getError());
    blueLineStableAge = 0;
    blueLineLastSample = vision.blueLineDetected;
    changeTask(TASK::FORWARD_AFTER_REVERSE);
    move.driveAtPWM(OBSTACLE_DRIVE_PWM);
    wallFilter = 0;
    sectionDistanceMm = 2000.0f;
    move.controller.brake();
    delay(100);
}

void Robot::executeObstaclesEnding(){
    if(direction == DIRECTIONS::COUNTERCLOCKWISE){
        if(imu.getError() < 0.1f && imu.getError() > -0.1f || finishMove > 5000){   
            move.driveAtPWM(50);
            delay(3000);   
            move.driveAtPWM(0);
            delay(1500);
            setParallelParking();
        }
        else{
            ackermann.setSteeringAngle(imu.getError() * 2.0);
            move.driveAtPWM(FINAL_OBSTACLE_DRIVE);
        }
    }
    else{
        if(imu.getError() < 0.1f && imu.getError() > -0.1f || finishMove > 5000){
            move.driveAtPWM(70);
            delay(1500);   
            move.driveAtPWM(0);
            delay(1500);
            setParallelParking();

        }
        else{
            ackermann.setSteeringAngle((imu.getError() * 2.0) * -1);
            move.driveAtPWM(-FINAL_OBSTACLE_DRIVE);
        }
    }
}

void Robot::setObstaclesEnding(){
    setImuSetPoint();
    changeTask(TASK::OBSTACLES_ENDING);
    finishMove = 0;
}

void Robot::executeParkingInit(){
    if(direction == DIRECTIONS::CLOCKWISE){
    if(a == 0){
    move.turnByCm(5.3,15,-35);
    a++;
  }
  else if (a == 1){
    move.turnByCm(-5.8,15,35);
    a++;
  }
  else if (a == 2){
    move.turnByCm(18,20,-35);
    a++;
  }
  else if(a == 3){
    move.turnByCm(20,20,0);
    a++;
  }
  else if(a == 4){
    move.turnByCm(25,25,35);
    a++;
  }
  else if(a == 5){
    ackermann.setSteeringAngle(-15);
    delay(1000);
    a++;
  }
  else if(a == 6){
    move.turnByCm(-13,25,-15);
    a++;
  }
else if(a == 7){
    //move.turnByCm(-3,25,0);
    a++;
  }
  else{
    setEvadeUntilEdge();

  }
}
else{
    if(a == 0){
        move.turnByCm(-6,20,-35);
        a++;
  }
  else if(a == 1){
    ackermann.setSteeringAngle(35);
    delay(1000);
        move.turnByCm(5,15,35);
        a++;
    }
    else if(a == 2){
        ackermann.setSteeringAngle(-35);
        delay(1000);
        move.turnByCm(-5,15,-35);
        a++;
    }
    else if(a == 3){
        ackermann.setSteeringAngle(35);
        delay(1000);
        a++;
    }
  else if(a == 4){
    move.turnByCm(15,20,35);
    a++; 
  }
  else if(a == 5){
    move.turnByCm(16,25,-15);
    a++;
  }
  else if(a == 6){

    move.turnByCm(30,25,0);
    a++;
  }
  else if(a == 7){
    move.turnByCm(-30,25,35);
    a++;
  }
  
else if(a == 8){
    delay(400);
    a++;
  }
  else{
    setInitialParkObstacle();
  }
 
}
}

void Robot::setParkingInit(){
    beginObstacleSection();
    changeTask(TASK::PARKING_INIT);
}

void Robot::executeInitialParkObstacle(){
    if (!initObstacleDecisionReady) {
        move.controller.brake();
        if (!obstacleCameraReady()) {
            initObstacleClearSamples = 0;
            initObstacleColorSamples = 0;
            initObstacleLastCameraFrame = vision.obstacleFrameSequence;
            return;
        }
        if (vision.obstacleFrameSequence == initObstacleLastCameraFrame) return;
        initObstacleLastCameraFrame = vision.obstacleFrameSequence;

        const bool trackedObstacle = hasTrackedObstacle();
        const bool nearObstacle = trackedObstacle &&
            vision.obstacleY < INITIAL_PARK_OBSTACLE_MAX_Y_PX;
        // A confirmed far target or an empty SEARCH frame clears this special maneuver.
        // CONFIRM/RECOVER and invalid detections are not proof of an empty path.
        const bool clearFrame = (trackedObstacle && !nearObstacle) ||
            (vision.obstacleState == ObstacleTrackingState::SEARCH && !vision.obstacleDetected);
        if (clearFrame) {
            initObstacleColorSamples = 0;
            if (initObstacleClearSamples < INITIAL_PARK_CLEAR_CAMERA_FRAMES) {
                ++initObstacleClearSamples;
            }
            if (initObstacleClearSamples >= INITIAL_PARK_CLEAR_CAMERA_FRAMES) {
                setApproachBlueLine();
            }
            return;
        }

        initObstacleClearSamples = 0;
        // This first obstacle is never special: use physical color, not height inversion.
        if (!nearObstacle || !ObstacleEvasion::validColor(vision.obstaclePhysicalColor)) {
            initObstacleColorSamples = 0;
            return;
        }
        if (initObstacleColorSamples == 0 || initObstacleId != vision.obstacleId ||
            initObstacleColor != vision.obstaclePhysicalColor) {
            initObstacleId = vision.obstacleId;
            initObstacleColor = vision.obstaclePhysicalColor;
            initObstacleColorSamples = 1;
        } else if (initObstacleColorSamples < INITIAL_PARK_OBSTACLE_CONFIRM_FRAMES) {
            ++initObstacleColorSamples;
        }
        if (initObstacleColorSamples < INITIAL_PARK_OBSTACLE_CONFIRM_FRAMES) return;
        initObstacleDecisionReady = true;
        requestObstacleCamera(OPENMV_DISABLE_TRACKER);
    }

    // Preserve the existing two arcs; keep the confirmed color for the whole maneuver.
    const bool green = initObstacleColor == GREEN_OBSTACLE;
    if (a == 0) {
        if (move.turnByCm(20, 20, green ? 35 : -35)) ++a;
    } else if (a == 1) {
        if (move.turnByCm(20, 20, green ? -35 : 35)) ++a;
    } else {
        lastPassedObstacleColor = initObstacleColor;
        setApproachBlueLine();
    }
}
void Robot::setInitialParkObstacle(){
    move.controller.brake();
    a = 0;
    initObstacleDecisionReady = false;
    initObstacleColor = 0;
    initObstacleId = 0;
    initObstacleColorSamples = 0;
    initObstacleClearSamples = 0;
    initObstacleLastCameraFrame = vision.obstacleFrameSequence;
    changeTask(TASK::INITIAL_PARK_OBSTACLE);
    // Acquire ahead with fresh images after parking, without the side-wall filter.
    CAM_SERIAL.write(uint8_t(2));
    cameraLastRoi = 2;
    cameraRoiAge = 0;
    requestObstacleCamera(OPENMV_RESET_TRACKER);
}

void Robot::executeParallelParking(){
    if(direction == DIRECTIONS::CLOCKWISE){
   if(a == 0){
            move.turnByCm(36,20,0);
            a++;
        }
        else if(a == 1){
            ackermann.setSteeringAngle(35);
            delay(1000);
            a++;
        }
        else if(a == 2){
            move.turnByCm(-16,20,35);
            
            a++;
        }
        else if(a == 3){
            ackermann.setSteeringAngle(20);
            delay(1000);
            a++;

        }
        else if(a == 4){
            move.turnByCm(-4,20,20);
            a++;
        }
        else if(a == 5){
            ackermann.setSteeringAngle(-35);
            delay(1000);
            a++;
        }
        else if(a == 6){
            move.turnByCm(-14,20,-35);
            a++;
        }
        else if(a == 7){
            ackermann.setSteeringAngle(35);
            delay(1000);
            a++;
        }
        else if(a == 8){
            move.turnByCm(4,15,35);
            a++;
        }
        else if(a == 9){
            ackermann.setSteeringAngle(-35);
            delay(1000);
            a++;
            }
        else if(a == 10){
            move.turnByCm(-5,20,-35);
            a++;
        }
        else if(a == 11){
            ackermann.setSteeringAngle(0);
            delay(1000);
            a++;
        }
        else{
            ackermann.setSteeringAngle(0);
            setFinalAdjustment();
        }
    }
    else{
        if(a == 0){
            move.turnByCm(35,20,0);
            a++;
        }
        else if(a == 1){    
            ackermann.setSteeringAngle(-35);
            delay(1000);
            a++;
        }
        else if(a == 2){
            move.turnByCm(-15,20,-35);
            a++;
        }
        else if(a == 3){
            ackermann.setSteeringAngle(-20);
            delay(1000);
            a++;

        }
        else if(a == 4){
            move.turnByCm(-6,20,-20);
            a++;
        }
        else if(a == 5){
            ackermann.setSteeringAngle(35);
            delay(1000);
            a++;
        }
        else if(a == 6){
            move.turnByCm(-14,20,35);
            a++;
        }
        else if(a == 7){
            ackermann.setSteeringAngle(-35);
            delay(1000);
            a++;
        }
        else if(a == 8){
            move.turnByCm(5,15,-35);
            a++;
        }
        else if(a == 9){
            ackermann.setSteeringAngle(35);
            delay(1000);
            a++;
            }
        else if(a == 10){
            move.turnByCm(-4,20,35);
            a++;
        }
        else if(a == 11){
            ackermann.setSteeringAngle(0);
            delay(1000);
            a++;
        }
        else{
            ackermann.setSteeringAngle(0);
            setFinalAdjustment();
        }
    }
}
void Robot::setParallelParking(){
    a = 0;
    changeTask(TASK::PARALLEL_PARKING);
}

void Robot::executeFollowWallUntilParking(){
    if(direction == DIRECTIONS::CLOCKWISE){
        int actualWallDistance = validData.left;
        if(actualWallDistance < 200){
            setParallelParking();
            return;
        }
        if(actualWallDistance < 2000){
            float stanleyTheta = tc.stanley(wallDistance - actualWallDistance,-imu.getError(),float(move.getCurrentSpeed()), STANLEY_GAIN_OBSTACLES, 1.0f);
            ackermann.setSteeringAngle(-stanleyTheta);
            Serial.print("stanleyTheta: ");
            Serial.println(stanleyTheta);
        }
    }
    else{
        int actualWallDistance = validData.right;
        if(actualWallDistance < 200){
            setParallelParking();
            return;
        }
        if(actualWallDistance < 2000){
            float stanleyTheta = tc.stanley(250 - actualWallDistance,imu.getError(),float(move.getCurrentSpeed()), STANLEY_GAIN_OBSTACLES, 1.0f);
            ackermann.setSteeringAngle(stanleyTheta);
            Serial.print("stanleyTheta: ");
            Serial.println(stanleyTheta);
        }
    }
    if(move.updateCM()){
        setParallelParking();
    }
}

void Robot::setFollowWallUntilParking(){
    changeTask(TASK::FOLLOW_WALL_UNTIL_PARKING);
    if(direction == DIRECTIONS::CLOCKWISE){
        move.setTask(OBSTACLE_ENDING_PROFILE_CLOCKWISE);
    }
    else{
        move.setTask(OBSTACLE_ENDING_PROFILE_COUNTERCLOCKWISE);
    }

}

void Robot::setFastTurn(){
    setImuSetPoint();
    tc.resetTangentEvasion(imu.getError());
    changeTask(TASK::FAST_TURN);
    move.driveAtPWM(-120);
    sectionDistanceMm = 1550.0f; // Arbitrary large value to avoid early section end
    ackermann.setSteeringAngle(0);
    if(lapCount != 1){
    delay(300);
    }
}

void Robot::executeFastTurn(){
    const float error = imu.getError();
    if(fabsf(error) < 3.0f){
        // This setter resets the section, camera, line rearm and evasion controller.
        setEvadeUntilEdge();
        ackermann.setSteeringAngle(0);
        move.driveAtPWM(90);
        delay(1000);
        return;
    }
    ackermann.setSteeringAngle(error * 2.0f);
    move.driveAtPWM(-70);
}

void Robot::setFinalAdjustment(){
    changeTask(TASK::FINAL_ADJUSTMENT);

}
void Robot::executeFinalAdjustment(){
    const float error = imu.getError();
    if(fabsf(error) < 5.0f){
       finish = true;
       ackermann.setSteeringAngle(0);
       return; 
    }
    ackermann.setSteeringAngle(error * 2.0f);
    move.driveAtPWM(-40);
}

bool Robot::isParkingInterrupted(){
    if(taskStatus != TASK::PARALLEL_PARKING) return false;

    // a already points to the next step while the distance movement is active.
    float catetoOpuesto = validData.back * sin((fabsf(imu.getError())) * PI / 180);
    if(a == 7 && catetoOpuesto < 50){
        move.cancelMoving();
        return true;
    }
    else if(a == 11 && fabs(imu.getError()) < 3.0f){
        move.cancelMoving();
        ackermann.setSteeringAngle(0);
        finish = true;
        return true;
    }
    return false;
}

bool Robot::doingTask(){
    // Stop before the movement controller can issue another motor command.
    if(finish){
        move.cancelMoving();
        return false;
    }
    if(isParkingInterrupted()) return false;
    return !move.executeMoving();
}
