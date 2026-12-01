/**
 * @file    RfEngine.h
 * @brief   Owns the ADF4351 and runs the transmit modes: carrier, Morse,
 *          framed data (2-FSK / 4-FSK / OOK / 4-ASK), frequency hopping and
 *          sweeps. Also measures lock time and counts the MUXOUT frequency.
 *
 * Threading follows SigGen: public methods take a recursive mutex; a periodic
 * esp_timer only wakes the engine task, which does the SPI and pin work.
 * A low-priority meter task samples LD/MUX and the MUXOUT pulse counter.
 * Use the global instance `rf`.
 */
#pragma once
#include <Arduino.h>
#include <SPI.h>
#include <vector>
#include "State.h"
#include "ADF4351.h"

/// Result of a lock-time test.
struct LockTest {
  bool     valid = false;
  uint8_t  runs = 0, dropped = 0;     ///< Retunes measured / retunes where LD went low
  uint32_t minUs = 0, avgUs = 0, maxUs = 0;   ///< Time from latch to LD high again (dropped runs only)
  double   f1 = 0, f2 = 0;
};

/// Frame layout for data modes (documented for receivers / RF Analyzer):
/// preamble 0xAA x4, sync 0x2D 0xD4, length (1 byte), payload, CRC-16/CCITT-FALSE
/// over length+payload (poly 0x1021, init 0xFFFF), MSB first.
class RfEngine {
 public:
  void begin();

  RfState state();
  /// Replace all settings, rewrite the chip and (re)start the selected mode.
  void apply(const RfState& s);
  /// Solution for the carrier frequency with the current settings.
  AdfSolution solution();

  /// Run a lock-time test: alternate f1/f2 @p runs times. Pauses the running mode.
  LockTest lockTest(double f1, double f2, int runs);
  LockTest lastLockTest();

  /// @name Live values
  ///@{
  bool   locked() const { return ld_; }          ///< LD pin
  bool   muxLevel() const { return mux_; }       ///< MUX pin level
  double muxHz() const { return muxHz_; }        ///< MUXOUT pulse rate (R/N divider modes)
  double currentFreq() const { return curF_; }   ///< Frequency being output now
  bool   rfActive() const { return rfLive_; }    ///< RF stage on right now (keying state)
  uint32_t symbolCount() const { return symbols_; }
  const char* modeName() const;
  String hopSequenceJson();                      ///< Current hop order, for the UI
  ///@}

 private:
  static void taskThunk(void* p) { static_cast<RfEngine*>(p)->task(); }
  static void meterThunk(void* p) { static_cast<RfEngine*>(p)->meterTask(); }
  static void timerCb(void* p);
  void task();
  void meterTask();
  AdfConfig config(const RfState& s, uint8_t power, bool rfEn) const;
  void startTimer(double periodUs);
  void stopTimer();
  void setPdr(bool on);
  void buildMorse();
  void buildFrame();
  void buildHops();
  void tick();
  void tune(double f, uint8_t power);

  SPIClass spi_{HSPI};
  ADF4351 adf_;
  RfState st_;
  SemaphoreHandle_t mtx_ = nullptr;
  TaskHandle_t task_ = nullptr;
  esp_timer_handle_t timer_ = nullptr;
  volatile bool timerOn_ = false;     ///< false once stopTimer() ran: late queued ticks are ignored

  std::vector<uint8_t> seq_;          ///< Morse on/off units, or data symbols
  std::vector<AdfSolution> tones_;    ///< Precomputed solutions (FSK tones / hop channels)
  std::vector<uint8_t> hopOrder_;
  size_t pos_ = 0;
  uint32_t gapTicks_ = 0, gapLeft_ = 0;
  uint32_t sweepIdx_ = 0; int sweepDir_ = 1;
  volatile bool ld_ = false, mux_ = false, rfLive_ = false;
  volatile double muxHz_ = 0, curF_ = 0;
  volatile uint32_t symbols_ = 0;
  uint32_t rng_ = 1;
  LockTest lt_;
  void* pcnt_ = nullptr;              ///< pcnt_unit_handle_t
};

extern RfEngine rf;
