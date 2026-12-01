/**
 * @file    config.h
 * @brief   Pin map and build-time settings for ADF Lab.
 *
 * The ADF4351 board's 2x5 header: PDR, LD, MUX, CLK, DAT, LE, GND, CE, 3V3, GND.
 * Pins are chosen so this board and the SigGen AD9833 module could later share
 * one T-Display: CLK/DAT are the same lines SigGen uses (26/25); LE, CE and PDR
 * use pins SigGen leaves free.
 */
#pragma once

// ---------------------------------------------------------------------------
//  ADF4351 board header
// ---------------------------------------------------------------------------
#define PIN_ADF_CLK   26   ///< CLK  - SPI clock (data latched on rising edge)
#define PIN_ADF_DAT   25   ///< DAT  - SPI data, MSB first
#define PIN_ADF_LE    21   ///< LE   - load enable: low while shifting, rising edge latches the register
#define PIN_ADF_CE    22   ///< CE   - chip enable (high = on)
#define PIN_ADF_PDR   13   ///< PDR  - PDBRF, RF output stage on (high) / off (low); fast keying
#define PIN_ADF_LD    36   ///< LD   - digital lock detect (input-only pin)
#define PIN_ADF_MUX   38   ///< MUX  - MUXOUT: lock detect or R/N divider output (input-only pin)

// ---------------------------------------------------------------------------
//  T-Display on-board
// ---------------------------------------------------------------------------
#define PIN_BTN_A     0    ///< Left button (also BOOT), active low
#define PIN_BTN_B     35   ///< Right button, active low, external pull-up

// ---------------------------------------------------------------------------
//  RF defaults
// ---------------------------------------------------------------------------
#define ADF_REF_ONBOARD_HZ  25000000.0   ///< On-board reference oscillator
#define ADF_SPI_HZ          10000000     ///< ADF4351 allows 20 MHz; 10 MHz is plenty

// ---------------------------------------------------------------------------
//  Network (same behaviour as SigGen, different names)
// ---------------------------------------------------------------------------
#define HOSTNAME          "adflab"        ///< mDNS name -> http://adflab.local
#define AP_SSID_PREFIX    "ADFLab-"       ///< Hotspot SSID = prefix + last 4 hex digits of the MAC
#define AP_PASSWORD       "adflab123"     ///< Hotspot WPA2 password (minimum 8 characters)
#define STA_CONNECT_TIMEOUT_MS 15000      ///< Give up on the saved network after this long at boot
#define AP_DROP_DELAY_MS       30000      ///< Keep the hotspot up this long after joining Wi-Fi
