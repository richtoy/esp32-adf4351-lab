/**
 * @file    WebUI.cpp
 * @brief   Web server for ADF Lab. Same structure as SigGen.
 *
 * HTTP routes
 *   GET  /, /app.js, /style.css   embedded UI (from web/)
 *   GET  /api/net, /api/scan[?start=1]   network status / Wi-Fi scan
 *   POST /api/connect (ssid, pass), /api/forget, /api/hotspot
 *   GET  /api/rf                  settings + PLL solution + live status in one JSON (for RF Analyzer)
 *   POST /update                  OTA firmware upload (pauses modes and broadcasts while it runs)
 *
 * WebSocket /ws
 *   browser -> device  {"cmd":"get"} | {"cmd":"set", <RfState fields>} |
 *                      {"cmd":"locktest","f1":Hz,"f2":Hz,"runs":n}
 *   device -> browser  {"t":"state"}  settings + PLL solution (registers, INT/FRAC/MOD ...)
 *                      {"t":"status"} live: lock, MUX, MUX Hz, current frequency,
 *                                     symbols sent, lock-test result, network
 */
#include "WebUI.h"
#include "config.h"
#include "NetManager.h"
#include "RfEngine.h"
#include "Storage.h"
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <Update.h>

extern const char index_html[] asm("_binary_web_index_html_start");
extern const char app_js[] asm("_binary_web_app_js_start");
extern const char style_css[] asm("_binary_web_style_css_start");

