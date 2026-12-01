/**
 * @file    Display.cpp
 * @brief   T-Display pages (Network, RF, PLL, System) drawn into a full-screen
 *          sprite at ~5 fps, plus button handling.
 *
 * Left button: short = RF on/off, long = hotspot on.
 * Right button: short = next page, long = back to a plain carrier.
 */
#include "Display.h"
#include "config.h"
#include "NetManager.h"
#include "RfEngine.h"
#include "WebUI.h"
#include <TFT_eSPI.h>
#include <qrcode.h>

namespace {
TFT_eSPI tft;
TFT_eSprite spr(&tft);
enum Page { PG_NET, PG_RF, PG_PLL, PG_SYSTEM, PG_COUNT };
int page = PG_NET;
uint32_t lastDraw = 0;

const uint16_t C_BG = TFT_BLACK, C_FG = TFT_WHITE, C_ACC = 0x07FF, C_DIM = 0x7BEF, C_OK = 0x07E0, C_WARN = 0xFD20;

/// Debounced button with short-press (released < 800 ms) and long-press events.
struct Button {
  int pin; bool down = false; uint32_t t0 = 0; bool longFired = false;
  // returns 0 none, 1 short, 2 long
  int poll() {
    bool d = digitalRead(pin) == LOW;
    uint32_t now = millis();
    if (d && !down) { down = true; t0 = now; longFired = false; }
    else if (d && down && !longFired && now - t0 > 800) { longFired = true; return 2; }
    else if (!d && down) { down = false; if (!longFired && now - t0 > 30) return 1; }
    return 0;
  }
};
Button btnA{PIN_BTN_A}, btnB{PIN_BTN_B};

/// Frequency with an auto-selected unit.
String fmtFreq(double f) {
  char b[24];
  if (f >= 1e6) snprintf(b, sizeof(b), "%.6f MHz", f / 1e6);
  else if (f >= 1e3) snprintf(b, sizeof(b), "%.3f kHz", f / 1e3);
  else snprintf(b, sizeof(b), "%.2f Hz", f);
  return b;
}

/// Draw a QR code, picking the smallest version (3..6) that fits the text.
void drawQr(const String& text, int x, int y, int maxPx) {
  QRCode qr;
  static uint8_t buf[256];
  int ver = 3;
  while (ver <= 6 && qrcode_initText(&qr, buf, ver, ECC_LOW, text.c_str()) != 0) ver++;
  if (ver > 6) return;
  int scale = max(1, maxPx / (qr.size + 2));
  int sz = (qr.size + 2) * scale;
  spr.fillRect(x, y, sz, sz, TFT_WHITE);
  for (int yy = 0; yy < qr.size; yy++)
    for (int xx = 0; xx < qr.size; xx++)
      if (qrcode_getModule(&qr, xx, yy)) spr.fillRect(x + (xx + 1) * scale, y + (yy + 1) * scale, scale, scale, TFT_BLACK);
}

void header(const char* title) {
  spr.fillRect(0, 0, 240, 18, 0x18E3);
  spr.setTextColor(C_ACC, 0x18E3);
  spr.setTextFont(2);
  spr.setTextDatum(TL_DATUM);
  spr.drawString(title, 4, 1);
  // page dots
  for (int i = 0; i < PG_COUNT; i++) spr.fillCircle(200 + i * 10, 9, 3, i == page ? C_ACC : C_DIM);
}

// Hotspot: show SSID, password, IP and a Wi-Fi join QR code.
// Station: show the LAN address, mDNS name and a QR code of the URL.
void pageNet() {
  header("Network");
  spr.setTextFont(2);
  spr.setTextColor(C_FG, C_BG);
  NetState s = net.state();
  String qr;
  int y = 24;
  auto line = [&](const String& a, uint16_t col = C_FG) { spr.setTextColor(col, C_BG); spr.drawString(a, 4, y); y += 17; };
  if (net.apActive()) {
    line("Hotspot:", C_DIM);
    line(net.apSsid(), C_ACC);
    line("Pass: " + net.apPass());
    line("http://" + net.apIp().toString(), C_OK);
    if (s == NetState::ApStaTrying) line("Joining Wi-Fi...", C_WARN);
    else if (s == NetState::ApStaJoined) line("LAN " + net.staIp().toString(), C_OK);
    else line(String(net.apClients()) + " connected", C_DIM);
    qr = "WIFI:T:WPA;S:" + net.apSsid() + ";P:" + net.apPass() + ";;";
  } else if (s == NetState::StaConnecting) {
    line("Connecting to", C_DIM);
    line(net.staSsid(), C_ACC);
    line("...", C_WARN);
  } else {
    line("Wi-Fi: " + net.staSsid(), C_DIM);
    line(net.staIp().toString(), C_ACC);
    line(String(HOSTNAME) + ".local", C_OK);
    line("RSSI " + String(net.rssi()) + " dBm", C_DIM);
    line(String(WebUI::wsClients()) + " browser(s)", C_DIM);
    qr = "http://" + net.staIp().toString() + "/";
  }
  if (qr.length()) drawQr(qr, 128, 22, 112);
}

void pageRf() {
  header("RF");
  RfState s = rf.state();
  bool lk = rf.locked();
  spr.setTextDatum(TL_DATUM);
  spr.setTextFont(4);
  spr.setTextColor(s.rfOn ? C_FG : C_DIM, C_BG);
  spr.drawString(fmtFreq(rf.currentFreq()), 4, 26);
  spr.setTextFont(2);
  spr.setTextColor(lk ? C_OK : TFT_RED, C_BG);
  spr.drawString(lk ? "LOCKED" : "NO LOCK", 4, 58);
  spr.setTextColor(C_ACC, C_BG);
  spr.drawString(rf.modeName(), 90, 58);
  spr.setTextColor(C_FG, C_BG);
  spr.drawString(String(ADF4351::powerDbm(s.power)) + " dBm", 170, 58);
  spr.setTextColor(rf.rfActive() ? C_OK : C_DIM, C_BG);
  spr.drawString(!s.rfOn ? "RF OFF" : rf.rfActive() ? "RF on air" : "RF keyed off", 4, 80);
  spr.setTextColor(C_DIM, C_BG);
  spr.drawString(String("Symbols ") + rf.symbolCount(), 4, 100);
  spr.drawString(s.extRef ? "Ext ref" : "25 MHz ref", 150, 100);
}

void pagePll() {
  header("PLL");
  AdfSolution p = rf.solution();
  spr.setTextFont(2);
  spr.setTextDatum(TL_DATUM);
  int y = 22;
  auto line = [&](const String& a, uint16_t col = C_FG) { spr.setTextColor(col, C_BG); spr.drawString(a, 4, y); y += 16; };
  if (!p.ok) { line(p.err, TFT_RED); return; }
  line("PFD " + String(p.fPfd / 1e6, 3) + " MHz   VCO " + String(p.fVco / 1e6, 3), C_FG);
  line("INT " + String(p.intN) + "  FRAC " + String(p.frac) + "  MOD " + String(p.mod), C_ACC);
  line("Divider /" + String(1 << p.divSel) + "   prescaler " + (p.prescaler89 ? "8/9" : "4/5"));
  line("Step " + String(p.step, 1) + " Hz", C_FG);
  line("Error " + String(p.fOut - rf.state().freq, 1) + " Hz", C_WARN);
  double mh = rf.muxHz();
  line(mh > 1 ? "MUX " + String(mh / 1e3, 1) + " kHz" : String("MUX level ") + (rf.muxLevel() ? "high" : "low"), C_DIM);
}

void pageSystem() {
  header("System");
  spr.setTextFont(2);
  spr.setTextColor(C_FG, C_BG);
  int y = 24;
  auto line = [&](const String& s) { spr.drawString(s, 4, y); y += 17; };
  line("Uptime: " + String(millis() / 60000) + " min");
  line("Free heap: " + String(ESP.getFreeHeap() / 1024) + " kB");
  spr.setTextColor(C_DIM, C_BG);
  line("A: RF on/off  (hold: hotspot)");
  line("B: next page  (hold: carrier)");
  line("Max 30-40 dB pad to HackRF!");
}
}  // namespace

