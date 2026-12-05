import csi
import math
import pyb
import time

from machine import UART


OBSTACLE_THRESHOLDS = [
    (0, 31 , 19, 127, -128, 55),  # Red
    (15, 53, -128, -13, 7, 127) # Green
]

PARKING_WALL_THRESHOLDS = [
    (31, 38, 4, 28, -1, 20)   # Magenta
]

BLUE_LINE_THRESHOLD = [
    (0, 52, -128, 13, -128, -6),  # Blue
    (37, 52, -128, 47, 21, 127) # Orange
]


YELLOW_DETECTION_ROI = (0, 10, 160, 50)

BLACK_WALL_THRESHOLD = [(0, 27, -10, 8, 0, 22)]  # Calibrate for black walls
BLACK_WALL_ROI = (10, 10, 10, 10)
LEFT_BLACK_WALL_ROI = (160, 30, 160, 80)  # Nearby wall region; project toward the pillars
RIGHT_BLACK_WALL_ROI = (0, 30, 160, 80)
WALL_FLOOR_REFERENCE = (160, 4)  # Full-image X; Y relative to the wall crop
MIN_WALL_LINE_LENGTH = 10
MIN_WALL_LINE_HEIGHT = 6
WALL_SAMPLE_DISTANCE = 4
WALL_BOUNDARY_MARGIN = 6  # Pixel tolerance, not distance from the robot
WALL_HOLD_MS = 1000  # Keep each wall after losing it; 0 disables retention

UART_ID = 3
UART_BAUDRATE = 1000000

START_BYTE_HIGH = 0xAA
START_BYTE_LOW = 0x55
# Seven original uint16 coordinates, flags, tracker state, target ID,
# command epoch, XOR checksum. Keep in sync with cameraReceiver.h/.cpp.
PACKET_SIZE = 22
COMMAND_START = 0xA0
COMMAND_RESET = 0x10
COMMAND_RELEASE = 0x11
COMMAND_DISABLE = 0x12
COMMAND_REACQUIRE = 0x13  # Reset the lock while preserving the released-object exclusion.

SEARCH = 0
CONFIRM = 1
TRACK = 2
RECOVER = 3
DISABLED = 4

NOT_FOUND_X = 250
NOT_FOUND_Y = 250

DETECTION_ROI = (11, 30, 298, 90)
NARROW_DETECTION_ROI = (85, 30, 150, 90)
TRACKING_ROI = (11, 30, 298, 145)
BLUE_DETECTION_ROI = (0, 12, 320, 43)

MIN_OBSTACLE_PIXELS = 40
MIN_OBSTACLE_AREA = 40
MIN_WALL_PIXELS = 100
MIN_WALL_AREA = 100
MIN_LINE_PIXELS = 120
MIN_LINE_AREA = 40

MIN_WALL_ASPECT_RATIO = 1.0
OBSTACLE_HOLD_MS = 50  # Brief identity recovery; never report an old position as seen.
OBSTACLE_CONFIRM_FRAMES = 3
OBSTACLE_MATCH_DISTANCE = 70  # Maximum base displacement in pixels
OBSTACLE_MATCH_AMBIGUITY_PX = 8
RELEASED_MATCH_DISTANCE = 30  # Do not let the released object absorb its neighbor.

PRINT_DIAGNOSTICS = False


uart = UART(UART_ID, baudrate=UART_BAUDRATE)


def get_obstacle_base(blob):
    # Camera rotated 180 degrees: the near bounding-box edge is the base.
    # cy is a centroid, so cy-h/2 changes with uneven color segmentation.
    return blob.cx, blob.y


def is_horizontal_parking_wall(blob):
    return blob.w > blob.h * MIN_WALL_ASPECT_RATIO