namespace {
AsyncWebServer server(80);
AsyncWebSocket ws("/ws");

volatile bool stateDirty = true;
volatile bool saveDirty = false;
uint32_t saveAt = 0;
volatile bool lockBusy = false;
volatile bool rebootAt = false;
volatile bool otaActive = false;     // firmware upload in progress: keep the CPU and network free
uint32_t rebootTime = 0;

void sendStatic(AsyncWebServerRequest* r, const char* type, const char* data) {
  AsyncWebServerResponse* res = r->beginResponse(200, type, (const uint8_t*)data, strlen(data));
  res->addHeader("Cache-Control", "no-cache");
  r->send(res);
}

String hex8(uint32_t v) { char b[11]; snprintf(b, sizeof(b), "0x%08X", (unsigned)v); return b; }

// Full settings plus the PLL solution, so the browser can show the maths.
String stateJson() {
  JsonDocument d;
  d["t"] = "state";
  RfState s = rf.state();
  JsonObject j = d["rf"].to<JsonObject>();
  j["freq"] = s.freq; j["power"] = s.power; j["rfOn"] = s.rfOn; j["mode"] = (int)s.mode;
  j["extRef"] = s.extRef; j["extRefHz"] = s.extRefHz; j["refDoubler"] = s.refDoubler; j["refDiv2"] = s.refDiv2;
  j["rCounter"] = s.rCounter; j["mod"] = s.mod; j["chargePump"] = s.chargePump; j["lowSpur"] = s.lowSpur;
  j["intN"] = s.intN; j["mtld"] = s.mtld; j["fastBand"] = s.fastBand; j["muxout"] = s.muxout;
  j["morseText"] = s.morseText; j["wpm"] = s.wpm; j["morseGap"] = s.morseGap;
  j["dataMod"] = (int)s.dataMod; j["dataText"] = s.dataText; j["baud"] = s.baud; j["shift"] = s.shift;
  j["frameGap"] = s.frameGap; j["gapOff"] = s.gapOff;
  j["hopStart"] = s.hopStart; j["hopSpacing"] = s.hopSpacing; j["hopChannels"] = s.hopChannels;
  j["hopDwell"] = s.hopDwell; j["hopSeed"] = s.hopSeed;
  j["sweepStart"] = s.sweepStart; j["sweepStop"] = s.sweepStop; j["sweepSteps"] = s.sweepSteps;
  j["sweepStepMs"] = s.sweepStepMs; j["sweepTriangle"] = s.sweepTriangle; j["sweepLog"] = s.sweepLog;

  AdfSolution p = rf.solution();
  JsonObject q = d["pll"].to<JsonObject>();
  q["ok"] = p.ok; q["err"] = p.err;
  q["fPfd"] = p.fPfd; q["fVco"] = p.fVco; q["fOut"] = p.fOut; q["step"] = p.step;
  q["int"] = p.intN; q["frac"] = p.frac; q["mod"] = p.mod; q["div"] = 1 << p.divSel;
  q["prescaler"] = p.prescaler89 ? "8/9" : "4/5";
  q["dbm"] = ADF4351::powerDbm(s.power);
  q["cpMa"] = ADF4351::cpMilliamps(s.chargePump);
  JsonArray regs = q["regs"].to<JsonArray>();
  for (int i = 0; i < 6; i++) regs.add(hex8(p.reg[i]));
  d["hops"] = serialized(rf.hopSequenceJson());
  String out;
  serializeJson(d, out);
  return out;
}

String statusJson() {
  JsonDocument d;
  d["t"] = "status";
  d["net"] = serialized(net.statusJson());
  d["locked"] = rf.locked();
  d["mux"] = rf.muxLevel();
  d["muxHz"] = rf.muxHz();
  d["curF"] = rf.currentFreq();
  d["rfLive"] = rf.rfActive();
  d["symbols"] = rf.symbolCount();
  d["mode"] = rf.modeName();
  d["lockBusy"] = lockBusy;
  LockTest t = rf.lastLockTest();
  if (t.valid) {
    JsonObject o = d["lockTest"].to<JsonObject>();
    o["runs"] = t.runs; o["dropped"] = t.dropped;
    o["minUs"] = t.minUs; o["avgUs"] = t.avgUs; o["maxUs"] = t.maxUs;
    o["f1"] = t.f1; o["f2"] = t.f2;
  }
  d["heap"] = ESP.getFreeHeap();
  d["up"] = millis() / 1000;
  String out;
  serializeJson(d, out);
  return out;
}

struct LockJob { double f1, f2; int runs; };
void lockTask(void* arg) {
  LockJob j = *(LockJob*)arg;
  delete (LockJob*)arg;
  rf.lockTest(j.f1, j.f2, j.runs);
  lockBusy = false;
  stateDirty = true;
  vTaskDelete(nullptr);
}

template <typename T>
void maybe(JsonVariantConst v, T& dst) { if (!v.isNull()) dst = v.as<T>(); }
void maybeStr(JsonVariantConst v, char* dst, size_t n) { if (v.is<const char*>()) strlcpy(dst, v.as<const char*>(), n); }

void handleCommand(JsonDocument& d) {
  const char* cmd = d["cmd"] | "";
  if (!strcmp(cmd, "get")) { stateDirty = true; return; }
  if (lockBusy) return;

  if (!strcmp(cmd, "set")) {
    RfState s = rf.state();
    if (!d["freq"].isNull()) { double f = d["freq"]; if (f >= 35e6 && f <= 4.4e9) s.freq = f; } maybe(d["power"], s.power); maybe(d["rfOn"], s.rfOn);
    if (!d["mode"].isNull()) s.mode = (RfMode)d["mode"].as<int>();
    maybe(d["extRef"], s.extRef); maybe(d["extRefHz"], s.extRefHz);
    maybe(d["refDoubler"], s.refDoubler); maybe(d["refDiv2"], s.refDiv2);
    maybe(d["rCounter"], s.rCounter); maybe(d["mod"], s.mod); maybe(d["chargePump"], s.chargePump);
    maybe(d["lowSpur"], s.lowSpur); maybe(d["intN"], s.intN); maybe(d["mtld"], s.mtld); maybe(d["fastBand"], s.fastBand); maybe(d["muxout"], s.muxout);
    maybeStr(d["morseText"], s.morseText, sizeof(s.morseText));
    maybe(d["wpm"], s.wpm); maybe(d["morseGap"], s.morseGap);
    if (!d["dataMod"].isNull()) s.dataMod = (DataMod)d["dataMod"].as<int>();
    maybeStr(d["dataText"], s.dataText, sizeof(s.dataText));
    maybe(d["baud"], s.baud); maybe(d["shift"], s.shift); maybe(d["frameGap"], s.frameGap); maybe(d["gapOff"], s.gapOff);
    maybe(d["hopStart"], s.hopStart); maybe(d["hopSpacing"], s.hopSpacing); maybe(d["hopChannels"], s.hopChannels);
    maybe(d["hopDwell"], s.hopDwell); maybe(d["hopSeed"], s.hopSeed);
    maybe(d["sweepStart"], s.sweepStart); maybe(d["sweepStop"], s.sweepStop); maybe(d["sweepSteps"], s.sweepSteps);
    maybe(d["sweepStepMs"], s.sweepStepMs); maybe(d["sweepTriangle"], s.sweepTriangle); maybe(d["sweepLog"], s.sweepLog);
    // A hop or sweep band given without a carrier frequency moves the carrier to its centre
    // (rf.apply() then re-centres both bands on the carrier: one frequency drives every mode)
    if (d["freq"].isNull()) {
      double f = s.freq;
      if (!d["hopStart"].isNull()) f = s.hopStart + (s.hopChannels / 2) * s.hopSpacing;
      else if (!d["sweepStart"].isNull() || !d["sweepStop"].isNull()) f = (s.sweepStart + s.sweepStop) / 2;
      if (f >= 35e6 && f <= 4.4e9) s.freq = f;
    }
    rf.apply(s);
    saveDirty = true; saveAt = millis();
  } else if (!strcmp(cmd, "locktest")) {
    auto* j = new LockJob{d["f1"] | 433.0e6, d["f2"] | 434.0e6, constrain(d["runs"] | 10, 2, 40)};
    lockBusy = true;
    xTaskCreatePinnedToCore(lockTask, "locktest", 4096, j, 4, nullptr, 1);
  }
  stateDirty = true;
}

void onWs(AsyncWebSocket*, AsyncWebSocketClient*, AwsEventType type, void* arg, uint8_t* data, size_t len) {
  if (type == WS_EVT_CONNECT) {
    stateDirty = true;
  } else if (type == WS_EVT_DATA) {
    auto* info = (AwsFrameInfo*)arg;
    if (info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT) {
      JsonDocument d;
      if (deserializeJson(d, data, len) == DeserializationError::Ok) handleCommand(d);
    }
  }
}

bool isCaptiveHost(AsyncWebServerRequest* r) {
  String h = r->host();
  return !(h == net.apIp().toString() || h.startsWith(HOSTNAME) || h == WiFi.localIP().toString());
}
void redirectHome(AsyncWebServerRequest* r) { r->redirect(String("http://") + net.apIp().toString() + "/"); }
}  // namespace

