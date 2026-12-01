/**
 * @file    RfEngine.cpp
 * @brief   Transmit modes, lock-time test and MUXOUT counter (see RfEngine.h).
 *
 * How each mode drives the chip:
 *   Carrier  one full register write.
 *   Morse    PDR pin toggled per Morse unit (1200/WPM ms): the PLL stays locked,
 *            only the output stage switches, so keying is clean and instant.
 *   Data     2-FSK/4-FSK: one R0 write per symbol (tones precomputed);
 *            OOK: PDR pin; 4-ASK: one R4 write per symbol (output power level).
 *   Hop      one retune per dwell period, channel order from a seeded shuffle.
 *   Sweep    one retune per step (linear or logarithmic, saw-tooth or triangle).
 *
 * Every retune makes the PLL re-settle; how long that takes depends on the board's
 * loop filter. lockTest() measures it by timing the LD pin after the R0 latch.
 */
#include "RfEngine.h"
#include "config.h"
#include <esp_timer.h>
#include <driver/gpio.h>
#include <driver/pulse_cnt.h>
#include <math.h>

RfEngine rf;

namespace {
struct Lock {
  SemaphoreHandle_t m;
  explicit Lock(SemaphoreHandle_t mm) : m(mm) { xSemaphoreTakeRecursive(m, portMAX_DELAY); }
  ~Lock() { xSemaphoreGiveRecursive(m); }
};

/// International Morse for A-Z, 0-9 and a little punctuation.
const char* morseFor(char c) {
  static const char* letters[26] = {".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..",
                                    ".---", "-.-", ".-..", "--", "-.", "---", ".--.", "--.-", ".-.",
                                    "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--.."};
  static const char* digits[10] = {"-----", ".----", "..---", "...--", "....-",
                                   ".....", "-....", "--...", "---..", "----."};
  if (c >= 'a' && c <= 'z') c -= 32;
  if (c >= 'A' && c <= 'Z') return letters[c - 'A'];
  if (c >= '0' && c <= '9') return digits[c - '0'];
  switch (c) {
    case '/': return "-..-.";  case '?': return "..--..";  case '.': return ".-.-.-";
    case ',': return "--..--"; case '=': return "-...-";   case '+': return ".-.-.";
  }
  return nullptr;
}

uint16_t crc16(const uint8_t* d, size_t n) {   // CRC-16/CCITT-FALSE
  uint16_t c = 0xFFFF;
  while (n--) { c ^= (uint16_t)(*d++) << 8; for (int i = 0; i < 8; i++) c = (c & 0x8000) ? (c << 1) ^ 0x1021 : c << 1; }
  return c;
}

/// Gray-coded dibit -> symbol index (00,01,11,10 -> 0,1,2,3)
inline uint8_t grayIndex(uint8_t dibit) { static const uint8_t m[4] = {0, 1, 3, 2}; return m[dibit & 3]; }

}  // namespace

// ------------------------------------------------------------------ setup
void RfEngine::begin() {
  mtx_ = xSemaphoreCreateRecursiveMutex();
  pinMode(PIN_ADF_PDR, OUTPUT);
  digitalWrite(PIN_ADF_PDR, LOW);
  pinMode(PIN_ADF_LD, INPUT);
  pinMode(PIN_ADF_MUX, INPUT);
  spi_.begin(PIN_ADF_CLK, -1, PIN_ADF_DAT, -1);
  adf_.begin(&spi_, PIN_ADF_LE, PIN_ADF_CE);
  delay(50);                            // let the board's regulator and reference settle

  // MUXOUT pulse counter: counts rising edges, hardware accumulates past the 16-bit limit
  pcnt_unit_config_t uc = {};
  uc.high_limit = 30000;
  uc.low_limit = -1;
  uc.flags.accum_count = 1;
  pcnt_unit_handle_t unit = nullptr;
  if (pcnt_new_unit(&uc, &unit) == ESP_OK) {
    pcnt_chan_config_t cc = {};
    cc.edge_gpio_num = PIN_ADF_MUX;
    cc.level_gpio_num = -1;
    pcnt_channel_handle_t ch = nullptr;
    pcnt_new_channel(unit, &cc, &ch);
    pcnt_channel_set_edge_action(ch, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_HOLD);
    pcnt_unit_add_watch_point(unit, uc.high_limit);
    pcnt_unit_enable(unit);
    pcnt_unit_clear_count(unit);
    pcnt_unit_start(unit);
    pcnt_ = unit;
  }

  esp_timer_create_args_t a = {};
  a.callback = &RfEngine::timerCb;
  a.arg = this;
  a.name = "rf";
  esp_timer_create(&a, &timer_);
  // High priority on core 1 (Wi-Fi lives on core 0): symbol timing is what the receiver
  // locks to, and a late symbol is a bit error. Measured on the bench at priority 5: up to
  // 4.5 ms (0.45 symbol at 100 Bd) of jitter and the odd lost symbol, ~25 % frame errors.
  xTaskCreatePinnedToCore(taskThunk, "rf", 4096, this, 19, &task_, 1);
  xTaskCreatePinnedToCore(meterThunk, "rfmeter", 3072, this, 1, nullptr, 1);
}

