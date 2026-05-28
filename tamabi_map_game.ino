#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>

// --- Mozzi Audio Settings for I2S DAC ---
#include "MozziConfigValues.h"
#define MOZZI_AUDIO_MODE MOZZI_OUTPUT_I2S_DAC
#define MOZZI_AUDIO_BITS 16
#define MOZZI_I2S_PIN_BCK 20
#define MOZZI_I2S_PIN_WS 21
#define MOZZI_I2S_PIN_DATA 22
#define MOZZI_I2S_FORMAT MOZZI_I2S_FORMAT_LSBJ
#define MOZZI_CONTROL_RATE 256
#define MOZZI_AUDIO_CHANNELS MOZZI_STEREO

#include <Mozzi.h>
#include <MozziGuts.h>
#include <Oscil.h>
#include <tables/sin2048_int8.h>
#include <ADSR.h>
#include <EventDelay.h>
#include <mozzi_midi.h>

// --- Map Data ---
#include "map_data.h"

// --- Hardware Pins Definition ---
#define JOY_X_PIN 26
#define JOY_Y_PIN 27
#define SW0_PIN 19 // Rotation Mode button (hold SW0 and use joystick to rotate)
#define SW1_PIN 18 // Reset to Spawn Point button
#define SW2_PIN 17 // Cycle Zoom Level button
#define SW3_PIN 16 // Manual Target Skip button

// --- Display Constructor ---
// HW I2C constructor. SDA and SCL are configured explicitly in setup().
U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);

// --- Game Landmarks (Scaled coords matching map_data.h) ---
struct Landmark {
  const char* name;
  int16_t x;
  int16_t y;
};

#define LANDMARK_COUNT 18
const Landmark landmarks[LANDMARK_COUNT] = {
  {"Library", -509, 223},
  {"Art-Theque", -630, 289},
  {"Media Center", -564, 246},
  {"Design Bldg", -740, 336},
  {"TAU Hall", -743, 289},
  {"Gymnasium", -733, 236},
  {"Sculpture Bldg", -772, 411},
  {"Viva Home", -372, 283},
  {"Hama Sushi", -845, 508},
  {"Big Boy", -882, 463},
  {"Olive Hall", -704, 549},
  {"Sekaido", -701, 290},
  {"Iio Canteen", -617, 197},
  {"Togaku Canteen", -673, 312},
  {"Tamabi Pan", -526, 291},
  {"Lecture Hall", -569, 300},
  {"Club Bldg", -830, 348},
  {"Liberal Arts", -672, 257}
};

// --- Game State Variables ---
const float SPAWN_X = -650.0;
const float SPAWN_Y = 300.0;

float cam_x = SPAWN_X;
float cam_y = SPAWN_Y;
float cam_angle = 0.0;

// Camera velocities for joystick acceleration (inertia)
float cam_vx = 0.0f;
float cam_vy = 0.0f;

// Countdown Timer Variables
float time_left = 45.0f;
int last_tick_second = 6;
unsigned long game_timer = 0;
bool game_over = false;

// System Volume scale (0 to 10, default 6)
volatile int volume_scale = 6;

// Zoom Configuration
const float zoom_levels[] = {0.5, 1.0, 1.8};
int zoom_index = 1; // Default to 1.0x
float zoom = 1.0;

// Gameplay Tracker
int target_index = 0;
int score = 0;
float total_distance = 0.0f;
unsigned long msg_timer = 0;
char msg_buf[32] = "";
const char* nearest_building = "";

// --- Button Edge Detection ---
bool prev_sw1 = HIGH;
bool prev_sw2 = HIGH;
bool prev_sw3 = HIGH;

// --- Core Communication (Core 0 -> Core 1) ---
// 0: idle, 1: success chime, 2: reset sweep, 3: blip, 4: game over sad slide
volatile int trigger_sound = 0;

