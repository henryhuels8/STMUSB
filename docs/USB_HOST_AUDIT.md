# FK723M1-ZGT6 USB Host — Firmware Audit + Board Circuit Trace

Date: 2026-12-01. Trigger: board draws 48 mA alone, 50 mA with the Shure mic
attached. This document records the verified facts, the evidence for each, and
the exact remaining measurements. Nothing here is assumed.

## 1. Firmware audit (all verified against source)

| Item | Status | Evidence |
|---|---|---|
| USB controller | USB1_OTG_HS @ 0x40040000 — the only USB peripheral on the H723ZG | `stm32h723xx.h` (USB1_OTG_HS_PERIPH_BASE) |
| TinyUSB port index | `BOARD_TUH_RHPORT=1` is valid. On single-USB H7 parts, `dwc2_stm32.h` maps both rhport 0 and 1 to this same base address | `lib/tinyusb/src/portable/synopsys/dwc2/dwc2_stm32.h` |
| PHY | Embedded full-speed PHY. `hcd_init()` sets `HCFG_FSLS_ONLY`; `dwc2_phy_init()` raises `GCCFG.PWRDWN` (PHY power-up). No ULPI PHY on the board (none on the schematic) | `hcd_dwc2.c` hcd_init, `dwc2_stm32.h` dwc2_phy_init |
| Host mode | Forced host mode: `GUSBCFG.FHMOD=1`, `FDMOD=0`, with a wait for `GINTSTS.CMOD=1` (host). Done inside `hcd_init()` | `hcd_dwc2.c` |
| VBUS sensing | Explicitly **disabled** in host mode (`dwc2_stm32_gccfg_cfg(dwc2, false, true)`): clears VBDEN, sets PULLDOWNEN. The stack does **not** wait for real VBUS | `dwc2_stm32.h` |
| Root port power | `HPRT.PPWR=1` is set by `hcd_init()` ("turn on VBUS" comment). This is an internal register bit; the H723 has no 5 V output driver, so it drives nothing physical | `hcd_dwc2.c` |
| Interrupts | `OTG_HS_IRQHandler` → `tusb_int_handler(1, true)`; NVIC enable via `hcd_int_enable()` → `dwc2_int_set()` → `NVIC_EnableIRQ(OTG_HS_IRQn=77)` | `src/stm32h7xx_it.c`, `hcd_dwc2.c`, `dwc2_stm32.h` |
| USB clock (was HSI48) | **Changed to PLL3Q from the 25 MHz HSE crystal: 25/5×48/5 = 48.000 MHz exactly.** HSI48 free-running tolerance is marginal for host-mode SOF timing; the crystal removes all doubt. `HAL_PWREx_EnableUSBVoltageDetector()` and `__HAL_RCC_USB1_OTG_HS_CLK_ENABLE()` present | `src/main.c` SystemClock_Config |
| USB GPIO | PA11/PA12 → AF10 (OTG1_HS DM/DP), very-high speed. PA10 (ID) AF10 OD pull-up — irrelevant under forced host mode | `src/main.c` USB_Host_GPIO_Init |
| System clock | Preserved from the working baseline: HSE 25 MHz → PLL1 (M5 N192 P2) → SYSCLK 480 MHz, HCLK 240 MHz, FLASH_LATENCY_4 | `src/main.c` |
| Audio class | TinyUSB host audio class supports capture (IN isochronous), UAC1+UAC2, S16/S24/S32. App currently accepts only S16_LE @ 48 kHz, 1–2 ch | `lib/tinyusb/src/class/audio/audio_host.c`, `src/usb_microphone.c` |

**Firmware conclusion: the host stack initialization path is complete and
correct for this MCU. No firmware defect was found that would prevent
enumeration.** The one improvement applied is the PLL3 USB clock.

## 2. Board circuit trace (schematic: FANKE FK723M1-ZGT6, from
`stevenjingci/STM32H7` on GitHub; saved to `docs/vendor/FK723M1-ZGT6-schematic.pdf`,
page renders in `docs/vendor/*.png`)

Verified by reading the rendered schematic:

- **USB-C connector: designator USB1.**
- **CC1 (pin A5) → R13 = 5.1K → GND. CC2 (pin B5) → R14 = 5.1K → GND.**
  These are Rd pull-downs: the port is hard-wired as a USB-C **device/sink**.
- **VBUS (pins A4/B4/A9/B9) → net labeled "3.3V VBUS".** That label appears
  once in the schematic. It is a different net name from the main "3.3V"
  rail; whether the two are joined (power flag vs. net label ambiguity in the
  drawing) must be confirmed with a multimeter (section 4). Either way,
  **VBUS is not connected to the 5 V rail** — best case the mic sees 3.3 V
  (below the 4.75 V USB minimum), worst case VBUS floats.
- **D− : USB1 A6/B6 → ESD array D2 → net USB00N → PA11 (MCU pin).**
- **D+ : USB1 A7/B7 → ESD array D3 → net USB00P → PA12 (MCU pin).**
  Data path to the MCU is intact and correct.
