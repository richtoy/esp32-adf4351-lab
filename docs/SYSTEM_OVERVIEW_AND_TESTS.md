# ESP32 RF Lab: system overview and test report

*4 December 2026*

## What has been built

Two small ESP32 boards generate test signals, and a Windows PC with a software-defined radio (SDR) receives, decodes and measures them. Everything is controlled from a web browser over home Wi-Fi, and every radio mode has been tested on real hardware with two different receivers. The PC also decodes real Wi-Fi and Bluetooth traffic picked up by an antenna.

- **SigGen** generates audio-range waveforms (up to a few MHz) on a wire, and has its own small oscilloscope and spectrum display.
- **ADF Lab** is a radio transmitter for 35 MHz to 4.4 GHz. It sends steady carriers, Morse, framed data, frequency hopping and sweeps, so the receiving side has known signals to analyse.
- **RF Analyzer** is a PC program that receives through a HackRF or an RTL-SDR. Its LAB mode decodes ADF Lab's signals and checks every frame; it can also ask ADF Lab what it is sending and compare. WIFI and BT modes decode 2.4 and 5 GHz Wi-Fi and Bluetooth LE advertising with the HackRF, and SA mode turns either receiver into a spectrum analyser.

ADF Lab's signal travels by coaxial cable through an attenuator, not over the air. This keeps the bench signal from reaching anyone else and protects the receivers from overload. For Wi-Fi and Bluetooth the HackRF uses an antenna instead and only listens.

## How it fits together

![System diagram: browser, home Wi-Fi, SigGen, ADF Lab, Windows PC, attenuator, SDR receivers and over-the-air Wi-Fi and Bluetooth sources](system-diagram.png)

The browser and RF Analyzer talk to both boards over home Wi-Fi; the radio signal itself goes from ADF Lab through the attenuator to one SDR by cable, and the SDR streams raw samples to the PC over USB. Wi-Fi and Bluetooth signals reach the HackRF through its antenna; RF Analyzer only listens to them.

## The pieces