// --- Mozzi Audio Synthesis setup on Core 1 ---
Oscil<SIN2048_NUM_CELLS, MOZZI_AUDIO_RATE> aOsc(SIN2048_DATA);
ADSR<CONTROL_RATE, MOZZI_AUDIO_RATE> envelope;

// --- BGM Synthesis and Melodies (Animal Crossing Style) ---
Oscil<SIN2048_NUM_CELLS, MOZZI_AUDIO_RATE> aBgmOsc(SIN2048_DATA);
Oscil<SIN2048_NUM_CELLS, MOZZI_AUDIO_RATE> aBassOsc(SIN2048_DATA);
ADSR<CONTROL_RATE, MOZZI_AUDIO_RATE> bgmEnvelope;
ADSR<CONTROL_RATE, MOZZI_AUDIO_RATE> bassEnvelope;
EventDelay bgmTimer;

const int BGM_PATTERN_LENGTH = 32;
const uint8_t bgm_pattern[BGM_PATTERN_LENGTH] = {
  60, 0, 64, 67,  69, 0, 67, 0,
  65, 0, 69, 72,  71, 0, 67, 0,
  64, 0, 67, 71,  69, 0, 64, 0,
  62, 0, 65, 69,  67, 64, 60, 0
};

const uint8_t bass_pattern[8] = {
  36, 41, 40, 45, 38, 43, 36, 43
};

// --- Cohen-Sutherland Line Clipping to prevent U8g2 coordinate wrapping/overflow ---
const int CS_INSIDE = 0; // 0000
const int CS_LEFT = 1;   // 0001
const int CS_RIGHT = 2;  // 0010
const int CS_BOTTOM = 4; // 0100
const int CS_TOP = 8;    // 1000

int computeCSCode(float x, float y) {
  int code = CS_INSIDE;
  if (x < 0.0f)       code |= CS_LEFT;
  else if (x > 127.0f) code |= CS_RIGHT;
  if (y < 0.0f)       code |= CS_TOP;
  else if (y > 63.0f)  code |= CS_BOTTOM;
  return code;
}

bool clipLine(float& x0, float& y0, float& x1, float& y1) {
  int code0 = computeCSCode(x0, y0);
  int code1 = computeCSCode(x1, y1);
  bool accept = false;

  while (true) {
    if ((code0 == 0) && (code1 == 0)) {
      accept = true;
      break;
    } else if (code0 & code1) {
      break;
    } else {
      int code_out;
      float x = 0.0f, y = 0.0f;

      if (code0 != 0)
        code_out = code0;
      else
        code_out = code1;

      if (code_out & CS_TOP) {
        x = x0 + (x1 - x0) * (0.0f - y0) / (y1 - y0);
        y = 0.0f;
      } else if (code_out & CS_BOTTOM) {
        x = x0 + (x1 - x0) * (63.0f - y0) / (y1 - y0);
        y = 63.0f;
      } else if (code_out & CS_RIGHT) {
        y = y0 + (y1 - y0) * (127.0f - x0) / (x1 - x0);
        x = 127.0f;
      } else if (code_out & CS_LEFT) {
        y = y0 + (y1 - y0) * (0.0f - x0) / (x1 - x0);
        x = 0.0f;
      }

      if (code_out == code0) {
        x0 = x;
        y0 = y;
        code0 = computeCSCode(x0, y0);
      } else {
        x1 = x;
        y1 = y;
        code1 = computeCSCode(x1, y1);
      }
    }
  }
  return accept;
}