- **SWD/power header P2:** 5V, 5V, GND, GND, SWDIO(PA13), SWCLK(PA14),
  PA9/TX, PA10/RX, 3.3V, 3.3V. The 5V header pins tie to the board's 5 V rail
  (regulator input; IC1 = 3.3 V LDO, IN=5V, OUT=3.3V).
- **Serial header: USART1 PA9(TX)/PA10(RX) through R5/R6 = 0R** — matches the
  Zephyr board mapping (UART_1 = PA9/PA10). Safe to use for diagnostics;
  no conflict with USB (TinyUSB host does not use PA9 VBUS sensing).
- **LED LD1 = PG7** — matches the existing firmware.
- **HSE crystal Y1 = 25 MHz** — matches HSE_VALUE=25000000 in CMakeLists.

## 3. What the 48→50 mA measurement means now

Two independent hardware facts, each sufficient on its own:

1. **Rd/Rd conflict.** The board presents 5.1K pull-downs (sink) and the
   microphone is also a sink. Neither side sources VBUS or advertises Rp, so
   per the USB-C spec the mic never enables its power input or its D+
   pull-up. A sink with no Rp detection draws microamps.
2. **VBUS is not 5 V.** Even if the CC issue were bypassed, the connector
   VBUS net is the "3.3V VBUS" rail, not 5 V.

The +2 mA delta is consistent with leakage/ESD diode bias, not with a
powered device. The earlier statement "circumstantial" is fair — but these
schematic facts are direct evidence, independent of the current reading.

## 4. Physical verification (no modification, multimeter only)

Plug a C-to-C cable into the board **only**; probe the free plug (contacts
are on the outside of the tongue; shell = GND):

| # | Measurement | Expected from schematic | Meaning |
|---|---|---|---|
| 1 | Board **unpowered**: resistance, plug CC pin (A5, 5th from one end) → shell | ≈ 5.1 kΩ (flip plug: same on the other CC) | Confirms R13/R14 Rd — port is device-wired |
| 2 | Board **powered**: voltage, VBUS pins (corner pins A4/A9/B4/B9) → shell | ≈ 3.3 V if tied to 3.3V rail; 0 V if floating | Confirms VBUS is not 5 V |
| 3 | Board unpowered: continuity, VBUS pin → 3V3 header pin vs → 5V header pin | Beeps to 3V3 (or open to both) | Resolves the net-label ambiguity |

## 5. SWD debugger guide (new instrumentation)

All state lives in the global struct `usb_debug` (watch it live in your
debugger; fields are volatile). `usb_debug.stage` shows how far things get:

| stage | Meaning |
|---|---|
| 1 | clocks + GPIO initialized |
| 2 | tusb_init() OK |
| 3 | host loop running |
| 4 | HPRT.PCSTS=1 — device actually pulled up D+ |
| 5 | enumeration + SET_CONFIGURATION done (`tuh_mount_cb`) |
| 6 | UAC function parsed (`tuh_audio_mount_cb`) |
| 7 | stream configured (alt setting + rate) |
| 8 | isochronous capture running |
| 0xFE | tusb_init() failed |

Key fields:

- `reg_hprt` — bit12 PPWR (host stack requested port power: proves the stack
  initialized), bit0 PCSTS (device connect: requires the mic to be powered
  AND to have detected a source). Expect PPWR=1, PCSTS=0 with current wiring.
- `reg_hfnum` — frame counter; should increment ~1000/s once the port is
  active, proving SOF generation works (validates the PLL3 clock change).
- `reg_gintsts` bit1 (CMOD=1 → host mode), `reg_gccfg` bit16 (PHY powered),
  `reg_gahbcfg` bit0 (global IRQ enable), `irq_count` (OTG_HS IRQs).
- `mount_count`, `audio_mount_count`, `audio_config_count`,
  `cfg0_rate/cfg0_format/cfg0_channels`, `cfg1_*` — what the mic advertises
  (format: 1=S16, 2=S24 packed, 3=S24-in-32, 4=S32).
- `configure_attempts`, `configure_ok`, `start_submitted`,
  `start_complete_ok/fail`, `xfer_fail_count`.
- `packet_count`, `byte_count`, `last_packet_bytes`, `last_packet_ms`.

Expected behavior with the mic plugged into the board as-is: `stage` stalls
at 3, `reg_hprt` shows PPWR=1/PCSTS=0, `irq_count` and `reg_hfnum` advance.
That pattern proves the firmware side is alive and the block is physical.

## 6. Verified-incorrect assumptions retired

- "PA9/PA10 serial might conflict with USB" — no; VBUS sensing is disabled in
  host mode and PA9 is free for USART1 (0R jumpers R5/R6 to the header).
- "Firmware might not power VBUS" — firmware sets HPRT.PPWR correctly; the
  H723 cannot drive 5 V regardless. VBUS is board hardware.