namespace Display {

void begin() {
  pinMode(PIN_BTN_A, INPUT_PULLUP);
  pinMode(PIN_BTN_B, INPUT);
  tft.init();
  tft.setRotation(1);
  tft.fillScreen(C_BG);
  spr.setColorDepth(16);
  spr.createSprite(240, 135);
}

void showBootMessage(const char* l1, const char* l2) {
  tft.fillScreen(C_BG);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(C_ACC, C_BG);
  tft.drawString(l1, 120, 55, 4);
  tft.setTextColor(C_FG, C_BG);
  tft.drawString(l2, 120, 90, 2);
}

void loop() {
  int a = btnA.poll(), b = btnB.poll();
  if (a == 1) { RfState s = rf.state(); s.rfOn = !s.rfOn; rf.apply(s); WebUI::markStateDirty(); }
  else if (a == 2) { net.forceHotspot(); page = PG_NET; }
  if (b == 1) page = (page + 1) % PG_COUNT;
  else if (b == 2) { RfState s = rf.state(); s.mode = RfMode::Carrier; rf.apply(s); WebUI::markStateDirty(); page = PG_RF; }

  if (millis() - lastDraw < 200) return;
  lastDraw = millis();
  spr.fillSprite(C_BG);
  switch (page) {
    case PG_NET: pageNet(); break;
    case PG_RF: pageRf(); break;
    case PG_PLL: pagePll(); break;
    case PG_SYSTEM: pageSystem(); break;
  }
  spr.pushSprite(0, 0);
}

}  // namespace Display