def find_wall_boundaries(img, color_blobs, wall_roi):
    # White mask pixels represent black walls. Leave the original image unchanged.
    roi_x, roi_y = wall_roi[0], wall_roi[1]
    mask = img.copy(roi=wall_roi)
    mask.binary(BLACK_WALL_THRESHOLD)
    mask.to_grayscale()
    mask_width, mask_height = mask.width(), mask.height()
    # Keep the nearby floor reference at the image center, inside the chosen crop.
    reference_x = max(0, min(mask_width - 1, WALL_FLOOR_REFERENCE[0] - roi_x))
    reference_y = max(0, min(mask_height - 1, WALL_FLOOR_REFERENCE[1]))
    boundaries = [None, None]
    scores = [0, 0]

    def is_wall(x, y):
        x, y = int(round(x)), int(round(y))
        if not (0 <= x < mask_width and 0 <= y < mask_height):
            return None
        for blob in color_blobs:
            if (blob.x <= x + roi_x < blob.x + blob.w and
                    blob.y <= y + roi_y < blob.y + blob.h):
                return None
        pixel = mask.get_pixel((x, y))
        return None if pixel is None else pixel > 127

    if is_wall(reference_x, reference_y) is not False:
        return []

    for line in mask.find_line_segments(merge_distance=5, max_theta_diff=10):
        x1, y1, x2, y2 = line[0], line[1], line[2], line[3]
        dx, dy = x2 - x1, y2 - y1
        length = math.sqrt(dx * dx + dy * dy)
        if length < MIN_WALL_LINE_LENGTH or abs(dy) < MIN_WALL_LINE_HEIGHT:
            continue

        # a*x + b*y + c is signed distance; positive toward our floor region.
        a, b = -dy / length, dx / length
        c = -a * x1 - b * y1
        reference_distance = a * reference_x + b * reference_y + c
        if abs(reference_distance) <= WALL_BOUNDARY_MARGIN:
            continue
        if reference_distance < 0:
            a, b, c = -a, -b, -c

        valid_samples = 0
        for index in range(1, 6):
            x = x1 + dx * index / 6
            y = y1 + dy * index / 6
            distance = WALL_SAMPLE_DISTANCE
            if is_wall(x - a * distance, y - b * distance) is not True:
                continue
            if is_wall(x + a * distance, y + b * distance) is not False:
                continue
            # Require continuous floor toward the robot to exclude the wall's top edge.
            if all(is_wall(x + (reference_x - x) * step / 5,
                           y + (reference_y - y) * step / 5) is False
                   for step in range(1, 5)):
                valid_samples += 1

        if valid_samples < 4:
            continue

        near_x = x1 + dx * (reference_y - y1) / dy
        side = 0 if near_x < reference_x else 1
        # Favor long nearby edges over the wall face beyond the corner.
        score = length / (1 + max(0, min(y1, y2)))
        if score > scores[side]:
            scores[side] = score
            # Convert the line from crop-local to full-image coordinates.
            boundaries[side] = (a, b, c - a * roi_x - b * roi_y)

    return [boundary for boundary in boundaries if boundary is not None]


def is_obstacle_inside_walls(blob, boundaries, acquisition_roi):
    if blob.code not in (1, 2):
        return False
    floor_x, floor_y = get_obstacle_base(blob)
    rx, ry, rw, rh = acquisition_roi
    if not (rx <= floor_x < rx + rw and ry + 1 < floor_y < ry + rh):
        return False  # A clipped base cannot establish a new target's depth.
    # Height and rectangle intersections do not determine which side of a wall
    # the obstacle stands on. Only use the contact point, during acquisition.
    inside = all(a * floor_x + b * floor_y + c >= -WALL_BOUNDARY_MARGIN
                 for a, b, c in boundaries)
    if PRINT_DIAGNOSTICS and not inside:
        print("obstacle outside walls:", blob.cx, floor_y)
    return inside


def select_nearest_obstacle(blobs):
    closest = None
    for blob in blobs:
        if closest is None or get_obstacle_base(blob)[1] < get_obstacle_base(closest)[1]:
            closest = blob
    return closest


