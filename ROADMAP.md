# Roadmap

Planned work, in phases. Phases 1-5 are upstream's plan (mutlisensor and mikayla-fox), marked with what has been
done since. Effort: S = an evening, M = a few sessions, L = open-ended (reverse engineering involved).

Items struck through and marked **dropped** were ruled out by this fork's owner (2026-12-06); they are listed under
[Dropped](#dropped-by-this-forks-owner). This fork targets one machine: a Pi 4B with a 1024x600 panel and a
DDJ-FLX4.

## This fork — next

| Item | Why | Effort |
|---|---|---|
| **Run it on a Pi 4 with the 1024x600 panel** | Everything the fork added was tested in the PC emulator only: display, USB touch axes, presenter CPU cost, POWER OFF, EJECT, crossfader sound, level meters on the real audio path. See [STATUS.md](STATUS.md#still-to-check-on-a-pi) | S |
| ~~Publish the fork~~ | Done 2026-12-06, with mikayla-fox's permission: [fredericogasparini/Rx3-flx4-Pi4-7inch](https://github.com/fredericogasparini/Rx3-flx4-Pi4-7inch) | S |
| ~~MASTER TEMPO touch button~~ | **Dropped** | — |
| ~~Stick names on screen~~ | **Dropped** | — |
| ~~SHIFT + LOAD~~ | **Dropped** | — |

## Phase 1 — Polish and safety — done 2026-10-09

Done: stick names (on the sidebar USB STOP buttons; the firmware's SOURCE screen only ever draws slot names),
auto-recovery (`rx3-watchdog.sh`), `/dev/gpiodrv` in RAM, `RX3_QUANTIZE`, the sidebar status line, and `perf`
merged into `7inch`. Also done from phase 2: loop adjust on SHIFT + LOOP IN/OUT, loop/reloop/Beat FX lights,
PAD FX2. The original plan:

| Item | Why | Effort |
|---|---|---|
| **Volume labels on the SOURCE screen** | Shows USB1/USB2 instead of each stick's name. The firmware probes `/dev/<partition>` with libblkid for the label; find what it actually reads (blkid cache, `/dev/disk/by-label`, the export's device name) and provide it | M |
| **Auto-recovery** | A crashed player, or the audio crash loop seen once, needs a manual restart. Restart the service on a player exit; on "audio thread stopped writing" offer or perform a restart | S |
| **`/dev/gpiodrv` off the SD card** | The firmware keeps writing GPIO bytes to a regular file on the SD card; bind it to a small tmpfs file like `/dev/fb0` | S |
| **Quantize at start-up** | Deck 1 starts with quantize on, deck 2 off. Make it a setting (`RX3_QUANTIZE=on/off/firmware`) applied when the engine is up | S |
| **Merge `perf` into `7inch`** | `perf` is `7inch` plus the display/heat work and is what runs on the rig; fold it back so there is one touch branch | S |
| ~~**Status/temperature on screen**~~ | Done in the fork: a badge at the foot of the side column (AUDIO STOP, LOW POWER, CPU SLOW, HOT) | S |

## Phase 2 — Controller completeness

| Item | Why | Effort |
|---|---|---|
| Unmapped SHIFT layer | ~~Beat jump size on SHIFT + pads 7/8~~ (**dropped**). *Fork: SHIFT + jog (SEARCH), SHIFT + 1/2X / 2X (DELETE / MEMORY), SHIFT + BEAT ◀ / ▶ (AUTO / TAP) and SHIFT + SMART CFX done. SHIFT + CUE, SHIFT + BEAT FX ON and SHIFT + browse turn **dropped**.* | S |
| ~~SLIP LOOP pad mode~~ | Done upstream in v1.4.0: PAD FX 1 (Slip Loop ↔ Release FX) | S |
| ~~Remaining lights~~ | Done in the fork: track-loaded wave (`0x9F`), SMART CFX and SMART FADER lights | S |
| MASTER TEMPO / VINYL mode | No FLX4 control. *Fork: VINYL (and SLIP, QUANTIZE) are touch buttons in each deck's title bar; a MASTER TEMPO button was **dropped**.* | S |
| ~~DDJ-400 on hardware~~ | Done upstream: tested on a Pi 4 (v1.3.1) | S |
| ~~Key map as data~~ | **Dropped** | — |

## Phase 3 — Robustness and long sessions

| Item | Why | Effort |
|---|---|---|
| Multi-hour soak | Memory growth, FUSE overlay behaviour, LED/VU threads, thermal steady state with and without a fan | M |
| Reproduce the audio crash loop | `BeatSync::checkPrecision` null read; find the trigger (deck states, sync/master changes) and avoid it | L |
| ~~SD card wear and power loss~~ | Done in the fork, the light way (no read-only system, no new partition): logs in RAM (`/run/rx3`), the journal in RAM, a quiet bridge log and a capped player log. During a set the SD is written only for the player's settings and the sticks' cue/analysis edits | S |
| USB edge cases | Sticks without a rekordbox export, exFAT, very large libraries, removal during load | M |
| ~~Wi-Fi~~ | **Dropped** | — |

## Phase 4 — RX3 features not yet exercised

| Item | Why | Effort |
|---|---|---|
| Recording | The REC tab is there; where does the firmware write, and can it reach a stick through the overlay? *Kept for some day.* | M |
| ~~MIC / AUX~~ | **Dropped** | — |
| ~~Device Library Plus sticks~~ | **Not applicable**: no XDJ-RX3 firmware reads Device Library Plus / OneLibrary; export the stick in the classic format (`export.pdb`) | — |
| ~~PRO DJ LINK / rekordbox link~~ | **Dropped** | — |
| Sampler / pad FX | The RX3 has no sampler pads; an engine-side sampler would be new work | L |

## Phase 5 — Platform (deferred from earlier planning)

| Item | Why | Effort |
|---|---|---|
| ~~Other displays~~ | Done: one installer for DSI and HDMI upstream (v1.3.0); this fork adds `RX3_FIT=fit` and the side column for wide panels such as 1024x600 | M |
| ~~Other boards~~ | **Dropped**: this fork runs on one Pi 4B. Upstream's notes are kept below for reference | — |
| Other controllers | DDJ-FLX6, DDJ-REV1 etc. through the key map table (phase 2) | M each |
| Other XDJ firmware | Other models' firmware: the addresses in the shims are 1.19-specific | L |
| One-step image | A flashable SD image instead of clone + install | M |

## Raspberry Pi 4 and 3

Upstream's planning notes from before the Pi 4 port. mikayla-fox has since run the player on a Pi 4 with the original
7-inch panel; the Pi 3 has not been tried. Numbers are scaled from the Pi 5 measurements (2026-10-08) by typical
per-core speed: a Pi 4 (Cortex-A72, 1.5–1.8 GHz) is roughly half a Pi 5 core, a Pi 3B+ (Cortex-A53, 1.4 GHz)
roughly a fifth, with less memory bandwidth on both.

**Where the time goes on a Pi 5, and what that becomes**

| Work | Pi 5 (measured) | Pi 4 (estimate) | Pi 3B+ (estimate) |
|---|---|---|---|
| Firmware drawing, deck playing (`gui_task`, full rate ~54 fps) | 61 % of a core | ~130 %: cannot keep up, drops to ~40 fps by itself | ~300 %: ~18 fps at best |
| Firmware drawing, static screen (paced to 20 fps) | 12–24 % | ~30–50 % | ~60–100 % |
| Shim frame compare + copy, per frame | ~1 ms | ~2.5 ms | ~6 ms |
| Presenter, deck playing | 18 % | ~40 % | ~90 % at 20 fps |
| Audio thread (JuceALSA) | 6 % | ~12 % | ~30 % |

The audio thread runs on its own core at real-time priority, so audio should hold on both; what suffers first is
how smooth and how quickly the screen follows.

**Do the performance changes still apply? Yes, and they matter more:**

- *Completed frames, partial redraw, change detection in the shim, idle pacing* (`perf`): all board-independent,
  and the saving is a larger share of a smaller CPU. Keep them.
- *CPU clock cap* (`RX3_CPU_MAX_MHZ=2000`): only a Pi 5 benefits. A Pi 4/3 runs at or below 2.0 GHz anyway, and
  `rx3-start.sh` never raises the limit above the board's maximum, so the cap is already a no-op there. Those
  boards need every MHz; do not lower it further.
- *Firmware frame cap* (`RX3_FW_FPS`): optional on a Pi 5, but needed on slower boards, so the firmware draws at a
  steady rate it can sustain instead of falling behind unevenly: **30 on a Pi 4, 15–20 on a Pi 3B+**.
- *Presenter filter*: bilinear on a Pi 5/4; `RX3_FILTER=nearest` on a Pi 3B+.
- *NEON paths* in the presenter are 64-bit only: use 64-bit Raspberry Pi OS on both boards.

**Board-specific differences to handle**

| Item | Pi 4 | Pi 3B+ |
|---|---|---|
| Wedged-controller power cut | No `USB_VBUS_EN`; `rx3-start.sh` falls back to `uhubctl` (the Pi 4 root hub switches all ports together) | `uhubctl` on the LAN951x hub |
| USB | Separate USB 3 controller: fine for FLX4 + two sticks | One USB 2 bus shared with Ethernet and both sticks: use Wi-Fi, keep the sticks small and fast |
| Display | Touch Display 2 (DSI) and HDMI both work; vsync ioctl may be missing, presenter falls back to a timer | Prefer a 720p HDMI mode or the original 800×480 DSI panel; less to scale |
| Power monitor | No PMIC readout: judge by `vcgencmd measure_temp` / `get_throttled` | Same |
| Heat | Throttles at 80 °C; heatsink or fan advised | Throttles at 80 °C; heatsink needed under this load |
| RAM | 2 GB+ fine | 1 GB: fits, nothing else running |

**Plan (when a board is available)** — **dropped** for this fork (per-model defaults are not needed for a single Pi 4B;
measuring on it is the "Run it on a Pi 4" item above)

1. Detect the model (`/proc/device-tree/model`) in `rx3-env.sh` and pick defaults: Pi 5 as now; Pi 4
   `RX3_FW_FPS=30`; Pi 3 `RX3_FW_FPS=20`, `RX3_FILTER=nearest`. All still overridable in `rx3.conf`.
2. Measure on the board: per-thread CPU (`thr.sh`), presenter minute report, hot-cue latency, audio peaks over a
   30-minute playing session; adjust the defaults from what is measured.
3. Check the board-specific items above (power cut, display vsync, USB load with both sticks playing).
4. Write the result into `INSTALL.md` ("Running on a Raspberry Pi 4 / 3B+").

## Dropped by this fork's owner

Ruled out on 2026-12-06; not planned for this fork.

| Item | Note |
|---|---|
| SHIFT + CUE (jump to the track start) | Not needed |
| SHIFT + LOAD (INSTANT DOUBLES, or load to the other deck) | Not needed |
| SHIFT + BEAT FX ON/OFF (all effects off) | Not needed |
| SHIFT + browse turn (waveform zoom) | The browse knob already zooms without SHIFT |
| Stick names on the SOURCE screen | Not needed |
| MASTER TEMPO touch button | Not needed |
| Per-board defaults and other boards (Pi 3, Pi 5) | The fork runs on one Pi 4B |
| MIC / AUX inputs | Not needed |
| PRO DJ LINK / rekordbox link | Not needed |
| SD card wear / read-only root | Not needed |
| Wi-Fi power save | Not needed |
