#ifndef CONSTANTS_H
#define CONSTANTS_H

#include <Arduino.h>

// --- Hardware Pins Definition ---
#define JOY_X_PIN 26
#define JOY_Y_PIN 27
#define SW0_PIN 19 // Rotation Mode button (hold SW0 and use joystick to rotate)
#define SW1_PIN 18 // Reset to Spawn Point button
#define SW2_PIN 17 // Cycle Zoom Level button
#define SW3_PIN 16 // Manual Target Skip button

// --- Game Landmarks (Scaled coords matching map_data.h) ---
struct Landmark {
  const char* name;
  int16_t x;
  int16_t y;
};

#define LANDMARK_COUNT 24
const Landmark landmarks[LANDMARK_COUNT] = {
  {"Library", -509, 223},
  {"Art-Theque", -630, 289},
  {"Media Center", -564, 246},
  {"Design Bldg", -740, 336},
  {"TAU Hall", -743, 289},
  {"Gymnasium", -733, 236},
  {"Sculpture Bldg", -772, 411},
  {"Sekaido", -701, 290},
  {"Painting East", -617, 197},
  {"Green Hall", -673, 312},
  {"Tamabi Pan", -526, 291},
  {"Lecture Hall", -569, 300},
  {"Club Bldg", -830, 348},
  {"Liberal Arts", -672, 257},
  {"BLUE CUBE", -789, 517},
  {"Textile Bldg", -608, 407},
  {"Olive Hall", -704, 547},
  {"Workshop Ctr", -744, 380},
  {"Crafts Bldg", -674, 411},
  {"Info Design", -509, 315},
  {"Admin Bldg", -560, 183},
  {"2nd Workshop", -794, 345},
  {"Paper Workshop", -630, 100},
  {"Painting North", -709, 165}
};

// --- Game Constants ---
const float SPAWN_X = -650.0f;
const float SPAWN_Y = 300.0f;

const float zoom_levels[] = {0.5f, 1.0f, 1.8f};

#endif // CONSTANTS_H