// ----------------------------------------------------
// CORE 0: Graphic Rendering & Input Logic
// ----------------------------------------------------
void setup() {
  // 1. Initialize I2C pins for OLED
  Wire.setSDA(4);
  Wire.setSCL(5);
  Wire.setClock(400000);
  Wire.begin();
  
  u8g2.begin();
  u8g2.setFont(u8g2_font_5x7_tr);
  
  // 2. Initialize Buttons (Active LOW with internal pullups)
  pinMode(SW0_PIN, INPUT_PULLUP);
  pinMode(SW1_PIN, INPUT_PULLUP);
  pinMode(SW2_PIN, INPUT_PULLUP);
  pinMode(SW3_PIN, INPUT_PULLUP);

  // Noise reduction (pin 23 HIGH sets power IC to PWM mode)
  pinMode(23, OUTPUT);
  digitalWrite(23, HIGH);

  // Initialize random seed using noise from unused analog pins
  randomSeed(analogRead(28) + analogRead(29));
  target_index = random(LANDMARK_COUNT);
  game_timer = millis();
}

void loop() {
  // --- GAME OVER STATE ---
  if (game_over) {
    bool sw1_state = digitalRead(SW1_PIN);
    static bool sw1_restart_held = false;
    
    if (sw1_state == LOW) {
      sw1_restart_held = true;
    } else {
      if (sw1_restart_held) {
        sw1_restart_held = false;
        // Restart Game
        score = 0;
        total_distance = 0.0f;
        time_left = 45.0f;
        last_tick_second = 6;
        game_over = false;
        cam_x = SPAWN_X;
        cam_y = SPAWN_Y;
        cam_angle = 0.0f;
        cam_vx = 0.0f;
        cam_vy = 0.0f;
        zoom_index = 1;
        zoom = 1.0f;
        target_index = random(LANDMARK_COUNT);
        game_timer = millis();
        trigger_sound = 2; // Sweep chime
      }
    }
    
    u8g2.clearBuffer();
    u8g2.setFont(u8g2_font_6x12_tf);
    u8g2.drawStr(37, 18, "GAME OVER"); // Centered (width: 9 * 6 = 54px)
    
    u8g2.setFont(u8g2_font_5x7_tr);
    u8g2.drawStr(22, 31, "FINAL SCORE: "); // Centered with score offset
    u8g2.setCursor(94, 31);
    u8g2.print(score);
    
    u8g2.drawStr(22, 43, "TOTAL DIST: ");
    u8g2.setCursor(88, 43);
    u8g2.print((int)total_distance);
    u8g2.print("m");
    
    u8g2.drawStr(4, 56, "PRESS SW1 TO RESTART"); // Shortened to fit screen width
    u8g2.sendBuffer();
    delay(20);
    return;
  }

  // 1. Read Inputs
  int raw_x = analogRead(JOY_X_PIN);
  int raw_y = analogRead(JOY_Y_PIN);
  
  bool sw0_state = digitalRead(SW0_PIN);
  bool sw1_state = digitalRead(SW1_PIN);
  bool sw2_state = digitalRead(SW2_PIN);
  bool sw3_state = digitalRead(SW3_PIN);
  
  // Normalize joystick values to range [-1.0, 1.0]
  float joy_x = (raw_x - 512) / 512.0;
  float joy_y = (raw_y - 512) / 512.0;

  // Apply deadzone to prevent drift
  if (abs(joy_x) < 0.15) joy_x = 0.0;
  if (abs(joy_y) < 0.15) joy_y = 0.0;

  // Update Countdown Timer (precise delta time update)
  unsigned long now = millis();
  float dt = (now - game_timer) / 1000.0f;
  game_timer = now;
  if (!game_over) {
    time_left -= dt;
    if (time_left <= 0.0f) {
      time_left = 0.0f;
      game_over = true;
      trigger_sound = 4; // Sad game over sound slide
    } else {
      // Countdown tick beep during the last 5 seconds
      int current_sec = (int)ceil(time_left);
      if (current_sec <= 5 && current_sec > 0 && current_sec < last_tick_second) {
        trigger_sound = 6; // Play countdown tick beep
        last_tick_second = current_sec;
      }
    }
  }

  // 2. Process Navigation Logic
  if (sw0_state == LOW) {
    // ROTATION MODE: Joystick X rotates camera
    cam_angle += joy_x * 0.05f;
    // Decelerate/Stop sliding quickly while rotating
    cam_vx += (0.0f - cam_vx) * 0.40f;
    cam_vy += (0.0f - cam_vy) * 0.40f;
  } else {
    // MOVEMENT MODE: Move map relative to camera orientation
    // Apply acceleration/inertia (sliding movement)
    float max_speed = 3.6f / zoom;
    float target_vx = joy_x * max_speed;
    float target_vy = joy_y * max_speed;

    // Smoothly interpolate current velocity towards target velocity
    // Increased from 0.10f to 0.30f for a much more responsive, snappy feel
    cam_vx += (target_vx - cam_vx) * 0.30f;
    cam_vy += (target_vy - cam_vy) * 0.30f;

    float s_inv = sin(-cam_angle);
    float c_inv = cos(-cam_angle);

    cam_x += cam_vx * c_inv - cam_vy * s_inv;
    cam_y += cam_vx * s_inv + cam_vy * c_inv;

    // Accumulate total distance traveled (based on velocity magnitude in map space)
    total_distance += sqrt(sq(cam_vx) + sq(cam_vy));
  }

  // 3. Process Button Events (Edge Detection)
  // Button 2 (SW1): Reset to Spawn Point OR Volume Adjust
  static bool sw1_held = false;
  static bool vol_adjusted = false;
  static unsigned long vol_timer = 0;

  if (sw1_state == LOW) {
    if (!sw1_held) {
      sw1_held = true;
      vol_adjusted = false;
    }
    
    // Volume adjustment: hold SW1 and tilt joystick Y (Up/Down)
    if (millis() - vol_timer > 150) {
      if (joy_y < -0.3f) { // Joystick UP: increase volume
        volume_scale++;
        if (volume_scale > 10) volume_scale = 10;
        trigger_sound = 3; // Blip sound
        vol_timer = millis();
        vol_adjusted = true;
      } else if (joy_y > 0.3f) { // Joystick DOWN: decrease volume
        volume_scale--;
        if (volume_scale < 0) volume_scale = 0;
        trigger_sound = 3; // Blip sound
        vol_timer = millis();
        vol_adjusted = true;
      }
    }
  } else {
    // Handle SW1 Release
    if (sw1_held) {
      sw1_held = false;
      if (!vol_adjusted) {
        // Tap SW1 to reset camera
        cam_x = SPAWN_X;
        cam_y = SPAWN_Y;
        cam_angle = 0.0f;
        cam_vx = 0.0f;
        cam_vy = 0.0f;
        zoom_index = 1; // Reset to 1.0x
        zoom = 1.0f;
        trigger_sound = 2; // Trigger reset sweep sound
      }
    }
  }
  prev_sw1 = sw1_state;

  // Button 3 (SW2): Cycle Zoom Level
  if (sw2_state == LOW && prev_sw2 == HIGH) {
    zoom_index = (zoom_index + 1) % 3;
    zoom = zoom_levels[zoom_index];
    trigger_sound = 3; // Trigger blip sound
  }
  prev_sw2 = sw2_state;

  // Button 4 (SW3): Manual Landmark Skip (with penalty)
  if (sw3_state == LOW && prev_sw3 == HIGH && !game_over) {
    int next_target = target_index;
    while (next_target == target_index) {
      next_target = random(LANDMARK_COUNT);
    }
    target_index = next_target;

    // Skip penalty: deduct 5.0 seconds
    time_left -= 5.0f;
    if (time_left <= 0.0f) {
      time_left = 0.0f;
      game_over = true;
      trigger_sound = 4; // Sad game over sound slide
    } else {
      trigger_sound = 5; // Play warning buzz
      last_tick_second = (int)ceil(time_left);
    }

    sprintf(msg_buf, "SKIPPED! -5.0s");
    msg_timer = millis();
  }
  prev_sw3 = sw3_state;

  // 4. Proximity Checks & Game Mechanics
  float tx = landmarks[target_index].x;
  float ty = landmarks[target_index].y;
  float dist_to_target = sqrt(sq(cam_x - tx) + sq(cam_y - ty));

  // Check if player has reached the target building (difficulty increased: threshold 15.0)
  if (dist_to_target < 15.0) {
    score++;
    trigger_sound = 1; // Play victory chime

    // Time bonus decays exponentially as score increases, minimum 1.5 seconds, rounded to 0.1s
    float time_bonus = round(10.0f * (1.5f + 8.5f * exp(-0.22f * score))) / 10.0f;
    time_left += time_bonus;
    last_tick_second = (int)ceil(time_left);

    sprintf(msg_buf, "REACHED! +%.1fs", time_bonus);
    msg_timer = millis();

    // Assign a new target landmark
    int next_target = target_index;
    while (next_target == target_index) {
      next_target = random(LANDMARK_COUNT);
    }
    target_index = next_target;
  }

  // Check nearest building info
  nearest_building = "";
  float min_dist = 9999.0;
  for (int i = 0; i < LANDMARK_COUNT; i++) {
    float d = sqrt(sq(cam_x - landmarks[i].x) + sq(cam_y - landmarks[i].y));
    if (d < min_dist) {
      min_dist = d;
      if (d < 45.0) {
        nearest_building = landmarks[i].name;
      }
    }
  }

  // 5. Draw Screen Buffer
  u8g2.clearBuffer();
  u8g2.setDrawColor(1);

  // Render Map Segments with Bounding-Box Pruning
  float s = sin(cam_angle);
  float c = cos(cam_angle);
  
  // Boundary limit in map coordinate system
  float limit = 75.0 / zoom;

  for (int i = 0; i < MAP_LINE_COUNT; i++) {
    float dx1 = map_lines[i][0] - cam_x;
    float dy1 = map_lines[i][1] - cam_y;
    float dx2 = map_lines[i][2] - cam_x;
    float dy2 = map_lines[i][3] - cam_y;

    // Fast bounding box reject (pruning lines completely out of view)
    float min_dx = min(dx1, dx2);
    float max_dx = max(dx1, dx2);
    float min_dy = min(dy1, dy2);
    float max_dy = max(dy1, dy2);

    if (max_dx < -limit || min_dx > limit || max_dy < -limit || min_dy > limit) {
      continue;
    }

    // Apply rotation transformations
    float rx1 = dx1 * c + dy1 * s;
    float ry1 = -dx1 * s + dy1 * c;
    float rx2 = dx2 * c + dy2 * s;
    float ry2 = -dx2 * s + dy2 * c;

    // Apply zoom scaling and center offset
    float sx1 = rx1 * zoom + 64.0f;
    float sy1 = ry1 * zoom + 32.0f;
    float sx2 = rx2 * zoom + 64.0f;
    float sy2 = ry2 * zoom + 32.0f;

    // Clip the line to the screen box [0, 127] x [0, 63] to prevent U8g2 coordinate overflow
    if (clipLine(sx1, sy1, sx2, sy2)) {
      u8g2.drawLine((int)sx1, (int)sy1, (int)sx2, (int)sy2);
    }
  }

  // Draw Player Marker (centered at screen coordinate (64, 32))
  u8g2.drawCircle(64, 32, 2);
  u8g2.drawPixel(64, 32);
  // Crosshair ticks
  u8g2.drawLine(64, 25, 64, 29);
  u8g2.drawLine(64, 35, 64, 39);
  u8g2.drawLine(57, 32, 61, 32);
  u8g2.drawLine(67, 32, 71, 32);

  // Draw Target Landmark Marker (blinking star indicator)
  float r_tx = (tx - cam_x) * c + (ty - cam_y) * s;
  float r_ty = -(tx - cam_x) * s + (ty - cam_y) * c;
  int s_tx = (int)(r_tx * zoom) + 64;
  int s_ty = (int)(r_ty * zoom) + 32;

  bool target_on_screen = (s_tx >= 0 && s_tx <= 128 && s_ty >= 0 && s_ty <= 64);
  bool blink_state = (millis() / 250) % 2;

  if (target_on_screen) {
    if (blink_state) {
      // Blinking square box around target building centroid
      u8g2.drawFrame(s_tx - 4, s_ty - 4, 9, 9);
      u8g2.drawPixel(s_tx, s_ty);
      u8g2.setFont(u8g2_font_5x7_tr);
      u8g2.drawStr(s_tx - 15, s_ty - 6, "TARGET");
    }
  } else {
    // TARGET IS OFF-SCREEN: Render border guidance pointer arrow
    // Calculate angle towards off-screen target
    float target_angle = atan2(r_ty, r_tx);
    
    // Project vector (r_tx * zoom, r_ty * zoom) onto the screen bounds
    float sx_rel = r_tx * zoom;
    float sy_rel = r_ty * zoom;
    float abs_sx = abs(sx_rel);
    float abs_sy = abs(sy_rel);
    
    float scale_factor = 1.0;
    if (abs_sx > 56.0 || abs_sy > 24.0) {
      float scale_x = 56.0 / abs_sx;
      float scale_y = 24.0 / abs_sy;
      scale_factor = min(scale_x, scale_y);
    }
    
    float arrow_x = sx_rel * scale_factor + 64;
    float arrow_y = sy_rel * scale_factor + 32;

    // Draw little pointer triangle pointing in target direction
    float ux = cos(target_angle);
    float uy = sin(target_angle);
    float vx = -uy;
    float vy = ux;

    int tip_x = arrow_x;
    int tip_y = arrow_y;
    int bl_x = arrow_x - ux * 6 + vx * 3;
    int bl_y = arrow_y - uy * 6 + vy * 3;
    int br_x = arrow_x - ux * 6 - vx * 3;
    int br_y = arrow_y - uy * 6 - vy * 3;

    u8g2.drawLine(tip_x, tip_y, bl_x, bl_y);
    u8g2.drawLine(tip_x, tip_y, br_x, br_y);
    u8g2.drawLine(bl_x, bl_y, br_x, br_y);
  }

  // Draw HUD Details
  // Top Banner
  u8g2.setFont(u8g2_font_5x7_tr);
  u8g2.drawStr(2, 8, "S:");
  u8g2.setCursor(12, 8);
  u8g2.print(score);

  u8g2.drawStr(28, 8, "GO TO:");
  u8g2.drawStr(58, 8, landmarks[target_index].name);

  // Bottom Banner
  u8g2.drawStr(2, 62, "Z:");
  u8g2.setCursor(10, 62);
  u8g2.print(zoom, 1);
  u8g2.print("x");

  u8g2.drawStr(42, 62, "D:");
  u8g2.setCursor(50, 62);
  u8g2.print((int)dist_to_target);
  u8g2.print("m");

  // Draw Time Left (Right-aligned, bottom-right, without T)
  char time_str[16];
  sprintf(time_str, "%.1fs", time_left);
  int time_width = u8g2.getStrWidth(time_str);
  u8g2.drawStr(126 - time_width, 62, time_str);

  // Show popup if near any landmark
  if (strlen(nearest_building) > 0) {
    u8g2.setDrawColor(0);
    u8g2.drawBox(14, 46, 100, 9);
    u8g2.setDrawColor(1);
    u8g2.drawFrame(14, 46, 100, 9);
    u8g2.drawStr(18, 53, "Near: ");
    u8g2.drawStr(46, 53, nearest_building);
  }

  // Show "Reached!" center banner popup (dynamically sized & centered to prevent text overflow)
  if (millis() - msg_timer < 1800) {
    u8g2.setFont(u8g2_font_6x10_tf);
    int text_width = u8g2.getStrWidth(msg_buf);
    int box_width = text_width + 12; // 6px padding on left/right
    int box_x = 64 - box_width / 2; // Center box on screen (128 width)
    u8g2.setDrawColor(0);
    u8g2.drawBox(box_x, 22, box_width, 16);
    u8g2.setDrawColor(1);
    u8g2.drawFrame(box_x, 22, box_width, 16);
    u8g2.drawStr(box_x + 6, 33, msg_buf);
  }

  // Draw Volume Adjustment HUD Bar (when SW1 is held down)
  if (sw1_state == LOW) {
    u8g2.setDrawColor(0);
    u8g2.drawBox(20, 16, 88, 28);
    u8g2.setDrawColor(1);
    u8g2.drawFrame(20, 16, 88, 28);
    u8g2.setFont(u8g2_font_5x7_tr);
    u8g2.drawStr(28, 24, "VOLUME ADJUST");
    
    // Draw level bar
    u8g2.drawFrame(34, 30, 60, 6);
    if (volume_scale > 0) {
      u8g2.drawBox(36, 32, (int)(volume_scale * 5.6f), 2);
    }
  }

  u8g2.sendBuffer();
  delay(15);
}

