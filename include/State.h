/**
 * @file    State.h
 * @brief   Everything the user can set in ADF Lab, as one plain-old-data struct
 *          that is autosaved to NVS. Bump RfState::version when the layout changes.
 */
#pragma once
#include <Arduino.h>
#include "config.h"

/// What the engine is doing.
enum class RfMode : uint8_t {
  Carrier = 0,   ///< Steady carrier
  Morse = 1,     ///< CW beacon keyed on the PDR pin
  Data = 2,      ///< Framed data: 2-FSK, 4-FSK, OOK or 4-ASK
  Hop = 3,       ///< Pseudo-random frequency hopping
  Sweep = 4      ///< Stepped sweep / chirp
};

/// Data modulation schemes.
enum class DataMod : uint8_t {
  FSK2 = 0,      ///< 1 bit/symbol, two tones f0 +/- shift/2
  FSK4 = 1,      ///< 2 bits/symbol (Gray), tones f0 + {-3,-1,+1,+3} x shift/2
  OOK = 2,       ///< 1 = carrier on, 0 = off (PDR pin)
  ASK4 = 3       ///< 2 bits/symbol (Gray) on the four output power levels
};

struct RfState {
  uint32_t version = 2;

  // --- carrier ---
  double   freq = 433920000.0;   ///< Requested output frequency, Hz
  uint8_t  power = 0;            ///< Output power: 0 = -4, 1 = -1, 2 = +2, 3 = +5 dBm
  bool     rfOn = true;          ///< RF output enabled
  RfMode   mode = RfMode::Carrier;

  // --- PLL settings (the "PLL lab") ---
  bool     extRef = false;       ///< Use an external reference on MCLK (on-board oscillator link removed)
  double   extRefHz = 10000000.0;///< External reference frequency
  bool     refDoubler = false;   ///< Reference doubler
  bool     refDiv2 = false;      ///< Reference divide-by-2
  uint16_t rCounter = 1;         ///< R counter 1..1023
  uint16_t mod = 4095;           ///< Fractional modulus 2..4095
  uint8_t  chargePump = 7;       ///< 0..15 -> 0.31..5.0 mA (with the usual 5.1k RSET)
  bool     lowSpur = false;      ///< Low-spur mode (dithering) instead of low-noise mode
  bool     intN = false;         ///< Integer-N mode (FRAC forced to 0)
  bool     mtld = false;         ///< Mute RF until lock detect
  bool     fastBand = true;       ///< Fast VCO band select (shorter retune gap)
  uint8_t  muxout = 6;           ///< MUXOUT: 0 tri-state, 1 DVDD, 2 DGND, 3 R counter, 4 N divider, 5 analog LD, 6 digital LD

  // --- Morse ---
  char     morseText[64] = "VVV DE ADFLAB";
  uint8_t  wpm = 15;
  float    morseGap = 3.0f;      ///< Seconds of silence between repeats

  // --- data frames ---
  DataMod  dataMod = DataMod::FSK2;
  char     dataText[64] = "2-FSK HELLO FROM ADF LAB";
  float    baud = 100.0f;        ///< Symbols per second
  float    shift = 5000.0f;      ///< FSK tone spacing, Hz
  float    frameGap = 1.0f;      ///< Seconds between frames
  bool     gapOff = true;        ///< RF off between frames

  // --- hopping ---
  double   hopStart = 433050000.0;
  double   hopSpacing = 100000.0;
  uint8_t  hopChannels = 16;     ///< 2..64
  float    hopDwell = 50.0f;     ///< ms per hop
  uint32_t hopSeed = 1234;

  // --- sweep ---
  double   sweepStart = 430000000.0;
  double   sweepStop = 440000000.0;
  uint16_t sweepSteps = 200;
  float    sweepStepMs = 5.0f;
  bool     sweepTriangle = false;
  bool     sweepLog = false;
};
