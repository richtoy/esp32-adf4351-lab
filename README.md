# ADF Lab — ESP32 T-Display + ADF4351 RF teaching bench

A LilyGO/TTGO T-Display drives an ADF4351 synthesiser board (35 MHz – 4.4 GHz)
and turns it into an RF teaching transmitter. You control it from a web page,
and watch the result on a HackRF or an RTL-SDR with RF Analyzer.

What it can do:
- **Carrier**: any frequency 35 MHz – 4.4 GHz, four power levels. The page shows
  the requested frequency, what the PLL actually produces, and the error.
- **Morse beacon**: CW keyed on the PDR pin. The PLL stays locked, so the keying
  is clean.
- **Framed data**: 2-FSK, 4-FSK, OOK or 4-ASK, with a preamble, sync word,
  length and CRC (format below).
- **Frequency hopping**: up to 64 channels in a seeded pseudo-random order.
- **Stepped sweeps and chirps**: linear or log, saw-tooth or triangle.
- **PLL lab**: reference, doubler, R counter, modulus, charge pump, integer-N vs
  fractional-N, low-spur mode, mute-till-lock, fast VCO band select and MUXOUT. It shows the full
  INT/FRAC/MOD maths and all six registers live, and includes a **lock-time test**
  timed from the LD pin.

**[User manual with screenshots →](docs/USER_MANUAL.md)**

**[System overview and test report →](docs/SYSTEM_OVERVIEW_AND_TESTS.md)**: how the boards, PC and SDRs connect, and every test result.

![ADF Lab web page: Data tab](docs/screenshots/web-data.jpg)

It uses the same Wi-Fi setup as SigGen: a hotspot with captive portal, or it joins
your network as **http://adflab.local**.

Status: tested on hardware with a HackRF and an RTL-SDR in RF Analyzer's LAB and SA modes (December 2026).
Every mode works; 2-FSK, 4-FSK, OOK, 4-ASK frames and Morse decode cleanly.

## Using the web page

- **One frequency drives every mode.** Morse and data are sent on the carrier
  frequency; the hop channels and the sweep are centred on it (the carrier is hop
  channel N/2 + 1 of N). Retuning the carrier, even while hopping or sweeping,
  moves the band; setting a hop centre or a sweep band (centre + span, or start +
  stop) moves the carrier to its middle.
- Each tab's **Start** button turns green ("● Sending", "● Hopping"…) while that
  mode is on the air. **Stop** turns the RF off.
- **Data:** clicking 2-FSK / 4-FSK / OOK / 4-ASK sets the payload to
  "<type> HELLO FROM ADF LAB", so the receiver shows which modulation it decoded.
  If data is being sent it restarts with the new modulation; if stopped it stays
  stopped. The tab explains when to choose each modulation.
- **Morse and Data:** typing in the text box stops the transmission; press
  **Enter** to start again from the first character.
- **Firmware update:** the Upload button shows progress, ignores further clicks
  until the update is finished, and turns green until the board is back online.

## RF Analyzer link

