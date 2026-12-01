/**
 * @file    ADF4351.cpp
 * @brief   ADF4351 register maths and SPI (see ADF4351.h for the signal chain).
 *
 * Register bit fields used here (ADF4351 data sheet, Rev. A):
 *   R0  [30:15] INT, [14:3] FRAC
 *   R1  [27] prescaler 8/9, [26:15] phase value, [14:3] MOD
 *   R2  [30:29] noise mode, [28:26] MUXOUT, [25] doubler, [24] RDIV2, [23:14] R,
 *       [13] double buffer, [12:9] charge pump, [8] LDF, [7] LDP, [6] PD polarity
 *   R3  [23] band select clock mode, [22] ABP, [21] charge cancel, [14:3] clock divider
 *   R4  [23] feedback = fundamental, [22:20] output divider, [19:12] band select divider,
 *       [10] mute till LD, [5] RF enable, [4:3] output power
 *   R5  [23:22] LD pin mode (01 = digital lock detect), [20:19] reserved = 11
 */
#include "ADF4351.h"
#include "config.h"
#include <math.h>

void ADF4351::begin(SPIClass* spi, int lePin, int cePin) {
  spi_ = spi; le_ = lePin; ce_ = cePin;
  pinMode(le_, OUTPUT);
  digitalWrite(le_, LOW);               // LE idles low; a rising edge latches
  pinMode(ce_, OUTPUT);
  digitalWrite(ce_, HIGH);
}

void ADF4351::setChipEnable(bool on) {
  digitalWrite(ce_, on ? HIGH : LOW);
  if (!on) valid_ = false;              // force a full rewrite after re-enable
}

void ADF4351::writeReg(uint32_t v) {
  static const SPISettings s(ADF_SPI_HZ, MSBFIRST, SPI_MODE0);
  spi_->beginTransaction(s);
  digitalWrite(le_, LOW);
  spi_->transfer32(v);
  digitalWrite(le_, HIGH);              // latch on the rising edge
  digitalWrite(le_, LOW);
  spi_->endTransaction();
  last_[v & 7] = v;
}

void ADF4351::writeAll(const AdfSolution& s) {
  for (int i = 5; i >= 0; i--) writeReg(s.reg[i]);
  valid_ = true;
}

int ADF4351::writeChanged(const AdfSolution& s, bool forceR0) {
  if (!valid_) { writeAll(s); return 6; }
  int n = 0;
  for (int i = 5; i >= 1; i--)
    if (s.reg[i] != last_[i]) { writeReg(s.reg[i]); n++; }
  if (forceR0 || s.reg[0] != last_[0] || n) { writeReg(s.reg[0]); n++; }
  return n;
}

AdfSolution ADF4351::solve(double fOut, const AdfConfig& c) {
  AdfSolution s;
  auto fail = [&](const char* m) { strlcpy(s.err, m, sizeof(s.err)); s.ok = false; return s; };

  if (fOut < 35e6 || fOut > 4.4e9) return fail("Frequency outside 35 MHz - 4.4 GHz");
  uint16_t r = constrain(c.r, (uint16_t)1, (uint16_t)1023);
  s.fPfd = c.refHz * (c.doubler ? 2 : 1) / (r * (c.div2 ? 2 : 1));
  if (!c.intN && s.fPfd > 32e6) return fail("PFD above 32 MHz (fractional mode)");
  if (c.intN && s.fPfd > 90e6) return fail("PFD above 90 MHz");

  // Smallest output divider that puts the VCO at or above 2.2 GHz
  uint8_t d = 0;
  while (d < 6 && fOut * (1 << d) < 2.2e9) d++;
  s.divSel = d;
  double fVcoWanted = fOut * (1 << d);

  double n = fVcoWanted / s.fPfd;
  uint16_t mod = c.intN ? 2 : constrain(c.mod, (uint16_t)2, (uint16_t)4095);
  uint32_t in = (uint32_t)floor(n);
  uint32_t fr = c.intN ? 0 : (uint32_t)llround((n - in) * mod);
  if (c.intN) in = (uint32_t)llround(n);
  if (fr >= mod) { in++; fr = 0; }

  s.prescaler89 = fVcoWanted > 3.6e9;
  uint32_t minInt = s.prescaler89 ? 75 : 23;
  if (in < minInt) return fail(s.prescaler89 ? "INT < 75: lower the PFD" : "INT < 23: lower the PFD");
  if (in > 65535) return fail("INT > 65535: raise the PFD");

  s.intN = in; s.frac = fr; s.mod = mod;
  s.fVco = (in + (double)fr / mod) * s.fPfd;
  s.fOut = s.fVco / (1 << d);
  s.step = (c.intN ? s.fPfd : s.fPfd / mod) / (1 << d);

  // VCO band select runs on every R0 write and dominates retune time (~100-170 us
  // measured with a 125 kHz band-select clock). Fast band-select mode (R3 DB23)
  // allows up to 500 kHz with a divider <= 254; keep slow mode for low PFDs.
  bool bsFast = c.fastBandSelect && s.fPfd > 500e3;
  uint32_t bsDiv = (uint32_t)ceil(s.fPfd / (bsFast ? 500e3 : 125e3));
  bsDiv = constrain(bsDiv, (uint32_t)1, (uint32_t)(bsFast ? 254 : 255));

  s.reg[0] = (in << 15) | (fr << 3) | 0;
  s.reg[1] = ((uint32_t)s.prescaler89 << 27) | (1UL << 15) | ((uint32_t)mod << 3) | 1;
  s.reg[2] = ((c.lowSpur ? 3UL : 0UL) << 29) | ((uint32_t)(c.mux & 7) << 26) |
             ((uint32_t)c.doubler << 25) | ((uint32_t)c.div2 << 24) | ((uint32_t)r << 14) |
             (1UL << 13) |                                   // double-buffer the output divider
             ((uint32_t)(c.cp & 15) << 9) |
             ((uint32_t)c.intN << 8) |                       // LDF: 1 = integer-N lock detect
             ((uint32_t)c.intN << 7) |                       // LDP: 6 ns (int) / 10 ns (frac)
             (1UL << 6) | 2;                                 // positive PD polarity (passive filter)
  s.reg[3] = ((uint32_t)bsFast << 23) |                      // band select clock mode
             ((uint32_t)c.intN << 22) |                      // ABP 3 ns for integer-N
             ((uint32_t)c.intN << 21) |                      // charge cancellation for integer-N
             (150UL << 3) | 3;                               // clock divider (unused, clock div off)
  s.reg[4] = (1UL << 23) | ((uint32_t)d << 20) | (bsDiv << 12) |
             ((uint32_t)c.mtld << 10) | ((uint32_t)c.rfEnable << 5) |
             ((uint32_t)(c.power & 3) << 3) | 4;
  s.reg[5] = (1UL << 22) | (3UL << 19) | 5;
  s.ok = true;
  return s;
}