void RfEngine::timerCb(void* p) { xTaskNotifyGive(static_cast<RfEngine*>(p)->task_); }

void RfEngine::task() {
  for (;;) {
    // pdFALSE: take one tick at a time, so a tick that arrives while the task is late is
    // still sent (late) rather than dropped, which would slip every following symbol
    ulTaskNotifyTake(pdFALSE, portMAX_DELAY);
    Lock l(mtx_);
    if (timerOn_) tick();
  }
}

// Samples LD/MUX and turns the pulse count into a frequency, 4 times a second.
void RfEngine::meterTask() {
  int64_t tPrev = esp_timer_get_time();
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(250));
    ld_ = gpio_get_level((gpio_num_t)PIN_ADF_LD);
    mux_ = gpio_get_level((gpio_num_t)PIN_ADF_MUX);
    if (pcnt_) {
      int count = 0;
      pcnt_unit_get_count((pcnt_unit_handle_t)pcnt_, &count);
      pcnt_unit_clear_count((pcnt_unit_handle_t)pcnt_);
      int64_t now = esp_timer_get_time();
      muxHz_ = count * 1e6 / (double)(now - tPrev);
      tPrev = now;
    }
  }
}

// ------------------------------------------------------------------ helpers
AdfConfig RfEngine::config(const RfState& s, uint8_t power, bool rfEn) const {
  AdfConfig c;
  c.refHz = s.extRef ? s.extRefHz : ADF_REF_ONBOARD_HZ;
  c.doubler = s.refDoubler;
  c.div2 = s.refDiv2;
  c.r = s.rCounter;
  c.mod = s.mod;
  c.cp = s.chargePump;
  c.lowSpur = s.lowSpur;
  c.intN = s.intN;
  c.mux = s.muxout;
  c.power = power;
  c.rfEnable = rfEn;
  c.mtld = s.mtld;
  c.fastBandSelect = s.fastBand;
  return c;
}

void RfEngine::setPdr(bool on) {
  digitalWrite(PIN_ADF_PDR, on ? HIGH : LOW);
  rfLive_ = on && st_.rfOn;
}

void RfEngine::startTimer(double periodUs) {
  esp_timer_stop(timer_);
  ulTaskNotifyValueClear(task_, 0xFFFFFFFF);   // forget ticks queued for the old mode
  timerOn_ = true;
  esp_timer_start_periodic(timer_, (uint64_t)max(100.0, periodUs));
}
void RfEngine::stopTimer() { esp_timer_stop(timer_); timerOn_ = false; }

void RfEngine::tune(double f, uint8_t power) {
  AdfSolution s = ADF4351::solve(f, config(st_, power, st_.rfOn));
  if (!s.ok) return;
  adf_.writeChanged(s);
  curF_ = s.fOut;
}

RfState RfEngine::state() { Lock l(mtx_); return st_; }
AdfSolution RfEngine::solution() { Lock l(mtx_); return ADF4351::solve(st_.freq, config(st_, st_.power, st_.rfOn)); }
LockTest RfEngine::lastLockTest() { Lock l(mtx_); return lt_; }

const char* RfEngine::modeName() const {
  switch (st_.mode) {
    case RfMode::Carrier: return "Carrier";
    case RfMode::Morse: return "Morse";
    case RfMode::Data: { static const char* n[4] = {"2-FSK", "4-FSK", "OOK", "4-ASK"}; return n[(int)st_.dataMod & 3]; }
    case RfMode::Hop: return "Hopping";
    case RfMode::Sweep: return "Sweep";
  }
  return "?";
}