def largest_valid_blob(blobs, validator=None):
    largest = None

    for blob in blobs:
        if validator is not None and not validator(blob):
            continue

        if largest is None or blob.pixels > largest.pixels:
            largest = blob

    return largest


def find_locked_obstacle(blobs, locked_obstacle, reject_ambiguous=True,
                         max_distance=OBSTACLE_MATCH_DISTANCE):
    # Tracking receives raw color blobs, not wall-filtered acquisition results.
    closest = None
    closest_distance = max_distance * max_distance
    second_distance = None
    floor_x, floor_y = get_obstacle_base(locked_obstacle)

    for blob in blobs:
        if blob.code != locked_obstacle.code:
            continue
        base_x, base_y = get_obstacle_base(blob)
        dx = base_x - floor_x
        dy = base_y - floor_y
        distance = dx * dx + dy * dy
        if distance <= closest_distance:
            if closest is not None:
                second_distance = closest_distance
            closest = blob
            closest_distance = distance
        elif second_distance is None or distance < second_distance:
            second_distance = distance

    if (reject_ambiguous and closest is not None and second_distance is not None and
            math.sqrt(second_distance) - math.sqrt(closest_distance) <
            OBSTACLE_MATCH_AMBIGUITY_PX):
        return None  # An ambiguous association is a loss, not a silent target swap.
    return closest


class ObstacleTracker:
    def __init__(self):
        self.next_id = 0
        self.retired = None
        self.lost_id = 0
        self.lost_blob = None
        self.reset()

    def reset(self, enabled=True):
        self.state = SEARCH if enabled else DISABLED
        self.target_id = 0
        self.invert_color = False
        self.invert_votes = 0
        self.normal_votes = 0
        self.color_classification_frozen = False
        self.blob = None
        self.confirm_frames = 0
        self.last_seen = 0

    def update_color_vote(self, blob):
        if self.color_classification_frozen:
            return
        # Preserve the accumulated decision when close, even if we later reverse.
        # A fresh lock must get one vote before freezing, including after reacquisition.
        near = get_obstacle_base(blob)[1] <= 70
        if near and (self.invert_votes > 0 or self.normal_votes > 0):
            self.color_classification_frozen = True
            return
        if blob.h <= 0:
            return
        ratio = float(blob.w) / blob.h
        if ratio < 0.42 or ratio > 0.75:
            self.invert_votes += 1
        else:
            self.normal_votes += 1
        if self.invert_votes > self.normal_votes:
            self.invert_color = True
        elif self.normal_votes > self.invert_votes:
            self.invert_color = False
        # Ties retain the previous decision. A first close vote freezes immediately.
        self.color_classification_frozen = near

    def new_section(self):
        self.reset()
        self.retired = None
        self.lost_id = 0
        self.lost_blob = None

    def release(self, target_id):
        # A delayed command for an old ID must never release a newer target.
        if target_id and target_id == self.target_id:
            self.retired = self.blob
            self.reset()
        elif target_id and target_id == self.lost_id:
            self.retired = self.lost_blob

    def update(self, blobs, boundaries, acquisition_roi, now):
        if self.state == DISABLED:
            return None

        # Exclude just the released object while it remains visible. Other blobs,
        # including the same color, remain available immediately.
        if self.retired is not None:
            self.retired = find_locked_obstacle(
                blobs, self.retired, False, RELEASED_MATCH_DISTANCE)
            if self.retired is not None:
                blobs = [blob for blob in blobs if blob is not self.retired]

        if self.state in (TRACK, RECOVER):
            matched = find_locked_obstacle(blobs, self.blob)
            if matched is not None:
                self.blob = matched
                self.update_color_vote(matched)
                self.last_seen = now
                self.state = TRACK
                return matched
            self.state = RECOVER
            if time.ticks_diff(now, self.last_seen) < OBSTACLE_HOLD_MS:
                return None  # Keep ID for recovery, but no observed coordinates.
            self.lost_id, self.lost_blob = self.target_id, self.blob
            self.reset()
            # Wait for the next image: this one was processed without wall filters.
            # This is not a timed blackout; acquisition resumes next frame.
            return None

        candidates = [blob for blob in blobs
                      if is_obstacle_inside_walls(blob, boundaries, acquisition_roi)]
        if self.state == CONFIRM:
            matched = find_locked_obstacle(candidates, self.blob)
            if matched is not None:
                self.blob = matched
                self.confirm_frames += 1
                if self.confirm_frames >= OBSTACLE_CONFIRM_FRAMES:
                    self.next_id = (self.next_id % 65535) + 1
                    self.target_id = self.next_id
                    # First vote for this ID; later observed frames add votes while far.
                    self.update_color_vote(matched)
                    self.last_seen = now
                    self.state = TRACK
                    return matched
                return None
            self.reset()

        self.blob = select_nearest_obstacle(candidates)
        if self.blob is not None:
            self.confirm_frames = 1
            self.state = CONFIRM
        return None


