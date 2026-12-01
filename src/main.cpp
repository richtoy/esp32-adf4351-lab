/**
 * @file    main.cpp
 * @brief   ADF Lab entry point: ESP32 T-Display driving an ADF4351 synthesiser board.
 *
 * Boot: display, then the RF engine (restores settings but always starts as a
 * plain carrier), then Wi-Fi and the web server. Hold the left button for 3 s
 * at power-up to forget the saved Wi-Fi network.
 */
#include <Arduino.h>
#include "config.h"
#include "State.h"
#include "Storage.h"
#include "RfEngine.h"
#include "NetManager.h"
#include "WebUI.h"
#include "Display.h"

void setup() {
  Serial.begin(115200);
  Display::begin();

  bool forceAp = false;
  pinMode(PIN_BTN_A, INPUT_PULLUP);
  if (digitalRead(PIN_BTN_A) == LOW) {
    Display::showBootMessage("Keep holding...", "to forget Wi-Fi");
    uint32_t t0 = millis();
    while (digitalRead(PIN_BTN_A) == LOW && millis() - t0 < 3000) delay(10);
    if (millis() - t0 >= 3000) {
      Storage::clearWifi();
      forceAp = true;
      Display::showBootMessage("Wi-Fi forgotten", "starting hotspot");
      while (digitalRead(PIN_BTN_A) == LOW) delay(10);
    }
  } else {
    Display::showBootMessage("ADF Lab", "starting...");
  }

  rf.begin();
  RfState s;
  Storage::loadState(s);
  s.mode = RfMode::Carrier;          // never resume keying/hopping by surprise
  rf.apply(s);

  net.begin(forceAp);
  WebUI::begin();
  Serial.printf("ADF Lab ready. Hotspot %s / %s\n", net.apSsid().c_str(), AP_PASSWORD);
}

void loop() {
  net.loop();
  WebUI::loop();
  Display::loop();
  delay(5);
}