// ------------------------------------------------------------------ apply
void RfEngine::apply(const RfState& in) {
  Lock l(mtx_);
  stopTimer();
  st_ = in;
  st_.power &= 3;
  st_.rCounter = constrain(st_.rCounter, (uint16_t)1, (uint16_t)1023);
  st_.mod = constrain(st_.mod, (uint16_t)2, (uint16_t)4095);
  st_.chargePump &= 15;
  st_.muxout = min<uint8_t>(st_.muxout, 6);
  st_.hopChannels = constrain(st_.hopChannels, (uint8_t)2, (uint8_t)64);
  st_.sweepSteps = constrain(st_.sweepSteps, (uint16_t)2, (uint16_t)5000);
  centreBandsOnCarrier(st_);         // hop channels and sweep band follow the carrier
  st_.wpm = constrain(st_.wpm, (uint8_t)5, (uint8_t)40);
  st_.baud = constrain(st_.baud, 1.0f, 10000.0f);

  // Rewrite all six registers on every settings change: cheap, and it recovers a
  // board that was powered (or power-cycled) after the ESP32 started.
  AdfSolution s = ADF4351::solve(st_.freq, config(st_, st_.power, st_.rfOn));
  if (s.ok) { adf_.writeAll(s); curF_ = s.fOut; }
  pos_ = 0; gapLeft_ = 0; symbols_ = 0;

  if (!st_.rfOn || !s.ok) { setPdr(false); return; }
  switch (st_.mode) {
    case RfMode::Carrier:
      setPdr(true);
      break;
    case RfMode::Morse: {
      buildMorse();
      double unitUs = 1.2e6 / st_.wpm;
      gapTicks_ = (uint32_t)(st_.morseGap * 1e6 / unitUs);
      setPdr(false);
      startTimer(unitUs);
      break;
    }
    case RfMode::Data:
      buildFrame();
      gapTicks_ = (uint32_t)(st_.frameGap * st_.baud);
      setPdr(st_.dataMod != DataMod::OOK);
      startTimer(1e6 / st_.baud);
      break;
    case RfMode::Hop:
      buildHops();
      setPdr(true);
      startTimer(st_.hopDwell * 1000.0);
      break;
    case RfMode::Sweep:
      sweepIdx_ = 0; sweepDir_ = 1;
      setPdr(true);
      startTimer(st_.sweepStepMs * 1000.0);
      break;
  }
}

// ------------------------------------------------------------------ mode builders
void RfEngine::buildMorse() {
  seq_.clear();
  for (const char* p = st_.morseText; *p; p++) {
    if (*p == ' ') { seq_.insert(seq_.end(), 4, 0); continue; }   // word gap = 3 (letter) + 4
    const char* m = morseFor(*p);
    if (!m) continue;
    for (; *m; m++) {
      seq_.insert(seq_.end(), *m == '-' ? 3 : 1, 1);               // dah = 3 units, dit = 1
      seq_.push_back(0);                                            // gap between elements
    }
    seq_.insert(seq_.end(), 2, 0);                                  // letter gap = 3 units
  }
}

void RfEngine::buildFrame() {
  std::vector<uint8_t> bytes = {0xAA, 0xAA, 0xAA, 0xAA, 0x2D, 0xD4};
  size_t len = strnlen(st_.dataText, sizeof(st_.dataText));
  bytes.push_back((uint8_t)len);
  for (size_t i = 0; i < len; i++) bytes.push_back((uint8_t)st_.dataText[i]);
  uint16_t c = crc16(bytes.data() + 6, len + 1);
  bytes.push_back(c >> 8);
  bytes.push_back(c & 0xFF);

  bool two = st_.dataMod == DataMod::FSK4 || st_.dataMod == DataMod::ASK4;
  seq_.clear();
  for (uint8_t b : bytes)
    for (int i = 7; i >= 0; i -= two ? 2 : 1)
      seq_.push_back(two ? grayIndex((b >> (i - 1)) & 3) : (b >> i) & 1);

  tones_.clear();
  if (st_.dataMod == DataMod::FSK2) {
    for (int k : {-1, 1}) tones_.push_back(ADF4351::solve(st_.freq + k * st_.shift / 2, config(st_, st_.power, true)));
  } else if (st_.dataMod == DataMod::FSK4) {
    for (int k : {-3, -1, 1, 3}) tones_.push_back(ADF4351::solve(st_.freq + k * st_.shift / 2, config(st_, st_.power, true)));
  } else if (st_.dataMod == DataMod::ASK4) {
    for (uint8_t p = 0; p < 4; p++) tones_.push_back(ADF4351::solve(st_.freq, config(st_, p, true)));
  }
}

void RfEngine::buildHops() {
  tones_.clear();
  for (int i = 0; i < st_.hopChannels; i++)
    tones_.push_back(ADF4351::solve(st_.hopStart + i * st_.hopSpacing, config(st_, st_.power, true)));
  hopOrder_.resize(st_.hopChannels);
  for (int i = 0; i < st_.hopChannels; i++) hopOrder_[i] = i;
  if (pos_ == 0 && symbols_ == 0) rng_ = st_.hopSeed ? st_.hopSeed : 1;
  for (int i = st_.hopChannels - 1; i > 0; i--) {       // Fisher-Yates with xorshift32
    rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
    int j = rng_ % (i + 1);
    std::swap(hopOrder_[i], hopOrder_[j]);
  }
}

