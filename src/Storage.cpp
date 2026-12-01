/**
 * @file    Storage.cpp
 * @brief   NVS persistence (Preferences). Namespaces: "net" (Wi-Fi), "rf" (RfState blob).
 *          Keys are checked with isKey() first so a fresh device logs no NOT_FOUND errors.
 */
#include "Storage.h"
#include <Preferences.h>

namespace Storage {

bool loadWifi(String& ssid, String& pass) {
  Preferences p;
  if (!p.begin("net", false)) return false;
  ssid = p.isKey("ssid") ? p.getString("ssid", "") : "";
  pass = p.isKey("pass") ? p.getString("pass", "") : "";
  p.end();
  return ssid.length() > 0;
}

void saveWifi(const String& ssid, const String& pass) {
  Preferences p;
  p.begin("net", false);
  p.putString("ssid", ssid);
  p.putString("pass", pass);
  p.end();
}

void clearWifi() {
  Preferences p;
  p.begin("net", false);
  p.clear();
  p.end();
}

bool loadState(RfState& s) {
  Preferences p;
  if (!p.begin("rf", false)) return false;
  RfState tmp;
  bool ok = p.isKey("state") && p.getBytesLength("state") == sizeof(RfState) &&
            p.getBytes("state", &tmp, sizeof(RfState)) == sizeof(RfState) &&
            tmp.version == RfState().version;
  p.end();
  if (ok) s = tmp;
  return ok;
}

void saveState(const RfState& s) {
  Preferences p;
  if (!p.begin("rf", false)) return;
  p.putBytes("state", &s, sizeof(RfState));
  p.end();
}

}  // namespace Storage
