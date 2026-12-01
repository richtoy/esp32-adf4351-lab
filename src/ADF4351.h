/**
 * @file    ADF4351.h
 * @brief   ADF4351 wideband PLL synthesiser: register maths and SPI writes.
 *
 * Signal chain (all inside the chip):
 *
 *   REFIN -> [x2 doubler] -> [/R counter] -> [/2] -> f_PFD --> phase detector
 *                                                                |
 *   VCO 2.2-4.4 GHz <- loop filter <- charge pump <--------------+
 *      |                                                         ^
 *      +--> /N  (N = INT + FRAC/MOD) ----------------------------+
 *      +--> output divider /1../64 -> RFOUT   (35 MHz .. 4.4 GHz)
 *
 *   f_VCO = (INT + FRAC/MOD) x f_PFD,   f_OUT = f_VCO / 2^divSel
 *   step  = f_PFD / MOD / 2^divSel      (fractional mode)
 *
 * The chip has six write-only 32-bit registers R0..R5 (the low 3 bits are the
 * register address). They are shifted in MSB first on CLK rising edges while LE
 * is low and latched on LE's rising edge. After power-up write R5..R0; to retune,
 * write only what changed, always ending with R0 (R0 starts the VCO band select
 * and, with double buffering on, applies a new output divider).
 *
 * Not thread-safe; RfEngine serialises access.
 */
#pragma once
#include <Arduino.h>
#include <SPI.h>

/// PLL configuration that does not depend on the output frequency.
struct AdfConfig {
  double   refHz = 25e6;      ///< Reference input frequency
  bool     doubler = false;   ///< Reference doubler (R2 DB25)
  bool     div2 = false;      ///< Reference /2 (R2 DB24)
  uint16_t r = 1;             ///< R counter 1..1023
  uint16_t mod = 4095;        ///< Fractional modulus 2..4095
  uint8_t  cp = 7;            ///< Charge pump current setting 0..15
  bool     lowSpur = false;   ///< Low-spur mode (sigma-delta dither) instead of low-noise
  bool     intN = false;      ///< Integer-N mode
  uint8_t  mux = 6;           ///< MUXOUT select 0..6
  uint8_t  power = 0;         ///< Output power 0..3 (-4/-1/+2/+5 dBm)
  bool     rfEnable = true;   ///< RF output enable (R4 DB5)
  bool     mtld = false;      ///< Mute till lock detect (R4 DB10)
  bool     fastBandSelect = true; ///< Fast VCO band select (R3 DB23, 500 kHz clock)
};

/// Result of solving for one output frequency.
struct AdfSolution {
  bool     ok = false;
  char     err[48] = "";
  double   fPfd = 0, fVco = 0;
  double   fOut = 0;          ///< Frequency actually produced (after rounding)
  double   step = 0;          ///< Frequency resolution at this output
  uint16_t intN = 0, frac = 0, mod = 2;
  uint8_t  divSel = 0;        ///< Output divider = 2^divSel
  bool     prescaler89 = false;
  uint32_t reg[6] = {0};      ///< R0..R5 ready to write
};

class ADF4351 {
 public:
  /// Start the driver on an SPI bus already begun on the CLK/DAT pins.
  void begin(SPIClass* spi, int lePin, int cePin);

  /**
   * @brief Work out INT/FRAC/MOD, dividers and all six registers for @p fOut.
   *        Pure maths: touches no hardware.
   */
  static AdfSolution solve(double fOut, const AdfConfig& c);

  /// Write R5..R0 unconditionally (after power-up or chip enable).
  void writeAll(const AdfSolution& s);

  /// Write only the registers that differ from the last write, then R0.
  /// @param forceR0 write R0 even if unchanged (restarts band select)
  /// @return number of registers written
  int writeChanged(const AdfSolution& s, bool forceR0 = true);

  /// Write a single register value (used for fast R4 power/enable changes).
  void writeReg(uint32_t value);

  /// Chip enable pin.
  void setChipEnable(bool on);

  /// Last value written to register @p i (0..5).
  uint32_t last(int i) const { return last_[i]; }

  /// Datasheet output power for setting 0..3, dBm.
  static int powerDbm(uint8_t p) { static const int t[4] = {-4, -1, 2, 5}; return t[p & 3]; }
  /// Nominal charge pump current for setting 0..15 with RSET = 5.1 kOhm, mA.
  static float cpMilliamps(uint8_t cp) { return 0.3125f * (cp + 1); }

 private:
  SPIClass* spi_ = nullptr;
  int le_ = -1, ce_ = -1;
  uint32_t last_[6] = {0};
  bool valid_ = false;
};
