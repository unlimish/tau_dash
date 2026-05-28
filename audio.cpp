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

#include "audio.h"
#include "game_state.h"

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
      // Victory Chime (C5: 523.25Hz)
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
