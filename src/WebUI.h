/**
 * @file    WebUI.h
 * @brief   Web server, captive-portal redirects, Wi-Fi setup API, WebSocket
 *          control, lock-time test task and OTA updates.
 */
#pragma once
#include <Arduino.h>

namespace WebUI {
void begin();                ///< Register routes and start the server
void loop();                 ///< Broadcasts, clean-up, autosave; call from loop()
void markStateDirty();       ///< Broadcast the full state soon
int  wsClients();            ///< Connected WebSocket clients
}