| Item | What it is | What it does here | Code |
| --- | --- | --- | --- |
| SigGen | LilyGO T-Display (ESP32 with a small colour screen) + AD9833 waveform chip + MCP41010 digital potentiometer | Sine, triangle and square waves at a set level on an SMA socket; built-in scope and FFT read the output back on GPIO32; web page at `siggen.local` | [richtoy/esp32-ad9833-siggen](https://github.com/richtoy/esp32-ad9833-siggen) |
| ADF Lab | A second T-Display + ADF4351 PLL synthesiser board (25 MHz reference, 5 V supply) | RF test transmitter: carrier, Morse, 2-FSK, 4-FSK, OOK, 4-ASK data frames, hopping, sweeps and a PLL teaching page; web page at `adflab.local`; reports its settings at `/api/rf` | [richtoy/esp32-adf4351-lab](https://github.com/richtoy/esp32-adf4351-lab) |
| Attenuator | 20 dB step attenuator (1 dB steps) in the coax | Cuts ADF Lab's −4 dBm output to a safe level; the HackRF is damaged above −5 dBm | — |
| HackRF One | Wideband SDR, 1 MHz–6 GHz, USB | Main receiver; covers all of ADF Lab's range, and Wi-Fi and Bluetooth at 2.4 and 5 GHz through an antenna | — |
| Antennas | A 2.4 GHz and a 5 GHz antenna for the HackRF, used one at a time | Wi-Fi and Bluetooth reception; each is about 13–14 dB better than the other in its own band | — |
| RTL-SDR | Low-cost SDR dongle (RTL2832U + R828D tuner), USB | Second receiver up to about 1.7 GHz; decodes all LAB modes and runs SA mode | — |
| RF Analyzer | Windows program in Rust (egui), a port of the Android RF Analyzer | Spectrum, waterfall and demodulators, plus LAB, WIFI, BT and SA modes, the Measure tab and the ADF Lab link | [richtoy/RFAnalyzer](https://github.com/richtoy/RFAnalyzer) |
| Browser | Any phone or PC browser | Controls both ESP32 boards; no app needed | — |

## Data flows and protocols

| Link | From → to | Medium | Protocol | Carries |
| --- | --- | --- | --- | --- |
| Control page | Browser ↔ SigGen / ADF Lab | Wi-Fi | HTTP (page and settings), WebSocket (live status, scope frames) | Settings in, status and readings out |
| Name lookup | Browser, PC → boards | Wi-Fi | mDNS (`siggen.local`, `adflab.local`) | Finds each board without knowing its IP address |
| Firmware update | Browser → board | Wi-Fi | HTTP upload (OTA) | New firmware `.bin`; ADF Lab turns RF off first |
| Hotspot fallback | Browser ↔ board | Wi-Fi (board's own access point) | Same as above, at 192.168.4.1 | Setup when no home Wi-Fi is configured |
| ADF Lab link | RF Analyzer → ADF Lab | Wi-Fi via the PC | HTTP GET `/api/rf`, JSON | What ADF Lab is sending: mode, frequency, baud, text |
| Chip control | ESP32 → AD9833 / MCP41010 / ADF4351 | Wires | SPI-style 3-wire serial (clock, data, latch) | Register writes: frequency, waveform, level, PLL settings |
| Keying and status | ESP32 ↔ ADF4351 | Wires | Logic levels | PDR keys the output on/off; LD reports lock; MUXOUT for counting |
| RF signal | ADF4351 → SDR | Coax + 20 dB attenuator | Radio signal (FSK, OOK, ASK, Morse, carrier) | The test signal itself |
| Over-the-air radio | Wi-Fi access points and devices, Bluetooth LE advertisers → HackRF | Radio at 2.4 and 5 GHz, antenna | 802.11b/a/g/n/ac/ax frames, BLE advertising packets | Packets RF Analyzer decodes; nothing is sent back |
| IQ samples | SDR → PC | USB 2.0 | libhackrf / librtlsdr | 2–20 million samples a second of raw radio data |
| Waveform out | SigGen → scope input / bench | Wire (SMA) | Analog | Audio-range test waveform |
| Power and first flash | PC → ESP32 boards | USB | USB serial | 5 V power; firmware before OTA works |

Every data frame ADF Lab sends has the same layout: preamble `AA AA AA AA`, sync word `2D D4`, a length byte, the text, and a CRC-16 checksum. RF Analyzer counts a frame as good only when its checksum matches.

## How it was tested

Testing ran from 29 November to 4 December 2026 on the real hardware, in three layers: unit tests in software, bench measurements of the ADF4351, and end-to-end decoding and measurement through each receiver.

**Bench setup**

- ADF Lab output at −4 dBm → coax → 20 dB attenuator → HackRF (later the RTL-SDR) → USB → PC running RF Analyzer.
- Test frequency 350 MHz for most runs; data at 100 baud with 5 kHz FSK shift; payload "&lt;type&gt; HELLO FROM ADF LAB".
- RF Analyzer in LAB mode with the ADF Lab link and Follow on, so the receiver copies the transmitter's settings and checks the decoded text against what was sent.
- HackRF: 20 dB attenuator, carrier about −36 dBFS, 20–25 dB above the noise in a 40 kHz channel.
- RTL-SDR: 2.048 MS/s, AGC off, manual gain 14.4 dB, frequency correction 5 ppm.
- Wi-Fi and Bluetooth: HackRF at 20 MS/s with an antenna instead of the coax, VGA 30 dB; real recordings replayed in the unit tests.
- SA mode: the ADF Lab carrier at 350 MHz, −4 dBm through the 20 dB attenuator (−24 dBm at the receiver), as a known reference.

**What was checked**

1. Each ADF Lab mode, started from the web page, with its decode in RF Analyzer: frames good and bad, measured baud, tone spacing, carrier offset.
2. ADF4351 behaviour: lock detect, lock time after a frequency change (slow and fast band select), MUXOUT counting.
3. Hopping and sweeps measured on the Measure tab: channels found, spacing, step size.
4. Web page behaviour: Start/Stop states, typing to stop and Enter to restart, OTA upload feedback, the carrier, hop band and sweep staying in step.
5. Software tests in RF Analyzer: synthetic signals for every modulation, a model of the PLL glitch at each symbol, switching modulation mid-run, and replay of a real IQ recording.
6. Wi-Fi and Bluetooth decoding on the home network and nearby devices: networks, beacons, devices, checksums and channel occupancy at 2.4 and 5 GHz, with both antennas.
7. SA mode against the known carrier on both receivers: calibration, marker and channel-power readings, zoom FFT, sweeps, zero span, traces, counter and limit mask.

## Results

Every ADF Lab mode decoded correctly on both receivers. After the timing fix, 4-FSK ran 130+ frames with none bad, and since then the worst run on either receiver was one bad frame in 19 (4-ASK on the RTL-SDR).

**Decoding through each receiver** (frames good / bad)

| Test | HackRF One | RTL-SDR |
| --- | --- | --- |
| 2-FSK data | Decoded; link check "62 of 62 identical" | 10 / 0; tone spacing 4.58 kHz |
| 4-FSK data | 71 / 0 and 61 / 0; 130+ / 0 after the timing fix | 19 / 0 |
| OOK data | 5 / 0 | 13 / 0 |
| 4-ASK data | 39 / 2 (before the timing fix) | 18 / 1 |
| Morse | "VVV DE ADFLAB" at 15 WPM | "CQ CQ DE ADFLAB" at 18 WPM |
| Hopping | 12 of 12 channels, 99.97 kHz spacing | 11 channels, 99.97 kHz spacing |
| Sweep | 10 kHz steps measured as 9.93 kHz | Not tested |
| Carrier offset | — | +1.76 kHz at 350 MHz (≈ +5 ppm), corrected in settings |

**ADF4351 hardware**

| Check | Result |
| --- | --- |
| All modes and lock detect | Working |
| Lock time, slow band select | About 154 µs |
| Lock time, fast band select | 51 µs small steps, 97–107 µs large steps; now the default |
| Frequency step at 350 MHz | 763 Hz (VCO 2800 MHz ÷8, PFD 25 MHz, MOD 4095) |
| 2-FSK tone spacing | 4.58 kHz instead of 5 kHz, because the PLL can only land on its own steps |
| MUXOUT R-divider count | 999.86 kHz at R = 25 (correct) |
| MUXOUT N-divider count | Pulses too short for the ESP32 to count |
| Register maths | Matches the datasheet example (2112.6 MHz from 10 MHz, INT 422, FRAC 26) |

On the RTL-SDR the hop tracker found 11 of the 12 channels; the cause was not investigated, and the spacing matched exactly. Every FSK symbol change shows a short re-lock spike in the frequency trace, which is expected: the ADF4351 relocks on every frequency write.

**SigGen** has run on its board since 30 November with the web page, scope and FFT in use. One fault was found: the scope read frequencies about 3% low. It is fixed in the code and needs a reflash; no formal test table was kept for SigGen.

## Wi-Fi and Bluetooth results

With the HackRF at 20 MS/s, RF Analyzer finds and decodes the home router, the neighbours' networks and nearby Bluetooth devices from their over-the-air packets, with no connection to any of them. Network names and device addresses are left out of this report.

| Test | Result |
| --- | --- |
| 2.4 GHz router (channel 6) | Found with its security (WPA2) and beacon interval: 102 ms announced, 100 ms measured; a second access point of the same network seen |
| 802.11b beacon decode | 80–85 % of beacons pass the checksum; the rest overlap other transmissions |
| OFDM (802.11a/g/n/ac/ax) | About 190 frames/s decoded on channel 6; a neighbour's network found from its OFDM beacons; generations recognised by their preambles |
| Channel scan, 2.4 GHz | All 13 channels measured; 3, 4 and 6 busiest at about 10–15 % |
| 5 GHz router (channel 100) | Two access points found; about 8 in 10 beacons decoded with the 5 GHz antenna |
| Bluetooth LE advertising | 11 devices in under a minute, about 30 packets/s, 75–80 % passing the CRC |

**Antennas** (both vertical, same receiver settings): the original antenna gives −10 dBFS on the 2.4 GHz router but only −30 dBFS at 5 GHz (1 in 10 beacons decoded); the 5 GHz antenna gives −24 dBFS at 2.4 GHz and −17 dBFS at 5 GHz (8 in 10). For 5 GHz: RF amplifier on, LNA 32 dB, VGA 30 dB, detector threshold 5 dB.

## Spectrum analyser results

SA mode works like a bench analyser: set centre and span, and it chooses how to measure. Narrow spans are decimated before the FFT (zoom FFT); wide spans are swept by retuning; zero span shows power against time. It adds RBW/VBW, detectors, three traces with T1 − T2, four markers with a frequency counter, dBm calibration, channel power and ACPR, and a limit line or mask. All tests used the ADF Lab carrier at 350 MHz, −4 dBm through the 20 dB attenuator, so −24 dBm at the receiver.

| Test | RTL-SDR (R828D, gain 15.7 dB) | HackRF (amp off, LNA 32, VGA 30) |
| --- | --- | --- |
| Calibration offset (dBFS → dBm) | +26.6 dB | +17.8 dB |
| Carrier after calibration | −24.2 dBm on a marker, −24.3 dBm channel power in 25 kHz | −24 dBm in zero span |
| 10 kHz span | Zoom FFT, RBW 5.8 Hz; noise floor −100 dBFS instead of −80 dBFS full band | Zoom FFT at 2 MS/s (automatic rate), 10 % CPU |
| 100 MHz sweep | 3.1 s (56 segments, before the DC fix) | 0.32 s (14 segments at 20 MS/s) |
| Zero span, 20 ms trace | Steady carrier with occasional 1 ms dips | Steady carrier, no dips |
| Frequency counter, 100 kHz span (30.5 Hz bins) | — | Two successive reads 3.7 Hz apart |

The problems these tests found are in the table under Problems found and fixed. The zero-span dips appear only on the RTL-SDR, so they come from its USB link, not the analyser. The HackRF shows its own clock spurs, strongest at 20 MS/s: 320 MHz (16 × 20 MHz) reads −17 dBm there but −35 dBm at 6 MS/s.

## Problems found and fixed

Testing on the hardware turned up 21 problems; all are fixed and retested except two: the crash fix has not been retried live, and SigGen still needs its reflash.

| Problem seen | Cause | Fix |
| --- | --- | --- |
| RTL-SDR decoded 0 frames although the spectrum looked fine | RF Analyzer's simple read loop dropped samples between reads, breaking symbol timing | Switched to buffered `read_async` with 12 buffers (PR #10) |
| RTL-SDR signal at −1 dBFS and spread across the band | Tuner gain 42 dB overloaded the dongle | Gain set to 14.4 dB, AGC off; attenuator unchanged |
| About 25% of 4-FSK frames bad | ESP32 RF task at low priority: up to 4.5 ms symbol jitter and lost symbols | Task priority 19 on its own core, every timer tick taken; 0 bad in 130+ frames |
| Measured baud shown as about 610 Bd at 100 Bd | The ADF4351 re-lock spike at each symbol looked like extra edges | New baud estimator that tolerates the spikes |
| Tone spacing read low | Averaging included unkeyed and transition samples | Median per level, keyed symbols only |
| OOK stopped decoding after switching from FSK | An old running average carried over | Counters and averages cleared on every switch |
| Buttons on the Measure tab often ignored | The panel changed width every frame | Fixed-format rows and scrolling panels |
| Carrier, first hop channel and sweep band disagreed | Each mode kept its own frequencies | One frequency drives every mode: hop band and sweep centred on the carrier |
| LAB, Record and the menu cut off the top bar | Controls too large for the window | Compact top bar (PR #11), with WIFI and BT placeholders |
| SigGen scope read about 3% low | Rate estimate missed the last sample block | Fixed in code; board needs a reflash |
| WIFI showed the channel 99 % busy at low HackRF gain | 8-bit quantisation flicker counted as packets | Noise floor clamped at the 8-bit level (−50 dBFS) |
| Wi-Fi decoder fell behind (133–150 % load) | Long bursts resampled in full before the DSSS check | Acquisition on the first 1500 samples only |
| Bluetooth CRC errors counted several times per packet | Each packet decoded at several sampling phases | Best eye first, one result per packet |
| FM radio overloaded after leaving WIFI or BT | The HackRF stayed at 20 MS/s | Falls back to 2.048 MS/s |
| 5 GHz router beacons missed | Signal about 6 dB above the noise, under the 8 dB threshold | Threshold 5 dB (default now 6 dB) and the 5 GHz antenna |
| ADF Lab carrier missing from an SA sweep | A segment centred on it; the DC-spike interpolation erased it | Segments tuned with DC just beside them |
| 75–135 % CPU and dropped samples on a 20 kHz span (HackRF) | Every sample filtered down from 20 MS/s | Sample rate follows the span; a full-rate FFT where it reaches the RBW |
| Marker frequencies half a bin high | The view placed each bin half a bin too far up | Fixed; caught by the frequency counter's unit test |
| Zero span took 507 ms for a 20 ms trace | Filter output rate set by the RBW alone | Rate also set by the trace time, with a separate RBW filter |
| Min hold dropped to −90 dB over part of a sweep | Unfinished sweep frames still held empty bins | Min hold and average use complete sweeps only |
| RF Analyzer crashed when a side panel was dragged across the spectrum | The plot area came out inverted and a range check panicked | The view skips drawing when too small; not yet retried live |

The first OTA upload to ADF Lab also failed while RF was running. ADF Lab now turns RF off before an upload, and the Upload button shows progress and ignores repeat clicks.

## Limits and next steps

- **Receivers:** the RTL-SDR stops at about 1.7 GHz and sees at most about 1.8 MHz per tuning (2.4 MS/s), so fast wide sweeps and anything at 2.4 or 5 GHz need the HackRF.
- **Hop dwell:** the Measure tab can only time hops as finely as its spectrum refresh rate.
- **Not yet tested:** a formal test run of SigGen after its reflash; ADF Lab's sweep mode on the RTL-SDR; whether the extra USB buffers stop the RTL-SDR's zero-span dips; DAB+ with the new powered antenna on the RTL-SDR (scan stopped at channel 10C).
- **Possible next steps:** decode the 802.11n/ac signal fields for their real data rates; follow Bluetooth LE data-channel hopping; fast full-range sweeps using the HackRF's built-in sweep mode (SA sweeps now retune step by step, about 300 MHz/s).

Full build and wiring detail is in the [README](../README.md) and the [user manual](USER_MANUAL.md); RF Analyzer's LAB, Measure, WIFI, BT and SA features are described in its [Windows README](https://github.com/richtoy/RFAnalyzer/blob/master/windows/README.md).
