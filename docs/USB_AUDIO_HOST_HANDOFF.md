# USB Audio Host Handoff — STM32H723 + Shure MV6/MV88

**Date:** 2026-12-01
**State at handoff:** MV6 fully working (enumerate → UAC2 stream → LED follows voice). MV88 enumerates and streams but decodes as zeros (unresolved). Everything else documented below.

This document is written so that a future engineer/agent can reproduce, verify, and extend this work **without** re-doing the schematic archaeology, and without assuming any of the mistakes below are already fixed.

---

## 1. What the system does right now (verified on hardware, 2026-12-01)

```
Shure MV6 --USB-C--> STM32H723 (USB1_OTG_HS, embedded FS PHY, full-speed host)
                     TinyUSB host stack
                       -> UAC2 enumeration (48 kHz, mono, 24-bit-in-32-bit)
                       -> isochronous IN EP 0x82, 196-byte packets every 1 ms
                       -> PCM decode (top 16 bits of each 32-bit slot)
                       -> peak-amplitude detector (10 ms window, hysteresis, hold)
                       -> onboard blue LED (PG7, ACTIVE-LOW)
```

Verified behaviors:

- Board powers from the bench supply on the 5V header; the mic is powered by the board through the USB-C port.
- Quiet room: LED off. Speech: LED on. Clap: brief flash. Stop talking: off in ~100 ms.
- **Pressing the mic's own mute button turns the LED off** — this is the proof that the LED follows decoded sample content, not packet arrival (packets continue while muted; samples become zero).
- Status/telemetry is printed on USART1 TX (PA9) at 115200 8N1, readable through an Arduino-UNO-as-serial-bridge or any USB-serial adapter.

Measured stream facts (from the live UART status line):

- Enumeration: `mnt=1`, audio mount `amnt=1`, configure `ok=1`, `stage=8` (streaming).
- `pk` (capture packets) advances at 1000/s. `hfnum` (SOF frame counter) advances at exactly 1000/s.
- Quiet-room windowed peak: ~400–1400 (of 32768 full scale). Speech/claps: ~20000–32767. Thresholds are set at ON=3000 / OFF=1800.

---

## 2. Hardware facts (FK723M1-ZGT6 V1.0) — all verified, do not re-derive

Vendor: FANKE Technology. Schematic: `docs/vendor/FK723M1-ZGT6-schematic.pdf`
(sourced from github.com/stevenjingci/STM32H7, "FK723M1-ZGT6 原理图.pdf"; Zephyr also
documents this board under `boards/fanke/fk723m1_zgt6`).
Rendered page images and crops are in `docs/vendor/` (see section 9 for the tools that made them).

### USB-C port (designator USB1)

- **D+/D−**: connector A6/A7/B6/B7 → ESD arrays D2/D3 → nets `USB00N`/`USB00P` → **PA11 (D−) / PA12 (D+)**.
- **CC1 (A5) → R13 = 5.1 kΩ → GND; CC2 (B5) → R14 = 5.1 kΩ → GND.** The port is wired as a USB-C *device* (Rd pull-downs).
- **VBUS pins (A4/B4/A9/B9) → net labeled `3.3V VBUS`**, i.e. tied to the board's **3.3 V rail**, not 5 V.
  - This was confirmed empirically: the Shure mics power up from it (mute button works, LED on the mic lights), drawing ~85 mA. Board alone: 48 mA. Board + MV6: ~134 mA.
  - **Consequence:** never let an external 5 V source (powered hub/dock with upstream backfeed, PD dock) reach this port — it would put 5 V on the 3.3 V rail. No hub/adapter was needed in the end; do not add one.
  - The Shure mics enumerate despite the CC pins being device-wired: they attach when VBUS is present rather than strictly following USB-C source detection. This is non-spec-compliant behavior on the mic's side that happens to work in our favor. Do not assume other USB-C audio devices will do this.