String RfEngine::hopSequenceJson() {
  Lock l(mtx_);
  String s = "[";
  for (size_t i = 0; i < hopOrder_.size() && i < tones_.size(); i++) {
    if (i) s += ",";
    s += String(tones_[hopOrder_[i]].fOut, 0);
  }
  return s + "]";
}

// ------------------------------------------------------------------ the tick
void RfEngine::tick() {
  symbols_ = symbols_ + 1;
  switch (st_.mode) {
    case RfMode::Carrier:
      break;

    case RfMode::Morse:
      if (gapLeft_) { gapLeft_--; return; }
      if (pos_ >= seq_.size()) { pos_ = 0; gapLeft_ = gapTicks_; setPdr(false); return; }
      setPdr(seq_[pos_++]);
      break;

    case RfMode::Data: {
      if (gapLeft_) { gapLeft_--; return; }
      if (pos_ >= seq_.size()) {
        pos_ = 0; gapLeft_ = gapTicks_;
        if (st_.gapOff || st_.dataMod == DataMod::OOK) setPdr(false);
        return;
      }
      uint8_t sym = seq_[pos_++];
      switch (st_.dataMod) {
        case DataMod::FSK2:
        case DataMod::FSK4:
          if (sym < tones_.size() && tones_[sym].ok) { adf_.writeChanged(tones_[sym]); curF_ = tones_[sym].fOut; }
          if (pos_ == 1) setPdr(true);
          break;
        case DataMod::OOK:
          setPdr(sym);
          break;
        case DataMod::ASK4:
          if (sym < tones_.size()) adf_.writeReg(tones_[sym].reg[4]);   // power level only
          if (pos_ == 1) setPdr(true);
          break;
      }
      break;
    }

    case RfMode::Hop:
      if (pos_ >= hopOrder_.size()) { pos_ = 0; buildHops(); }
      {
        const AdfSolution& s = tones_[hopOrder_[pos_++]];
        if (s.ok) { adf_.writeChanged(s); curF_ = s.fOut; }
      }
      break;

    case RfMode::Sweep: {
      double x = (double)sweepIdx_ / (st_.sweepSteps - 1);
      double a = st_.sweepStart, b = st_.sweepStop;
      double f = st_.sweepLog ? a * pow(b / a, x) : a + (b - a) * x;
      tune(f, st_.power);
      if (st_.sweepTriangle) {
        if ((sweepDir_ > 0 && sweepIdx_ + 1 >= st_.sweepSteps) || (sweepDir_ < 0 && sweepIdx_ == 0)) sweepDir_ = -sweepDir_;
        sweepIdx_ += sweepDir_;
      } else {
        sweepIdx_ = (sweepIdx_ + 1) % st_.sweepSteps;
      }
      break;
    }
  }
}

// ------------------------------------------------------------------ lock-time test
// Retunes back and forth and busy-polls LD: after each R0 latch, wait for LD to
// drop (the loop has lost lock) and come back (re-locked). Runs with the engine
// mutex held, from its own task, so the web server stays responsive.
LockTest RfEngine::lockTest(double f1, double f2, int runs) {
  Lock l(mtx_);
  stopTimer();
  LockTest r;
  r.f1 = f1; r.f2 = f2;
  AdfConfig c = config(st_, st_.power, st_.rfOn);
  AdfSolution s1 = ADF4351::solve(f1, c), s2 = ADF4351::solve(f2, c);
  if (!s1.ok || !s2.ok) { lt_ = r; return r; }
  adf_.writeChanged(s1);
  delay(20);
  uint64_t sum = 0;
  r.minUs = UINT32_MAX;
  for (int i = 0; i < runs; i++) {
    const AdfSolution& s = (i & 1) ? s1 : s2;
    int64_t t0 = esp_timer_get_time();
    adf_.writeChanged(s);
    bool dropped = false;
    int64_t tLock = 0;
    while (esp_timer_get_time() - t0 < 20000) {
      int v = gpio_get_level((gpio_num_t)PIN_ADF_LD);
      if (!dropped && !v) dropped = true;
      if (dropped && v) { tLock = esp_timer_get_time(); break; }
    }
    r.runs++;
    if (dropped && tLock) {
      uint32_t us = (uint32_t)(tLock - t0);
      r.dropped++;
      sum += us;
      r.minUs = min(r.minUs, us);
      r.maxUs = max(r.maxUs, us);
    }
    delay(5);
  }
  if (r.dropped) r.avgUs = sum / r.dropped; else r.minUs = 0;
  r.valid = true;
  lt_ = r;
  apply(st_);                      // back to whatever was running
  return r;
}