`GET http://adflab.local/api/rf` returns the transmitter's settings, PLL solution
and live status as JSON. RF Analyzer's LAB mode (Windows version in
[richtoy/RFAnalyzer](https://github.com/richtoy/RFAnalyzer), `windows/`) polls it
to follow the transmitter and to check each decoded frame against what was sent.

## ⚠ Protect the HackRF

The ADF4351 puts out up to +5 dBm, and **the HackRF's maximum input is −5 dBm**.
Always connect by coax through **30–40 dB of fixed attenuation**, and never use
antennas. That also keeps you legal: the output is a square-ish wave full of
harmonics.

Use only the two RF output sockets. **Never connect the third socket, MCLK, to a
receiver**: it belongs to the reference clock, not to the RF output, and the
power setting and RF OFF have no effect on it. Connecting the third socket
directly to a HackRF destroyed its input amplifier.

## Wiring

The ADF4351 board's 2×5 box header: PDR, LD, MUX, CLK, DAT, LE, GND, CE, 3V3, GND.
Dupont female jumpers push straight onto it.

| ADF board | T-Display | Header side | Purpose |
|---|---|---|---|
| CLK | GPIO 26 | right | SPI clock |
| DAT | GPIO 25 | right | SPI data |
| LE | GPIO 21 | left | latch (rising edge loads a register) |
| CE | GPIO 22 | left | chip enable |
| PDR | GPIO 13 | left | RF output on/off (Morse, OOK) |
| LD | GPIO 36 | right | lock detect (input-only pin) |
| MUX | GPIO 38 | right | MUXOUT (input-only pin) |
| GND, GND | GND | either | |
| 3V3 | **leave unconnected** | | the board makes its own 3.3 V |
| 5 V DC jack | T-Display **5V** pin | right | one USB cable powers both |

The ADF4351 draws well over 100 mA, so it runs from its own regulator off the 5 V
jack, not from the T-Display's 3.3 V. The 5V pin is only live on USB power.

Pins 25/26 are the same lines SigGen uses, and LE/CE/PDR/LD/MUX avoid SigGen's
pins, so the two boards could later share one T-Display.

## Reference options

- **On-board 25 MHz** (default).
- **External reference on the MCLK SMA**, for example SigGen's AD9833 at about
  10 MHz, square wave, 1–2 Vpp. Lift the 0 Ω link to the on-board oscillator,
  keep the MCLK link fitted, then choose *External* on the PLL lab tab and enter
  the frequency. Refit the link to go back. The PLL multiplies everything about
  the reference by N, including SigGen's FSK and PSK, and its noise
  (+20·log₁₀N dB).

## Build & flash

Same as SigGen: VS Code + PlatformIO, then **Upload**. The pinned core is
arduino-esp32 3.3.13 (core 4.0 breaks TFT_eSPI). After the first flash you can
update over Wi-Fi from **Settings → Firmware update**.

First boot: hotspot **ADFLab-XXXX**, password **adflab123**, or scan the QR code
on the screen.

**Buttons:**
- Left: short press = RF on/off; hold = hotspot on; hold at power-up = forget Wi-Fi.
- Right: short press = next screen (Network / RF / PLL / System); hold = back to a
  plain carrier.

## Frame format (data modes)

```
AA AA AA AA | 2D D4 | len | payload (len bytes) | CRC-16
preamble      sync                                 CCITT-FALSE: poly 0x1021, init 0xFFFF,
                                                   over len + payload, sent MSB first
```

All bytes are sent MSB first.

| Mode | Symbol mapping |
|---|---|
| 2-FSK | 0 → f − Δ/2, 1 → f + Δ/2 |
| 4-FSK | Gray dibits 00, 01, 11, 10 → f + (−3, −1, +1, +3)·Δ/2 |
| OOK | 1 → carrier on, 0 → off (PDR pin) |
| 4-ASK | Gray dibits → −4, −1, +2, +5 dBm (one R4 write per symbol) |

Between frames the RF is off for the frame gap, unless you untick that option.

## Experiments to try

1. **Resolution.** At 433.92 MHz the step is 763 Hz (25 MHz PFD ÷ 4095 ÷ 8), so
   the PLL lands 177 Hz off. Change MOD or R and watch the step and error change.
2. **Harmonics.** Look at 3× and 5× the carrier frequency. A different output
   divider gives a different harmonic pattern.
3. **Spurs.** Switch between integer-N and fractional-N. Then tune slowly past a
   multiple of the 25 MHz PFD and watch the integer-boundary spurs walk in.
4. **Phase noise.** Set the charge pump to its minimum, then maximum. Compare the
   "skirt" around the carrier, and try low-spur (dither) mode.
5. **Settling.** Run the lock-time test for a 1 MHz step and for a 100 MHz step.
   Every R0 write re-runs VCO band selection, so even a tiny step loses lock
   (measured: about 154 µs normally, 51–107 µs with fast band select). Each FSK
   symbol therefore shows a short glitch in RF Analyzer's frequency trace. Raise
   the baud rate until the symbols smear.
6. **Hopping.** Watch the hops on the waterfall, then tick *Mute till lock* to
   hide the re-settling transients.
7. **Phase-detector inputs.** Set R to 25 (1 MHz PFD) and MUXOUT to *R counter*:
   it counts about 1 MHz (measured 999.86 kHz). *N divider* output disturbs the
   loop at low PFD and its pulses are too short for the ESP32 to count.
8. **Bandwidth.** Compare OOK and FSK at the same baud rate, and work out Carson's
   rule from the page's estimate.

## Code map

| File | Role |
|---|---|
| `include/config.h` | Pins, network names |
| `include/State.h` | All settings (`RfState`), autosaved |
| `src/ADF4351.*` | Register maths and SPI (signal chain in the header comment) |
| `src/RfEngine.*` | Modes, timing, lock-time test, MUXOUT counter. The symbol task runs at high priority on core 1 and never drops a timer tick: at low priority, Wi-Fi activity caused up to 4.5 ms of symbol jitter and lost symbols |
| `src/NetManager.*` | Wi-Fi / hotspot / captive portal (from SigGen) |
| `src/WebUI.*` | HTTP + WebSocket protocol, `/api/rf`, OTA |
| `src/Display.*` | T-Display screens and buttons |
| `web/` | Browser UI (embedded at build time) |

## Licence

MIT — see [LICENSE](LICENSE).