- The MCU has exactly **one** USB peripheral: **USB1_OTG_HS at 0x40040000 with the embedded full-speed PHY** on PA11/PA12. There is no external ULPI PHY and no second USB port on-chip. Full speed (12 Mbps) only through this connector.

### LED

- The user LED (blue, "LD2") is on **PG7, ACTIVE-LOW**: 3.3V → LED2 → R10 (1 kΩ) → PG7. `GPIO_PIN_RESET` = LED on. The always-on LED near it (LED1) is just a power indicator.
- The original blinky used `HAL_GPIO_TogglePin`, which is why polarity was never noticed. The current firmware defines `LED_ON()`/`LED_OFF()` macros in `src/main.c`. If you ever see the LED "solid on" when the board should be idle, suspect polarity first.

### Serial header (the 4-pin 3V3/RST/TX/RX header)

- **TX = PA9, RX = PA10 (USART1)**, through R5/R6 0 Ω jumpers. Confirmed by schematic and by Zephyr's board definition.
- PA10 is also the USB1 ID pin — **irrelevant in forced-host mode** (TinyUSB forces host mode and disables VBUS sensing); PA10 is free for USART1_RX.
- PA9/PA10 are 5 V-tolerant (FT) pins, so the 5 V-logic Arduino UNO bridge can drive PA10 directly. Still: never connect the UNO's 5 V *power* pin to the board.
- Current use: TX = debug/telemetry printout (via `_write` → `printf`), RX = framed PCM input for the UART fallback demo (untested, see section 7).

### SWD / power header (P2, 6x2)

`5V, 5V, GND, GND, SWDIO(PA13), SWCLK(PA14), PA9, PA10, 3V3, 3V3`.
The board is currently flashed over **USB DFU** (see section 4); SWD was not needed but remains available.

### Clocks

- HSE crystal: **25 MHz**. USB 48 MHz clock comes from **PLL3Q**: 25 / 5 (M) × 48 (N) / 5 (Q) = 48.000 MHz exactly. (The original code used free-running HSI48 — replaced because host-mode SOF timing deserves a crystal-derived clock. PLL1/system clock was left untouched.)

---

## 3. Firmware architecture (current, working state)

Build system: CMake + Ninja + arm-none-eabi-gcc. Sources listed in `CMakeLists.txt`.

| File | Role |
|---|---|
| `src/main.c` | Init (HAL, clocks, LED, USB host GPIO), TinyUSB host init, main loop, LED priority logic, 2 Hz status `printf` |
| `src/usb_microphone.c` | TinyUSB UAC host app: mount → pick config → configure → start; capture task decodes to mono s16 |
| `src/audio_activity.c/.h` | Windowed peak detector with ON/OFF hysteresis, 100 ms hold, 300 ms input timeout |
| `src/usb_debug.c/.h` | `usb_debug` struct: stage machine + live USB register snapshot + counters (SWD- and UART-visible) |
| `src/uart_audio.c/.h` | USART1 (PA9/PA10, 115200 8N1): `_write` for printf diagnostics; framed PCM RX path (fallback, untested) |
| `src/audio_ring.c`, `src/dac_output.c`, `src/adc_meter.c` | PCM ring buffer; DAC out on PA4 (TIM6, ~48 kHz); ADC meter on PA0 (DMA). The DAC/ADC loopback is present but **not validated** — the LED demo does not depend on them |
| `inc/tusb_config.h` | TinyUSB config (see below) |
| `lib/tinyusb/src/class/audio/audio_host.c` | **Patched** — see section 5, bug #2 |

### tusb_config.h key values

```
CFG_TUSB_MCU=OPT_MCU_STM32H7 (via CMake), BOARD_TUH_RHPORT=1 (rhport 0/1 alias on single-USB H7)
CFG_TUH_ENABLED 1, CFG_TUH_MAX_SPEED FULL, CFG_TUH_DEVICE_MAX 3, CFG_TUH_HUB 1 (untested)
CFG_TUH_AUDIO 1, protocols UAC1|UAC2
CFG_TUH_AUDIO_EPIN_BUFSIZE 512, EPOUT 512, STREAM_BUFSIZE 4096
CFG_TUSB_DEBUG 2   <-- debug logging ON; turn to 0 for production (floods UART, costs CPU)
```

