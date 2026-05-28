#ifndef GAME_STATE_H
#define GAME_STATE_H

#include <Arduino.h>
#include <U8g2lib.h>
#include "constants.h"

// --- Graphics Display Object ---
extern U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2;

// --- Global Shared Variables ---
extern float cam_x;
extern float cam_y;
extern float cam_angle;
extern float cam_vx;
extern float cam_vy;

extern float time_left;
extern int last_tick_second;
extern unsigned long game_timer;
extern bool game_over;

extern volatile int volume_scale;

extern int zoom_index;
extern float zoom;

extern int target_index;
extern int score;
extern float total_distance;
extern unsigned long msg_timer;
extern char msg_buf[32];
extern const char* nearest_building;

// --- Sound Request Variable ---
extern volatile int trigger_sound;

#endif // GAME_STATE_H