class CameraCommands:
    def __init__(self):
        self.roi = 1
        self.epoch = 0
        self.last_command = None
        self.pending = bytearray()
        self.pending_at = 0

    def receive(self, tracker):
        clear_walls = False
        if self.pending and time.ticks_diff(time.ticks_ms(), self.pending_at) > 50:
            self.pending = bytearray()
        # Consume every command in order. Keeping only the last byte loses releases.
        while uart.any():
            raw = uart.read(1)
            if not raw:
                break
            value = raw[0]
            if self.pending:
                self.pending.append(value)
                if len(self.pending) < 5:
                    continue
                command = tuple(self.pending[1:])
                self.pending = bytearray()
                op, epoch, high, low = command
                if op not in (COMMAND_RESET, COMMAND_RELEASE, COMMAND_DISABLE, COMMAND_REACQUIRE):
                    continue
                if command != self.last_command:
                    if op == COMMAND_RESET:
                        tracker.new_section()
                    elif op == COMMAND_RELEASE:
                        tracker.release((high << 8) | low)
                    elif op == COMMAND_REACQUIRE:
                        tracker.reset()  # Clear lock/votes, keeping retired and the ID sequence.
                    else:
                        tracker.reset(False)
                        tracker.retired = None
                    clear_walls = True
                    self.last_command = command
                self.epoch = epoch
            elif value == COMMAND_START:
                self.pending.append(value)
                self.pending_at = time.ticks_ms()
            elif value in (1, 2, 3, 4) and value != self.roi:
                self.roi = value
                clear_walls = True
                # ROI changes must not erase an established lock or its classification.
                if tracker.state == CONFIRM:
                    tracker.reset()  # Reconfirm under the new acquisition context.
        return clear_walls


def put_uint16_be(buffer, offset, value):
    value = max(0, min(0xFFFF, int(value)))
    buffer[offset] = (value >> 8) & 0xFF
    buffer[offset + 1] = value & 0xFF


def update_packet(
    packet,
    obstacle_position,
    wall_position,
    blue_line_bottom_y,
    yellow_position,
    flags,
    tracker_state,
    target_id,
    command_epoch,
):
    packet[0] = START_BYTE_HIGH
    packet[1] = START_BYTE_LOW

    put_uint16_be(packet, 2, obstacle_position[0])
    put_uint16_be(packet, 4, obstacle_position[1])
    put_uint16_be(packet, 6, wall_position[0])
    put_uint16_be(packet, 8, wall_position[1])
    put_uint16_be(packet, 10, blue_line_bottom_y)
    put_uint16_be(packet, 12, yellow_position[0])
    put_uint16_be(packet, 14, yellow_position[1])
    packet[16] = flags & 0xFF
    packet[17] = tracker_state
    put_uint16_be(packet, 18, target_id)
    packet[20] = command_epoch

    checksum = 0
    for index in range(2, 21):
        checksum ^= packet[index]
    packet[21] = checksum