`STREAM_BUFSIZE` was raised to 4096 because the 2 Hz status `printf` blocks the main loop
for ~9 ms at 115200 baud, which would overflow a small capture FIFO (192 B/ms arrive).

### Main-loop LED priority

1. If USB mic streaming → LED follows **audio amplitude** (usb_activity).
2. Else if framed PCM is arriving on UART RX → LED follows **that** amplitude (fallback demo).
3. Else → status blink: 1 flash/s = host running, nothing enumerated; fast blink = mounted but not streaming.

### Debug stage machine (`usb_debug.stage`, also in the UART status line)

```
0 boot, 1 clocks+GPIO ok, 2 tusb_init ok, 3 host loop running,
4 device pulled up D+ (HPRT.PCSTS), 5 enumerated (SET_CONFIGURATION done),
6 UAC parsed, 7 stream configured, 8 STREAMING, 0xFE tusb_init failed
```

### UART status line format (2 Hz)

```
stage=8 cmod=1 phy=1 gint=1 hprt=00021405 pcsts=1 hfnum=15545 irq=28451 mnt=1 amnt=1 cfg=1 ok=1 pk=28124 peak=0 maxpk=32768
```

- `cmod` GINTSTS.CMOD (1 = host mode), `phy` GCCFG.PWRDWN (1 = FS PHY powered), `gint` GAHBCFG.GINT (1 = global IRQ enable).
- `hprt` raw host port register: bit12 PPWR (port power), bit2 PENA (port enabled), bit0 PCSTS (device connected); 0x2xxxx = full-speed device.
- `hfnum` must advance by ~500/line (~1000/s = SOFs alive). `irq` advances on USB interrupts.
- `mnt` = devices fully enumerated; `amnt` = audio class mounts; `cfg` = configs advertised on the chosen stream; `ok` = `tuh_audio_configure` succeeded; `pk` = capture packets.
- `peak`/`maxpk` = last/all-time windowed peak amplitude (0–32768).

When diagnosing a new microphone, also read `usb_debug.cfg0_rate / cfg0_format / cfg0_channels`
(first advertised config) over SWD, or add them to the status line: format 1 = S16_LE,
3 = S24_LE (24-in-32).

---

## 4. Build, flash, monitor — exact procedures

### Build

```
cmake --build build/Debug
```

### Flash (USB DFU)

1. **Unplug the mic** — DFU needs the USB-C port; the board is a USB *device* only in the ROM bootloader.
2. Laptop USB-C cable → board.
3. Hold **BOOT**, tap **RESET**, release BOOT.
4. `cmake --build build/Debug --target flash`
5. The dfu-util "Error during download get_status" after the leave request is **benign** (the device detaches mid-poll). **But the board sometimes stays in the bootloader** (LED dark, nothing runs). **Tap RESET** if the heartbeat doesn't start.
6. Typical heartbeat startup delay after flash can feel long (~tens of seconds if the board was actually stuck in DFU). Always confirm with RESET before suspecting firmware.

### Monitor (UNO R3 as USB-serial bridge)

1. UNO **RESET → UNO GND** (hold the 328P in reset; the 16U2 USB chip keeps working).
2. UNO **GND → board GND**. UNO **pin 1 (TX) → board serial header TX (PA9)**.
3. Nothing on UNO pin 0 or 5 V.
4. UNO USB → laptop → COM port at **115200 8N1** (460800 does **not** work on the 16U2 — see mistakes).
5. PowerShell one-shot capture:

```powershell
$p = New-Object System.IO.Ports.SerialPort('COM4', 115200); $p.Open()
$sw=[Diagnostics.Stopwatch]::StartNew(); $b=New-Object System.Text.StringBuilder
while ($sw.Elapsed.TotalSeconds -lt 8) { [void]$b.Append($p.ReadExisting()); Start-Sleep -Milliseconds 100 }
$p.Close(); $b.ToString()
```