// ----------------------------------------------------
// CORE 1: Audio Processing & Mozzi Synthesis
// ----------------------------------------------------
void setup1() {
  startMozzi(CONTROL_RATE);
  aOsc.setFreq(440);
  envelope.setADLevels(255, 128);

  // Initialize BGM voices
  aBgmOsc.setFreq(440);
  aBassOsc.setFreq(110);
  
  bgmEnvelope.setADLevels(255, 128);
  bgmEnvelope.setTimes(40, 150, 100, 250); // Soft vibraphone pluck
  
  bassEnvelope.setADLevels(255, 100);
  bassEnvelope.setTimes(25, 300, 100, 200); // Warm bass
  
  bgmTimer.set(280); // ~107 BPM step rate
  bgmTimer.start();
}

void loop1() {
  audioHook();
}

void updateControl() {
  envelope.update();
  bgmEnvelope.update();
  bassEnvelope.update();

  static int active_sound = 0;
  static int tick_counter = 0;

  // Core 0 sets trigger_sound > 0 to request sound playback
  if (trigger_sound != 0) {
    active_sound = trigger_sound;
    trigger_sound = 0; // Reset shared flag
    tick_counter = 0;

    if (active_sound == 1) {
      // Victory Chime (C5: 523Hz)
      aOsc.setFreq(523.25f);
      envelope.setTimes(10, 80, 50, 40);
      envelope.noteOn();
    }
    else if (active_sound == 2) {
      // Reset Frequency Sweep (starts at 800Hz)
      aOsc.setFreq(800.0f);
      envelope.setTimes(5, 290, 0, 5); // 300ms sweep
      envelope.noteOn();
    }
    else if (active_sound == 3) {
      // Zoom Change Blip (High frequency pitch 1200Hz)
      aOsc.setFreq(1200.0f);
      envelope.setTimes(5, 30, 0, 5); // Short click
      envelope.noteOn();
    }
    else if (active_sound == 4) {
      // Game Over Sad Slide (starts at 300Hz)
      aOsc.setFreq(300.0f);
      envelope.setTimes(10, 1400, 0, 10);
      envelope.noteOn();

      // Stop BGM notes immediately
      bgmEnvelope.noteOff();
      bassEnvelope.noteOff();
    }
    else if (active_sound == 5) {
      // Skip Penalty Buzz (Low frequency pitch 250Hz)
      aOsc.setFreq(250.0f);
      envelope.setTimes(5, 80, 0, 5); // Buzz click
      envelope.noteOn();
    }
    else if (active_sound == 6) {
      // Countdown Beep (1000Hz)
      aOsc.setFreq(1000.0f);
      envelope.setTimes(5, 50, 0, 5); // 60ms total duration
      envelope.noteOn();
    }
  }

  // BGM sequencer loop
  static int bgm_step = 0;
  if (bgmTimer.ready() && !game_over) { // Don't play BGM when game is over
    int note = bgm_pattern[bgm_step];
    
    // Trigger Melody Note
    if (note != 0) {
      aBgmOsc.setFreq(mtof(note));
      bgmEnvelope.noteOn();
    } else {
      bgmEnvelope.noteOff();
    }
    
    // Trigger Bass Note on main beats (every 4 steps)
    if (bgm_step % 4 == 0) {
      int bass_note = bass_pattern[(bgm_step / 4) % 8];
      aBassOsc.setFreq(mtof(bass_note));
      bassEnvelope.noteOn();
    } else if (bgm_step % 4 == 2) {
      bassEnvelope.noteOff();
    }
    
    bgm_step = (bgm_step + 1) % BGM_PATTERN_LENGTH;
    bgmTimer.start();
  }

  // Process pitch sequencing during sfx playback
  if (active_sound == 1) {
    tick_counter++;
    // Note 2: E5 (659Hz) at ~90ms (24 ticks)
    if (tick_counter == 24) {
      aOsc.setFreq(659.25f);
      envelope.noteOn();
    }
    // Note 3: G5 (784Hz) at ~180ms (48 ticks)
    if (tick_counter == 48) {
      aOsc.setFreq(783.99f);
      envelope.noteOn();
    }
    // Fade off chime after 320ms
    if (tick_counter >= 80) {
      envelope.noteOff();
      active_sound = 0;
    }
  }
  else if (active_sound == 2) {
    tick_counter++;
    // Interpolate sweep frequency from 800Hz down to 150Hz over 75 control ticks
    if (tick_counter < 75) {
      float f = 800.0f - (650.0f * (float)tick_counter / 75.0f);
      aOsc.setFreq(f);
    } else {
      envelope.noteOff();
      active_sound = 0;
    }
  }
  else if (active_sound == 3) {
    tick_counter++;
    if (tick_counter >= 10) {
      envelope.noteOff();
      active_sound = 0;
    }
  }
  else if (active_sound == 4) {
    tick_counter++;
    // Interpolate slide down from 300Hz to 60Hz over 350 control ticks (~1.4 seconds)
    if (tick_counter < 350) {
      float f = 300.0f - (240.0f * (float)tick_counter / 350.0f);
      aOsc.setFreq(f);
    } else {
      envelope.noteOff();
      active_sound = 0;
    }
  }
  else if (active_sound == 5) {
    tick_counter++;
    if (tick_counter >= 20) { // 20 ticks * 4ms = 80ms
      envelope.noteOff();
      active_sound = 0;
    }
  }
  else if (active_sound == 6) {
    tick_counter++;
    if (tick_counter >= 15) { // 15 ticks * 4ms = 60ms
      envelope.noteOff();
      active_sound = 0;
    }
  }
}

StereoOutput updateAudio() {
  int sfx = ((int)aOsc.next() * (int)envelope.next()) >> 8;
  int melody = ((int)aBgmOsc.next() * (int)bgmEnvelope.next()) >> 8;
  int bass = ((int)aBassOsc.next() * (int)bassEnvelope.next()) >> 8;
  
  // Mix channels
  int mixed = (sfx * 150 + melody * 45 + bass * 60) >> 8; // Range: -134 to 134

  // Perform multiplication before division to maintain full 16-bit digital resolution.
  // Changed multiplier from 140 to 70 to prevent hardware amplifier clipping.
  int outputL = (mixed * 70 * volume_scale) / 6;
  int outputR = outputL;

  return StereoOutput::from16Bit(outputL, outputR);
}
