/**
 * @file    Storage.h
 * @brief   NVS persistence: Wi-Fi credentials and the autosaved RfState.
 */
#pragma once
#include <Arduino.h>
#include "State.h"

namespace Storage {
bool loadWifi(String& ssid, String& pass);
void saveWifi(const String& ssid, const String& pass);
void clearWifi();
bool loadState(RfState& s);         ///< false if nothing saved or the layout version differs
void saveState(const RfState& s);
}  // namespace Storage