---

## 5. The bugs that mattered (root causes, evidence, fixes)

### Bug 1 — LED polarity (active-low PG7)

*Symptom:* LED "solid on" in every state. *Cause:* schematic shows 3.3V → LED → R10 → PG7; the old "disconnected" pattern drove the pin high 10% of the time, i.e. LED on 90%. *Fix:* `LED_ON()`/`LED_OFF()` macros; initial state off.

### Bug 2 — TinyUSB audio host silently declined the Shure mics (the decisive one)

*Symptom:* device enumerated (`mnt=1`) but the audio class never mounted (`amnt=0`), with no error logged.

*Root cause:* The Shure MV6 (and MV88) advertise their isochronous endpoints with
**`bInterval = 4`** — a high-speed-style value — while running at **full speed**. TinyUSB's
`audioh_as_rate_fits()` (lib/tinyusb/src/class/audio/audio_host.c) computes the interval as
2^(4−1) = 8 FS frames = 8 ms, so 48 kHz × 4-byte samples need 1536 B per interval, which
exceeds the endpoint's 196-byte packet size → every config rejected → `config_count = 0` →
`stream_count = 0` → `audioh_mount_clock_finish()` takes a silent decline path (no log line).
The mic's own arithmetic only works at 1 packet per 1 ms frame (196 B ≈ 49 samples × 4 B),
which is what it actually transmits. Windows tolerates the quirk; the sanity check in TinyUSB
did not.

*Fix (applied in `lib/tinyusb/src/class/audio/audio_host.c`):* when the device is full speed,
clamp isochronous data and feedback endpoint intervals to 1 ms at parse time:

```c
ep_info.ep_interval = desc_endpoint->bInterval;
if (ep_info.ep_interval == 0 || ep_info.ep_interval > 16) { ep_info.ep_interval = 1; }
/* FS devices like the Shure MV6/MV88 advertise HS-style bInterval but stream every 1 ms frame */
if (ep_info.ep_interval > 1u && tuh_speed_get(p_audio->daddr) == TUSB_SPEED_FULL) {
    ep_info.ep_interval = 1;
}
```

Same clamp applied to `fb_info.ep_interval`. Note: USB 2.0 §9.6.6 does allow bInterval > 1 at
FS on paper, so treat this as a quirk workaround, not a spec fix. If you upstream it, gate it
carefully and reference the Shure MV6/MV88 descriptor evidence in this doc (section 6).

### Bug 3 — app only accepted 16-bit PCM

*Symptom (would have been):* even after bug 2, no stream start. *Cause:* the MV6 offers only
**S24_LE (24-bit in 32-bit slots)** at 48 kHz mono; the app filtered for S16_LE only.
*Fix:* accept S16_LE and S24_LE; S24 decode keeps the top 16 bits of each 32-bit slot (`>> 8`),
stereo pairs averaged to mono.

### Bug 4 — diagnostics baud rate vs the UNO bridge

460800 baud through the UNO's 16U2 (16 MHz crystal) is ~8.5 % off → structured garbage.
115200 is ~2 % off and works perfectly.

### Bug 5 — initial misdiagnosis direction

The first current measurement (mic adds ~0 mA) and the schematic's CC/VBUS findings led to an
early "hardware blocker" conclusion. That was wrong in degree: the mics power from the 3.3 V
rail and attach anyway. **The lesson generalizes: build runtime instrumentation (LED heartbeat
+ register dump) *before* concluding hardware vs software.** The register dump (`cmod`, `phy`,
`gint`, `hprt`, `pcsts`, `hfnum`) immediately showed a healthy host stack waiting for a device,
and `pcsts` flipping to 1 proved attach detection worked — all before any descriptor was read.

---

## 6. Verified USB descriptor facts

### Shure MV6 ("Shure MV6 G2", VID 0x14ED, PID 0x1035, bcdUSB 2.00, full speed)

Config descriptor: 312 bytes, 5 interfaces:

