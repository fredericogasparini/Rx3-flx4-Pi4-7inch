# Key map — DDJ-FLX4 and DDJ-400 → XDJ-RX3 firmware

The standard Pi 4B and Pi 5 installation uses this mapping on both decks. RX3 refers to the XDJ-RX3 firmware function.

## Decks (each side)

| Control | Alone | With SHIFT |
|---|---|---|
| PLAY/PAUSE | Play / pause | SLIP |
| CUE | Cue (RX3 cue behaviour: set, preview, return) | — *(not mapped: jump to start)* |
| Jog wheel | Top: touch-sensitive, scratches/holds like the RX3 jog in VINYL mode; side: pitch bend | Fast search (×10) |
| TEMPO slider | Tempo (signed: centre = 0 %) | — |
| BEAT SYNC | Sync on/off | Cycle this deck’s tempo range (±6% → ±10% → ±16% → WIDE) |
| BEAT SYNC, long press | Make this deck the tempo MASTER | — |
| LOOP IN (FLX4) / IN/4BEAT (DDJ-400) | Tap to set the loop-in point or hold during playback to create a four-beat loop. During a loop: loop-in adjust (turn the jog, press again to finish) | Same |
| LOOP OUT | Loop out. During a loop: loop-out adjust — turn the jog to move the loop end (one rotation = 1.8 s; anticlockwise shortens, down to ~7 ms for the stutter/roll effect), press again to finish | Same |
| 4 BEAT/EXIT (FLX4) / RELOOP/EXIT (DDJ-400) | Tap to exit an active loop or resume the previous loop at its loop-in point. | Existing shifted mapping |
| CUE/LOOP CALL ◀ ▶ | Call previous / next memory cue or loop | Search back / forward (hold) |
| Headphone CUE | Headphone cue on/off for the channel | **QUANTIZE on/off** for that deck (both start as `RX3_QUANTIZE`, default off) |

## Pads

Press a mode button again without Shift to switch to its alternate bank. The pad lights follow the firmware on each deck.

| DDJ-FLX4 button | DDJ-400 button | RX3 modes |
|---|---|---|
| HOT CUE | HOT CUE | Hot Cue ↔ Gate Cue |
| PAD FX 1 | BEAT LOOP | Slip Loop ↔ Release FX |
| BEAT JUMP | BEAT JUMP | Beat Jump ↔ Beat Jump 2 |
| SAMPLER | SAMPLER | Beat Loop ↔ Beat Loop 2 |

In Hot Cue, pads 1–8 set or jump to cues A–H. Shift + a populated cue pad deletes it. In Gate Cue, a tap jumps and stops, and holding a pad plays until release before returning to the cue and stopping.

Lights: LOOP IN/OUT are lit only while a loop runs (blinking like the RX3; fast while adjusting), RELOOP/EXIT
while a loop is stored, BEAT FX ON/OFF flashes while an effect is on.

The pad lights show the firmware's state: set hot cues lit, empty ones dark; the active loop/jump pad in the
other modes. With QUANTIZE on, a hot cue pressed while playing jumps on the next beat (up to half a second at
124 BPM) — that is the RX3's own behaviour, not lag.

## Mixer

| Control | RX3 |
|---|---|
| TRIM, EQ HI/MID/LOW, channel fader (×2) | Same on the RX3's CH1/CH2 |
| CFX knob (×2) | COLOR knob for that channel |
| SMART CFX button | Next colour effect: FILTER → SPACE → DUB ECHO → SWEEP → NOISE → CRUSH (starts on FILTER) |
| Crossfader | Crossfader (CH1 = A, CH2 = B) |
| MASTER LEVEL | Master level |
| MASTER CUE | Master to headphones on/off |
| HEADPHONES LEVEL / MIX | Headphone level / cue–master mix |
| VU meters (lights) | The RX3's channel level meters |

## Browse and load

| Control | RX3 |
|---|---|
| BROWSE turn | Rotary selector (scroll lists) |
| BROWSE push | Deck screen: open the library where you left it. Any other screen: select / open the focused item (e.g. the highlighted USB on the SOURCE screen) |
| SHIFT + BROWSE push | BACK |
| LOAD (deck 1 / deck 2) | Load the highlighted track |

## Beat FX

| Control | RX3 |
|---|---|
| BEAT FX SELECT | Next effect (DELAY, ECHO, PING PONG, SPIRAL, HELIX, REVERB, FLANGER, PHASER, FILTER, TRANS, ROLL, SLIP ROLL, PITCH, VINYL BRAKE) |
| SHIFT + BEAT FX SELECT | Previous effect |
| BEAT ◀ / ▶ | Beat length shorter / longer |
| CH SELECT slide | CH1 / CH2 / MASTER |
| LEVEL/DEPTH | Effect level/depth |
| ON/OFF | Effect on/off |

## On the screen

- **Firmware touch UI** (Touch Display 2): every on-screen control of the RX3 itself — source, library, tabs,
  INFO, SHORTCUT, MY SETTINGS, waveform zoom, deck panels.
- **Sidebar** (`7inch`, `perf`): SOURCE · BROWSE (tap: library/deck; hold 2 s: SHORTCUT settings) ·
  USB STOP 1 and 2 (hold 2 s).
- **On-screen panel** (`main`, `Dev_tools`): SOURCE, BROWSE, BACK, UP, DOWN, ENTER, LOAD 1/2, PLAY/PAUSE 1/2,
  USB STOP 1/2 (hold), and sliders for deck levels, master, headphone mix/level and crossfader.
- **USB mouse** (when no touch panel): left = touch, wheel = browse, right = BACK, middle = ENTER.

## USB keyboard (any branch)

| Key | Action |
|---|---|
| ESC (hold 1 s) or Ctrl+C | Stop the player, back to the console |
| F5 | Restart the player |
| F12 | Diagnostic snapshot to `~/rx3-diag-<time>.txt` |

## Not mapped yet

FLX4 controls that send MIDI the bridge ignores (see [`ROADMAP.md`](ROADMAP.md), phase 2):

- SHIFT + CUE (jump to track start), SHIFT + jog touch, SHIFT + BEAT FX ON/OFF, SHIFT + BROWSE turn (waveform
  zoom in Mixxx).
- SHIFT + pads in BEAT LOOP / BEAT JUMP mode (e.g. beat jump size).
- Standalone Keyboard, Key Shift and Sampler functions. Their controller layers are used for RX3 pad modes.

RX3 functions with no FLX4 control: VINYL/CDJ jog mode, MASTER TEMPO (key lock), SLIP LOOP pad mode, TRACK
SEARCH ◀ ▶, REVERSE, beat FX on the MIC channel, MIC/AUX inputs, recording. Several are reachable on the
touch screen.

## Pi touchscreen top row

SOURCE, BROWSE, USB1 and USB2 preserve their existing navigation/hold actions. SEARCH sends the native search tap on release. POWER requires a continuous 3-second hold and cancels on early release or leaving its button.