namespace WebUI {

void begin() {
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (net.apActive() && isCaptiveHost(r)) return redirectHome(r);
    sendStatic(r, "text/html", index_html);
  });
  server.on("/app.js", HTTP_GET, [](AsyncWebServerRequest* r) { sendStatic(r, "application/javascript", app_js); });
  server.on("/style.css", HTTP_GET, [](AsyncWebServerRequest* r) { sendStatic(r, "text/css", style_css); });
  for (const char* p : {"/generate_204", "/gen_204", "/hotspot-detect.html", "/library/test/success.html",
                        "/ncsi.txt", "/connecttest.txt", "/redirect", "/fwlink", "/canonical.html"})
    server.on(p, HTTP_ANY, [](AsyncWebServerRequest* r) { redirectHome(r); });

  // Everything at once for other programs (RF Analyzer's ADF Lab link): {"state":{...},"status":{...}}
  server.on("/api/rf", HTTP_GET, [](AsyncWebServerRequest* r) {
    String body = "{\"state\":" + stateJson() + ",\"status\":" + statusJson() + "}";
    AsyncWebServerResponse* res = r->beginResponse(200, "application/json", body);
    res->addHeader("Access-Control-Allow-Origin", "*");
    r->send(res);
  });
  server.on("/api/net", HTTP_GET, [](AsyncWebServerRequest* r) { r->send(200, "application/json", net.statusJson()); });
  server.on("/api/scan", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (r->hasParam("start")) net.startScan();
    r->send(200, "application/json", net.scanJson());
  });
  server.on("/api/connect", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!r->hasParam("ssid", true)) return r->send(400, "text/plain", "ssid missing");
    String pass = r->hasParam("pass", true) ? r->getParam("pass", true)->value() : "";
    net.connect(r->getParam("ssid", true)->value(), pass);
    r->send(200, "application/json", "{\"ok\":true}");
  });
  server.on("/api/forget", HTTP_POST, [](AsyncWebServerRequest* r) {
    r->send(200, "application/json", "{\"ok\":true}");
    Storage::clearWifi();
    rebootAt = true; rebootTime = millis() + 1000;
  });
  server.on("/api/hotspot", HTTP_POST, [](AsyncWebServerRequest* r) {
    net.forceHotspot();
    r->send(200, "application/json", "{\"ok\":true}");
  });
  server.on("/update", HTTP_POST,
    [](AsyncWebServerRequest* r) {
      bool ok = !Update.hasError();
      otaActive = false;
      r->send(200, "text/plain", ok ? "Update OK - rebooting" : "Update FAILED");
      if (ok) { rebootAt = true; rebootTime = millis() + 1500; }
    },
    [](AsyncWebServerRequest*, const String&, size_t index, uint8_t* data, size_t len, bool final) {
      if (index == 0) {
        otaActive = true;                     // stop broadcasts and any running mode during the upload
        RfState s = rf.state();
        if (s.mode != RfMode::Carrier) { s.mode = RfMode::Carrier; rf.apply(s); }
        Update.begin(UPDATE_SIZE_UNKNOWN);
      }
      if (Update.isRunning()) Update.write(data, len);
      if (final) Update.end(true);
    });
  server.onNotFound([](AsyncWebServerRequest* r) {
    if (net.apActive() && isCaptiveHost(r)) return redirectHome(r);
    r->send(404, "text/plain", "Not found");
  });

  ws.onEvent(onWs);
  server.addHandler(&ws);
  server.begin();
}

void loop() {
  static uint32_t lastStatus = 0, lastClean = 0;
  uint32_t now = millis();
  if (otaActive) return;               // leave the CPU and network to the upload
  if (stateDirty) { stateDirty = false; if (ws.count()) ws.textAll(stateJson()); }
  if (now - lastStatus > 250) { lastStatus = now; if (ws.count() && ws.availableForWriteAll()) ws.textAll(statusJson()); }
  if (now - lastClean > 2000) { lastClean = now; ws.cleanupClients(); }
  if (saveDirty && now - saveAt > 3000) { saveDirty = false; Storage::saveState(rf.state()); }
  if (rebootAt && (int32_t)(now - rebootTime) > 0) ESP.restart();
}

void markStateDirty() { stateDirty = true; }
int wsClients() { return ws.count(); }

}  // namespace WebUI