| Itf | Class | Purpose |
|---|---|---|
| 0 | HID (03) | mute button / controls (not claimed) |
| 1 | AudioControl | UAC2; clock source entity 7 RANGE query returns exactly 48000 Hz (read-only) |
| 2 | AudioStreaming | **capture**: alt 1 = 48 kHz, **1 ch, 24-bit-in-32-bit (S24_LE)**, isoc IN **EP 0x82**, 196 B, bInterval 4 (quirk), async |
| 3 | AudioStreaming | playback to its headphone jack: alt 1 = 2 ch S24_LE, isoc OUT EP 0x01 (392 B) + EP 0x81 |
| 4 | Vendor (FF/F0) | not claimed |

### Shure MV88 (USB-C stereo model)

Enumerates and the stream starts (stage 8, packets flowing), **but decoded samples are all
zeros** with the current decode path. Not yet root-caused. Leading hypotheses, in order:

1. Different channel/slot packing (e.g. stereo interleave or a different subslot alignment) that
   our S24 decode reads as the zero bytes. First step: read `usb_debug.cfg0_*` over SWD (or add
   the selected `capture_config` fields to the status line) to confirm the negotiated format.
2. We may have selected a monitoring/loopback stream instead of the mic capsule stream
   (check which interface/endpoint got chosen; the MV88 has multiple AS interfaces).
