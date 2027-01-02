# ADF Lab user manual

ADF Lab turns an ESP32 T-Display and an ADF4351 synthesiser board into a small RF
teaching transmitter (35 MHz – 4.4 GHz). You control it from a web page and watch
what it sends on a HackRF (or an RTL-SDR, below about 1.7 GHz) with RF Analyzer's
**LAB** mode, or measure it with its **SA** (spectrum analyser) mode.

```
 T-Display ── SPI ──► ADF4351 board ── coax ──► 30–40 dB attenuator ──► HackRF ── USB ──► PC: RF Analyzer
     ▲                                                                                       │
     └──────────── Wi-Fi: web page http://adflab.local  ◄──── /api/rf (optional link) ───────┘
```

Contents:
1. [Safety first](#1-safety-first)
2. [Getting connected](#2-getting-connected)
3. [The web page](#3-the-web-page)
4. [The T-Display screen and buttons](#4-the-t-display-screen-and-buttons)
5. [Watching it in RF Analyzer](#5-watching-it-in-rf-analyzer)
6. [Troubleshooting](#6-troubleshooting)
7. [Reference](#7-reference)

Wiring, building and a list of experiments are in the [README](../README.md).

---

## 1. Safety first

- The ADF4351 delivers up to **+5 dBm**. The HackRF's maximum input is **−5 dBm**.
  Always connect by coax through **30–40 dB of attenuation**. (The test bench used
  for these screenshots had 20 dB with the ADF set to −4 dBm, which gave about
  −36 dBFS on the HackRF.)
- Use only the two RF output sockets. **Never connect the third socket, MCLK, to a
  receiver.** It carries the reference clock, and *RF OFF* does not switch it off.
  Connecting it directly to a HackRF destroyed the HackRF's input amplifier.
- Never fit antennas. The output is a square wave full of harmonics, and most of
  the range is not licence-free.

## 2. Getting connected

**First start.** The board opens a hotspot called **ADFLab-XXXX** (password
**adflab123**) and shows a QR code on its screen. Join it with a phone or laptop
and the setup page opens by itself (captive portal). Choose **Control it from this
device** to stay on the hotspot, or **Connect ADF Lab to my Wi-Fi** to pick your
network and enter its password.

**On your own Wi-Fi.** The board remembers the network and starts on it next time.
Open **http://adflab.local** (or the IP address shown on the T-Display).

**Changing network.** On the page: *Settings → Change Wi-Fi*, *Turn hotspot on* or
*Forget Wi-Fi & restart*. On the board: hold the left button for the hotspot; hold it
while powering up to forget the saved network.

## 3. The web page

The header is the same on every tab:

| Item | Meaning |
|---|---|
| Wi-Fi … · adflab.local | how the board is connected |
| **locked** / **no lock** | the ADF4351's lock-detect pin. "no lock" flashes up briefly during sweeps and hops: every retune re-locks the PLL |
| **RF on · *mode*** / **RF off** | what is on the air now |
| **online** / **offline** | the page's connection to the board (it reconnects by itself) |

### One frequency for every mode

The **carrier frequency** on the Carrier tab drives everything:

- Morse and data are sent on it.
- The **hop channels** are centred on it, and the carrier is one of them.
- The **sweep** is centred on it.

Retuning the carrier moves the hop channels and the sweep with it, even while they
run. Setting a hop centre, or a sweep band on the Sweep tab, moves the carrier to the
middle of that band.

### Start and Stop

Every mode tab has a **Start** button and a **Stop** button:

- While a mode is on the air, its Start button turns **green** and says so
  ("● Beacon running", "● Sending", "● Hopping", "● Sweeping", "● Carrier on").
- **Stop** turns the RF output off. The settings stay as they are.
- Starting a mode always begins at the start: the first Morse character, the first
  bit of a frame, the first hop.

### Carrier

![Carrier tab](screenshots/web-carrier.jpg)

- The big figure is the frequency the PLL **actually** makes. The line underneath
  shows what you asked for, the error, and the PLL's smallest step at this frequency
  (here 763.1 Hz: 25 MHz ÷ 4095 ÷ 8).
- Type a frequency and press **Set** (or Enter), or use **−** / **+** with the chosen
  step. You can also scroll the mouse wheel over the big figure.
- **Output**: four power levels, −4 to +5 dBm. **RF ON/OFF** switches the output.
  **Plain carrier** stops any other mode and leaves an unmodulated carrier.

### Morse

![Morse tab](screenshots/web-morse.jpg)

A CW beacon. The text repeats with the chosen gap between repeats.

- Morse keys the ADF4351's power-down pin, so the PLL stays locked and the keying is
  clean. Listen with CW demodulation, or decode it with LAB → Morse.
- **Typing in the text box stops the beacon**; press **Enter** to start it again
  from the first character.
- Speed is 5–40 words per minute.

### Data

![Data tab](screenshots/web-data.jpg)

Framed data in four modulations: 2-FSK, 4-FSK, OOK and 4-ASK.

- Click a modulation to choose it. The payload becomes
  "*type* HELLO FROM ADF LAB", so the receiver shows which modulation it decoded.
  If data is being sent, it restarts with the new modulation; if stopped, it stays
  stopped.
- **Typing in the payload stops sending**; press **Enter** to start again.
- **Symbol rate**: up to 10 000 baud, but each FSK symbol is a PLL retune, so above a
  few hundred baud the symbols start to blur. That is the PLL's settling time,
  measured on the PLL lab tab.
- **Tone spacing** (FSK): the line under the settings shows the spacing the PLL can
  really make (whole PLL steps) and the approximate occupied bandwidth.
- **RF off between frames**: silence in the frame gap, so each frame is a burst.

The tab also explains when to choose each modulation:

![Data tab: which modulation and why](screenshots/web-data-help.jpg)

### Hopping

![Hopping tab](screenshots/web-hopping.jpg)

- Channels are centred on the carrier: with 12 channels at 100 kHz around 350 MHz
  they run from 349.4 to 350.5 MHz, and the carrier is channel 7. The line above the
  buttons shows the band as you edit.
- **Dwell** is the time on each channel. **Seed** fixes the pseudo-random order, so
  a receiver with the same seed could follow it.
- The chips show the hop order; the channel on the air now is highlighted. Each
  cycle uses a new shuffle.
- Tick *Mute till lock* on the PLL lab tab to blank the output while the PLL
  re-settles after each hop.

### Sweep

![Sweep tab](screenshots/web-sweep.jpg)

- Set the band as **centre and span** or as **start and stop**: the two pairs update
  each other as you type. The centre is the carrier frequency.
- **Steps** and **step time** set the speed. The line above the buttons shows the
  direction, the step size and the time per sweep.
- **Up and down** sweeps back and forth; **Logarithmic** spaces the steps by ratio.
  A start above the stop sweeps downwards.
- Short steps over a narrow span make a chirp, like LoRa's.

### PLL lab

The inside of the synthesiser, live.

![PLL lab: how the frequency is made](screenshots/web-pll.jpg)

**How this frequency is made** shows the chain from reference to output with the
actual numbers: PFD = REF × doubler ÷ R ÷ 2, VCO = (INT + FRAC/MOD) × PFD,
output = VCO ÷ divider. The tiles repeat the key values.

![PLL lab: reference, loop and output settings](screenshots/web-pll-loop.jpg)

**Reference and dividers** and **Loop and output behaviour** change the PLL itself.
Nothing changes until you press **Apply PLL settings**.

| Setting | What it does |
|---|---|
| Reference | on-board 25 MHz, or an external reference on the MCLK SMA (see the README) |
| Reference ×2 / ÷2, R counter | set the phase-detector frequency (PFD) |
| Modulus (MOD) | the fractional denominator: step = PFD ÷ MOD ÷ output divider |
| Charge pump | loop gain: low vs high shows the phase-noise "skirt" changing |
| Integer-N | whole multiples of the PFD only: no fractional spurs, coarse steps |
| Low-spur (dither) | spreads the fractional spurs into the noise |
| Mute till lock | output off until the PLL has locked |
| Fast VCO band select | shorter retune gap (on by default) |
| MUXOUT | what the MUX pin shows: lock detect, or the R or N divider output |

![PLL lab: lock-time test and registers](screenshots/web-pll-locktest.jpg)

**Lock-time test** jumps between *From* and *To* the chosen number of times and
times the lock-detect pin. The fields follow the carrier (carrier → carrier + 1 MHz)
until you edit them. On the bench a 1 MHz step re-locked in 46–67 µs, and it
lost lock every time: every retune re-runs the VCO band selection, however small the
step.

**Registers** shows the six 32-bit words written to the chip.

### Settings

![Settings tab](screenshots/web-settings.jpg)

- **Network**: current connection, and buttons to change it.
- **Firmware update**: choose a `firmware.bin` and press **Upload**. The button turns
  amber and shows the progress, then "Writing flash…". It ignores further clicks until
  it has finished, turns green while the board restarts, and goes back to normal when
  the page reconnects. If anything fails it turns red and you can try again. RF modes
  pause during the upload.
- The bottom line shows uptime, free memory and the number of symbols sent.

## 4. The T-Display screen and buttons

The screen has four pages: **Network** (with a Wi-Fi QR code in hotspot mode),
**RF**, **PLL** and **System**. The dots at the top show which page you are on.

| Button | Short press | Hold |
|---|---|---|
| Left | RF on / off | hotspot on (hold at power-up: forget Wi-Fi) |
| Right | next page | back to a plain carrier |

## 5. Watching it in RF Analyzer

Use the Windows version from
[richtoy/RFAnalyzer](https://github.com/richtoy/RFAnalyzer) (`windows/`). It is now
called **Etherlark**, as the pictures show. Choose the HackRF or the RTL-SDR (used in
the pictures), tune to the ADF Lab carrier frequency, and choose **LAB** mode.

### LAB mode

![RF Analyzer LAB mode decoding 4-FSK](screenshots/rfa-lab-4fsk.jpg)

- **Headline**: burst or idle, SNR, carrier offset, tone spacing, measured symbol
  rate, frames OK/bad and the frame error rate.
- **Modulation** buttons, symbol rate (or *auto*), trace length, and **trigger**
  (freeze the traces at the start of each burst).
- **Frequency vs time**: the FSK tones, with the decision levels (green) and
  thresholds (orange). The short spikes at each symbol change are the PLL re-locking.
- **Amplitude vs time**: the OOK/ASK levels, and the dips at each retune.
- **Eye diagram** and **symbol levels**: open, separate traces mean clean decisions.
- **Decoded frames**: payload text with a tick or cross for the CRC; hover for the
  bytes in hex.

### Link to ADF Lab

At the bottom of the LAB panel, tick **Link to ADF Lab** (host `adflab.local`).
RF Analyzer then reads the transmitter's settings once a second and shows them. It
also shows the frequency error between the HackRF and the ADF4351's PLL.

With **follow** ticked, it copies the modulation, symbol rate and frequency from the
transmitter, and counts how many decoded frames are identical to what was sent
("62 of 62 frames identical"). This needs the ADF Lab firmware with `/api/rf`.

### Morse

![RF Analyzer LAB mode decoding Morse](screenshots/rfa-lab-morse.jpg)

LAB → **Morse (CW)** decodes the beacon and estimates its speed.

### Measure tab (hopping and sweeps)

![RF Analyzer Measure tab tracking hops](screenshots/rfa-measure-hop.jpg)

The **Measure** tab, on the left, analyses the spectrum:

- the strongest signal (interpolated), the other peaks in dBc, the noise floor and SNR;
- the 99 % occupied bandwidth and the phase noise at 1 k/10 k/100 k/1 MHz offsets;
- **Max hold (1 s)** for steadier readings of bursts, hops and sweeps;
- **Peak frequency vs time**, which finds the hop channels, their spacing, the dwell
  time and the hop rate. With the link on, it confirms how many of ADF Lab's
  channels it has seen.

Time resolution is one spectrum frame, so dwell times under about 100 ms read long.

### SA mode (levels in dBm, close-in spectrum)

**SA** turns RF Analyzer into a spectrum analyser: type a centre and span, and it
chooses how to measure (a zoom FFT for narrow spans, a sweep for wide ones, power
against time in zero span). Its full description is in RF Analyzer's
[Windows README](https://github.com/richtoy/RFAnalyzer/blob/master/windows/README.md#sa-mode-spectrum-analyser).
With ADF Lab:

- **Output level in dBm**: send a carrier, put marker 1 on it (*Marker 1 → peak*), enter
  the ADF Lab power (−4 dBm by default) and the attenuation (20 dB on the test bench),
  and press *Calibrate on marker 1*. On the bench this gave −24.2 dBm on the marker and
  −24.3 dBm as channel power. The calibration holds only at the gain it was made at.
- **The PLL close up**: a 10 kHz span resolves the carrier to a few hertz (RBW 5.8 Hz
  on the RTL-SDR), and the marker's **Count** box reads its frequency to a few hertz.
- **Data and hopping**: max hold on trace 2 shows the whole FSK or hop band; a limit
  mask in dBc checks how much falls outside the channel.

## 6. Troubleshooting

| Symptom | What to try |
|---|---|
| Page shows **offline** | the board is restarting or out of range; the page reconnects by itself |
| **no lock** that stays | check the 5 V supply to the ADF board and the reference settings on the PLL lab tab; press *Plain carrier* |
| RF Analyzer: *HackRF not found* | another program (or a second RF Analyzer) has it open: close it, or replug the HackRF |
| LAB: no frames, or many bad ones | check the modulation and symbol rate match (or tick *follow*); keep 20–40 dB of attenuation so the HackRF isn't overloaded; look at the eye diagram |
| LAB: tone spacing differs from the setting | expected: the PLL can only make whole steps (see the Data tab's tone-spacing line) |
| Firmware upload fails | try again; RF modes pause during uploads, and the button stays red until you retry |
| Hops seem slower than the dwell setting | RF Analyzer measures once per spectrum frame; use longer dwells, or raise its frame rate |

## 7. Reference

### Frame format (Data tab)

```
AA AA AA AA | 2D D4 | len | payload (len bytes) | CRC-16
preamble      sync                                CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF)
                                                  over len + payload; all bytes MSB first
```

| Modulation | Symbols |
|---|---|
| 2-FSK | 0 → f − Δ/2, 1 → f + Δ/2 |
| 4-FSK | Gray dibits 00, 01, 11, 10 → f + (−3, −1, +1, +3) · Δ/2 |
| OOK | 1 → carrier on, 0 → off |
| 4-ASK | Gray dibits → −4, −1, +2, +5 dBm |

### HTTP and WebSocket interface

| Endpoint | Purpose |
|---|---|
| `GET /api/rf` | `{"state":{…},"status":{…}}`: all settings, the PLL solution and registers, the hop order, and live status (lock, current frequency, symbols sent, lock-test result). CORS `*`. |
| `GET /api/net`, `/api/scan`, `POST /api/connect`, `/api/forget`, `/api/hotspot` | Wi-Fi setup |
| `POST /update` | firmware upload (multipart, field `firmware`) |
| WebSocket `/ws` | the web page's live link: `{"cmd":"set", …fields…}`, `{"cmd":"get"}`, `{"cmd":"locktest","f1":…,"f2":…,"runs":…}`; the board sends `state` and `status` messages |

`set` accepts any of the `state.rf` fields from `/api/rf`, for example
`{"cmd":"set","mode":2,"dataMod":1,"rfOn":true}` to send 4-FSK. Modes: 0 carrier,
1 Morse, 2 data, 3 hopping, 4 sweep. Data modulations: 0 2-FSK, 1 4-FSK, 2 OOK,
3 4-ASK. A hop or sweep band sent without `freq` moves the carrier to its centre.