def configure_camera():
    camera = csi.CSI()
    camera.reset()
    camera.pixformat(csi.RGB565)
    camera.framesize(csi.QVGA)
    camera.framerate(120)
    camera.auto_gain(False, gain_db=19.0)
    camera.snapshot()
    camera.auto_exposure(False, exposure_us=7000)
    camera.snapshot()
    camera.auto_whitebal(False, rgb_gain_db=(24, 21, 27))
    camera.brightness(0)
    camera.saturation(0)
    camera.contrast(0)

    camera.snapshot(time=2000)
    return camera


def set_ready_leds(enabled):
    led_r = pyb.LED(1)
    led_g = pyb.LED(2)
    led_b = pyb.LED(3)

    if enabled:
        led_r.on()
        led_g.on()
        led_b.on()
    else:
        led_r.off()
        led_g.off()
        led_b.off()


def main():
    set_ready_leds(False)
    camera = configure_camera()
    packet = bytearray(PACKET_SIZE)
    clock = time.clock()
    ready_leds_on = False
    saved_boundaries = [None, None]
    wall_last_seen = [0, 0]
    tracker = ObstacleTracker()
    commands = CameraCommands()
    while True:
        clock.tick()
        if commands.receive(tracker):
            saved_boundaries = [None, None]
            wall_last_seen = [0, 0]
        roiUart = commands.roi
        wall_roi = LEFT_BLACK_WALL_ROI if roiUart == 1 else RIGHT_BLACK_WALL_ROI
        acquisition_roi = NARROW_DETECTION_ROI if roiUart == 2 else DETECTION_ROI
        tracking = tracker.state in (TRACK, RECOVER)
        detection_roi = TRACKING_ROI if tracking or tracker.retired is not None else acquisition_roi
        img = camera.snapshot()
        #img.lens_corr(strength=1.8, zoom=1.0)
        obstacle_blobs = img.find_blobs(
            OBSTACLE_THRESHOLDS,
            roi=detection_roi,
            pixels_threshold=MIN_OBSTACLE_PIXELS,
            area_threshold=MIN_OBSTACLE_AREA,
            merge=False,
        ) if tracker.state != DISABLED else []
        wall_blobs = img.find_blobs(
            PARKING_WALL_THRESHOLDS,
            roi=DETECTION_ROI,
            pixels_threshold=MIN_WALL_PIXELS,
            area_threshold=MIN_WALL_AREA,
            merge=True,
        )

        line_blobs = img.find_blobs(
            BLUE_LINE_THRESHOLD,
            roi=BLUE_DETECTION_ROI,
            pixels_threshold=MIN_LINE_PIXELS,
            area_threshold=MIN_LINE_AREA,
            merge=True,
        )

        line = largest_valid_blob(line_blobs, lambda blob: True)
        # Commands 1/4 filter the left/right wall; 2/3 disable wall projections.
        if roiUart in (1, 4) and tracker.state in (SEARCH, CONFIRM):
            boundaries = find_wall_boundaries(
                img,
                list(obstacle_blobs) + list(wall_blobs) + list(line_blobs),
                wall_roi,
            )
            if WALL_HOLD_MS > 0:
                now = time.ticks_ms()
                for boundary in boundaries:
                    # The sign of a distinguishes the image's left and right walls.
                    side = 0 if boundary[0] > 0 else 1
                    saved_boundaries[side] = boundary
                    wall_last_seen[side] = now
                for side in range(2):
                    if time.ticks_diff(now, wall_last_seen[side]) >= WALL_HOLD_MS:
                        saved_boundaries[side] = None
                boundaries = [boundary for boundary in saved_boundaries if boundary is not None]
        else:
            boundaries = []
            # Do not restore projections captured before or during the corner.
            saved_boundaries = [None, None]
            wall_last_seen = [0, 0]

        obstacle = tracker.update(obstacle_blobs, boundaries, acquisition_roi, time.ticks_ms())

        parking_wall = largest_valid_blob(
            wall_blobs,
            is_horizontal_parking_wall,
        )

        obstacle_position = [NOT_FOUND_X, NOT_FOUND_Y]
        wall_position = [NOT_FOUND_X, NOT_FOUND_Y]
        blue_line_bottom_y = NOT_FOUND_Y
        yellow_position = [NOT_FOUND_X, NOT_FOUND_Y]
        flags = 0

        if line is not None:
            blue_line_bottom_y = min(
                239,
                int(line.y + line.h - 1),
            )
            img.draw_rectangle(
                line.rect,
                color=(0, 0, 255),
                thickness=2,
            )
            img.draw_cross(
                (line.cx, blue_line_bottom_y),
                color=(0, 0, 255),
                thickness=2,
            )

        if obstacle is not None:
            obstacle_color = obstacle.code & 0x03
            # Preserve physical color for the initial (always normal) obstacle.
            flags |= obstacle_color << 4
            if obstacle.h > 0:
                ratio = float(obstacle.w) / obstacle.h
                print("base/altura: %.3f" % ratio)
            if tracker.invert_color:
                obstacle_color = 3 - obstacle_color  # Red (1) <-> green (2), UART only.
            obstacle_position[0], obstacle_floor_y = get_obstacle_base(obstacle)
            obstacle_position[1] = obstacle_floor_y
            flags |= 0x01
            flags |= obstacle_color << 2

            img.draw_rectangle(
                obstacle.rect,
                color=(0, 255, 0),
                thickness=2,
            )
            img.draw_cross(
                (obstacle.cx, obstacle_floor_y),
                color=(0, 255, 0),
                thickness=2,
            )
            img.draw_string(
                (obstacle.x, max(0, obstacle.y - 12)),
                "OBSTACLE",
                color=(0, 255, 0),
            )

        if parking_wall is not None:
            wall_position[0] = parking_wall.cx
            wall_position[1] = parking_wall.cy
            flags |= 0x02

            img.draw_rectangle(
                parking_wall.rect,
                color=(255, 0, 255),
                thickness=2,
            )
            img.draw_cross(
                (parking_wall.cx, parking_wall.cy),
                color=(255, 0, 255),
                thickness=2,
            )
            img.draw_string(
                (parking_wall.x, max(0, parking_wall.y - 12)),
                "PARKING WALL",
                color=(255, 0, 255),
            )

        img.draw_rectangle(
            DETECTION_ROI,
            color=(255, 0, 0),
            thickness=2,
        )
        img.draw_rectangle(
            BLUE_DETECTION_ROI,
            color=(255, 0, 0),
            thickness=2,
        )
        img.draw_rectangle(
            wall_roi,
            color=(200, 200, 0),
            thickness=2,
        )
        img.draw_rectangle(
            NARROW_DETECTION_ROI,
            color=(255, 0, 0),
            thickness=2,
        )

        # Project boundaries over the full image height after all detections.
        # a is nonzero because accepted segments have vertical extent.
        for a, b, c in boundaries:
            img.draw_line(
                (int(round(-c / a)), 0,
                 int(round(-(b * 239 + c) / a)), 239),
                color=(255, 255, 0),
                thickness=2,
            )

        update_packet(
            packet,
            obstacle_position,
            wall_position,
            blue_line_bottom_y,
            yellow_position,
            flags,
            tracker.state,
            tracker.target_id,
            commands.epoch,
        )
        uart.write(packet)

        if not ready_leds_on:
            set_ready_leds(True)
            ready_leds_on = True
            print("Camara lista: LED blanco encendido")

        if PRINT_DIAGNOSTICS:
            print(
                "tracker state/id:", tracker.state, tracker.target_id,
                "obstacle:",
                obstacle_position,
                "wall:",
                wall_position,
                "blue line bottom y:",
                blue_line_bottom_y,
                "fps:",
                clock.fps(),
            )


try:
    main()
finally:
    set_ready_leds(False)