3. The mic might default to muted over its own control interface (it has no physical mute
   feedback like the MV6's button — but it has DSP presets via USB).

`maxpk=32768` seen once at MV88 stream start is the abs(INT16_MIN) artifact — likely a
misaligned/garbage first frame; cosmetic for the LED demo but worth understanding if you
pursue real audio.

---

## 7. Known limitations / unfinished work

- **MV88 decodes zeros** — see above. The MV6 is the reliable demo mic.
- **Hot-plug recovery is shaky**: during testing, unplugging the mic sometimes froze the LED
  heartbeat and re-enumeration took a long time. Not root-caused. Candidates: TinyUSB umount
  teardown stalling `tuh_task()`, or the blocking `printf` in the 100 ms tick colliding with
  teardown. Reproduce with the UART log running and diagnose from the last lines.
- **`CFG_TUSB_DEBUG 2` is still enabled** — great for bring-up, bad for production (CPU + UART
  flood). Set to 0 once hot-plug is understood.
- **DAC/ADC loopback (PA4/PA0) is unvalidated.** The DAC runs at ~48 kHz from the ring buffer
  but nobody has scoped it.
- **No clock-drift compensation.** Isochronous packets carry 47/48/49 samples; the ring has no
  re-centering. Irrelevant for the LED, mandatory before real audio output.
- **UART PCM fallback (laptop → PA10)** is implemented (`0x55AA` + 128-byte block = 64×s16
  frames → same amplitude detector) but never tested end-to-end; the Python sender
  (`tools/uart_mic_stream.py`) was never written. The UNO-bridge wiring for it is
  UNO pin 0 (RX) → board header RX (PA10). Keep the RESET→GND jumper; note this makes the
  UNO link bidirectional, so the TX debug print and RX audio share the wire pair cleanly.
- **Hub support** (`CFG_TUH_HUB 1`) is compiled in but never exercised.
- **24-bit packed 3-byte format (S24_3LE)** is not decoded (only S16_LE and S24_LE are).
- The amplitude detector uses peak, not RMS — fine for a demo LED, revisit for metering.

---

## 8. If you had to reproduce this from the original blinky project

Starting point: bare-metal CMake blinky (PG7 LED toggle), HAL + CMSIS sources, DFU flash target.

1. Add TinyUSB (`lib/tinyusb`), add to CMake: `tusb.c`, `common/tusb_fifo.c`, `host/usbh.c`,
   `host/hub.c`, `class/audio/audio_host.c`, `portable/synopsys/dwc2/{dwc2_common.c,hcd_dwc2.c}`.
2. `tusb_config.h` as in section 3. Compile defines: `CFG_TUSB_MCU=OPT_MCU_STM32H7`,
   `BOARD_TUH_RHPORT=1`, `BOARD_TUH_MAX_SPEED=OPT_MODE_FULL_SPEED`.
3. Clocks: PLL3Q → 48 MHz from the 25 MHz HSE; `RCC_USBCLKSOURCE_PLL3`.
4. GPIO: PA11/PA12 → AF10 push-pull, very high speed; enable `USB1_OTG_HS` clock;
   `HAL_PWREx_EnableUSBVoltageDetector()`. Do **not** configure PA10 for USB if you want UART RX.
5. Interrupts: `OTG_HS_IRQHandler → tusb_int_handler(1, true)`. TinyUSB enables the NVIC line
   itself in `hcd_init` (`dwc2_int_set`).
6. Apply the bInterval clamp (section 5, bug 2) to `audio_host.c`.
7. App: on `tuh_audio_mount_cb`, iterate streams → find a CAPTURE stream → accept S16_LE or
   S24_LE at 48 kHz, 1–2 ch → `tuh_audio_configure` → `tuh_audio_start`. Read with
   `tuh_audio_read` in a main-loop task (never in callbacks), decode to mono s16.
8. Amplitude: 10 ms windowed peak, hysteresis ON=3000/OFF=1800 (measured for the MV6; re-measure
   for other mics — the debug line prints `peak=` live), 100 ms hold, input-timeout → LED off.
9. LED: PG7 is **active-low**.
10. Instrument early: the `usb_debug` stage machine + register snapshot + UART printf paid for
    itself immediately.

---

## 9. Techniques worth reusing (and what to avoid)

### Worth reusing

- **Reading a schematic without a PDF reader**: `tools/render_pdf_pages.ps1` renders PDF pages
  to PNG via the built-in Windows WinRT `Windows.Data.Pdf` API (no installs — needed because
  pip in a venv was blocked by App Control policy), `tools/crop_png.ps1` crops regions with
  System.Drawing, `tools/extract_pdf_text.py` pulls text fragments using only stdlib zlib.
- **UNO R3 as a serial bridge** (RESET→GND) — works at 115200, transparent for both directions.
- **Register-level verification over UART** before touching the class driver: `cmod`, `phy`,
  `gint`, `hprt.PCSTS`, `hfnum` rate answer "is the host even a host" in one glance.
- **Enabling `CFG_TUSB_DEBUG` and piping TinyUSB's log into the same UART** (`_write` override)
  gave us the full enumeration trace, including the config descriptor hex dump — that's how the
  bInterval quirk was proven rather than guessed.
- **Measuring amplitude thresholds** (`peak` quiet vs loud) instead of trusting defaults.

### Avoid

- Concluding "hardware blocker" from static readings alone (schematic + supply current). Verify
  at runtime first; the answer here was two firmware bugs.
- 460800 baud on a 16U2 bridge; HSI48 for host-mode USB when an HSE-derived PLL3 is available.
- USB-C hubs/OTG adapters/PD docks for this board — unnecessary (the mics power off the 3.3 V
  VBUS rail) and a backfeed hazard (5 V onto the 3.3 V rail).
- STM32Cube USB Host middleware for this job — TinyUSB's audio host with one small patch is
  dramatically simpler.
- An RTOS, dynamic allocation, or printing inside USB callbacks — none are needed.

### Next avenues, in priority order

1. Diagnose the MV88 zero-decode (read `usb_debug.cfg0_*` / the selected `capture_config` —
   probably channel packing).
2. Root-cause hot-plug recovery; then set `CFG_TUSB_DEBUG 0`.
3. Validate the DAC path on PA4 with a scope; then wire the ring → DAC for audible monitoring.
4. Add ring re-centering / drift compensation before any real audio-out claim.
5. Long term (final mixer): STM32H747 with separate host/device controllers, two mics,
   sample-rate conversion, and the DSP pipeline. Keep this H723 project as the reference
   implementation for "known-good UAC capture on STM32 + TinyUSB".
