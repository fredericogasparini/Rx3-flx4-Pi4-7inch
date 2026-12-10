# Key map — DDJ-FLX4 and DDJ-400 → XDJ-RX3 firmware

"RX3" below means the XDJ-RX3 firmware function. Rows marked **(fork)** are new or changed in this fork. They have
been tested in the PC emulator with a real DDJ-FLX4, but not yet on a Pi. The DDJ-400 shares most of the layout;
the fork's additions were only tried on the FLX4.

## Decks (each side)

| Control | Alone | With SHIFT |
|---|---|---|
| PLAY/PAUSE | Play / pause | SLIP |
| CUE | Cue (RX3 cue behaviour: set, preview, return) | — *(not mapped: jump to start)* |
| Jog wheel | Top: touch-sensitive, scratches/holds like the RX3 jog in VINYL mode; side: pitch bend. An untouched wheel has a small dead zone (5 ticks, `RX3_JOG_DEADZONE`), so lifting or shaking the controller does not nudge the decks **(fork)** | **SEARCH ◀◀ / ▶▶**, held while the wheel turns **(fork)** |
| TEMPO slider | Tempo, in whole BPM: 124.0, 125.0, 126.0... (centre: the whole BPM nearest the track's own) **(fork)** | — |
| BEAT SYNC | Sync on/off | Cycle this deck's tempo range (±6% → ±10% → ±16% → WIDE) |
| BEAT SYNC, long press | Make this deck the tempo MASTER | — |
| LOOP IN (FLX4) / IN/4BEAT (DDJ-400) | Tap to set the loop-in point or hold during playback to create a four-beat loop. During a loop: loop-in adjust (turn the jog, press again to finish) | Same |
| LOOP OUT | Loop out. During a loop: loop-out adjust — turn the jog to move the loop end (one rotation = 1.8 s; anticlockwise shortens, down to ~7 ms for the stutter/roll effect), press again to finish | Same |
| 4 BEAT/EXIT (FLX4) / RELOOP/EXIT (DDJ-400) | Tap to exit an active loop or resume the previous loop at its loop-in point | Existing shifted mapping |
| CUE/LOOP CALL ◀ (1/2X) | Call the previous memory cue or loop | **CUE/LOOP DELETE** (the memory point the paused deck is on) **(fork)** |
| CUE/LOOP CALL ▶ (2X) | Call the next memory cue or loop | **CUE/LOOP MEMORY**: stores the current CUE point, so set a CUE first **(fork)** |
| Headphone CUE | Headphone cue on/off for the channel | QUANTIZE on/off for that deck (both decks start **on**, `RX3_QUANTIZE`) |

## Pads

Press a mode button again without SHIFT to switch to its alternate bank. The pad lights follow the firmware on each
deck.

| DDJ-FLX4 button | DDJ-400 button | RX3 modes |
|---|---|---|
| HOT CUE | HOT CUE | Hot Cue ↔ Gate Cue |
| PAD FX 1 | BEAT LOOP | Slip Loop ↔ Release FX |
| BEAT JUMP | BEAT JUMP | Beat Jump ↔ Beat Jump 2 |
| SAMPLER | SAMPLER | Beat Loop ↔ Beat Loop 2 |

In Hot Cue, pads 1–8 set or jump to cues A–H. SHIFT + a populated cue pad deletes it. In Gate Cue, a tap jumps and
stops, and holding a pad plays until release before returning to the cue and stopping.

The pad lights show the firmware's state: set hot cues lit, empty ones dark; the active loop/jump pad in the other
modes. With QUANTIZE on, a hot cue pressed while playing jumps on the next beat (up to half a second at 124 BPM).
That is the RX3's own behaviour, not lag.

## Lights

The FLX4's lights follow the firmware's own LEDs, with the timing rekordbox uses **(fork)**:

- PLAY, CUE, BEAT SYNC, headphone CUE, MASTER CUE, the pad mode buttons and the pads light as the RX3 lights them.
- In a playing loop, LOOP IN and LOOP OUT blink together every 1 s, in step on both decks and with PLAY, SYNC and
  RELOOP. While one end of a loop is being adjusted, only that end blinks, every 500 ms.
- A paused CUE blinks every 500 ms.
- BEAT FX ON/OFF stays lit while an effect is on (the FLX4 blinks it by itself).
- SMART CFX is lit while a COLOR FX is on, and SMART FADER while the crossfader is on a curve.
- Loading a track plays the FLX4's own "track loaded" wave along that deck's pad mode buttons and pads, as in
  rekordbox **(fork)**.
- The level meters hold the peak and light like rekordbox does: about 4 of 5 LEDs on a loud track at trim centre,
  with the top LED on peaks.

## Mixer

| Control | RX3 |
|---|---|
| TRIM, EQ HI/MID/LOW, channel fader (×2) | Same on the RX3's CH1/CH2 |
| CFX knob (×2) | COLOR knob for that channel |
| SMART CFX | Turns the selected COLOR FX on or off **(fork)** |
| SHIFT + SMART CFX | Selects the next COLOR FX: FILTER → SPACE → DUB ECHO → SWEEP → NOISE → CRUSH (starts on FILTER) **(fork)** |
| SMART FADER | The RX3's CROSS FADER CURVE switch: THRU (the default, crossfader off, light off) ↔ curve 2 (`RX3_XFADER_CURVE`, light on) **(fork)** |
| Crossfader | Crossfader (CH1 = A, CH2 = B), once SMART FADER has switched it on **(fork)** |
| MASTER LEVEL | Master level |
| MASTER CUE | Master to headphones on/off |
| HEADPHONES LEVEL / MIX | Headphone level / cue–master mix |
| MIC LEVEL | The RMX's level (`RX3_RMX_LEVEL_CC`); the bridge puts the AUX selector on PORTABLE, which arms the RMX **(fork)** |

## Browse and load

| Control | RX3 |
|---|---|
| BROWSE turn | Rotary selector (scroll lists) |
| BROWSE push | Deck screen: open the library where you left it. Any other screen: select / open the focused item (e.g. the highlighted USB on the SOURCE screen). In a list of tracks (a playlist, a folder's tracks): BACK a level, instead of the track's menu **(fork, `RX3_BROWSE_BACK`)** |
| SHIFT + BROWSE push | BACK |
| LOAD (deck 1 / deck 2) | Load the highlighted track |
| SHIFT + LOAD (deck 2) | Close the screen that is up and go back to the decks **(fork)** |

## Beat FX

| Control | RX3 |
|---|---|
| BEAT FX SELECT | Next effect (DELAY, ECHO, PING PONG, SPIRAL, HELIX, REVERB, FLANGER, PHASER, FILTER, TRANS, ROLL, SLIP ROLL, PITCH, VINYL BRAKE) |
| SHIFT + BEAT FX SELECT | Previous effect |
| BEAT ◀ / ▶ | Beat length shorter / longer |
| SHIFT + BEAT ▶ | **TAP** (beat FX tempo) **(fork)** |
| SHIFT + BEAT ◀ | **AUTO** (back to the track's BPM) **(fork)** |
| CH SELECT slide | CH1 / CH2 / MASTER |
| LEVEL/DEPTH | Effect level/depth |
| ON/OFF | Effect on/off |

## On the screen

- **Firmware touch UI**: every on-screen control of the RX3 itself: source, library, tabs, INFO, SHORTCUT,
  MY SETTINGS, waveform zoom, deck panels.
- **Side column** **(fork)**, when `RX3_FIT=fit` leaves spare width (1024x600: 64 px): SOURCE, BROWSE, TAG LIST,
  PLAYLIST, SEARCH, MENU (hold: UTILITY) and SHORTCUT. The button for the current screen is lit in the RX3's
  selection blue.
- **Top bar** **(fork)**, without spare width (1280x800, or a stretched picture): SOURCE, BROWSE, TAG LIST, PLAYLIST,
  SEARCH and the MENU gear (hold: UTILITY), at the right of the header between the search field and INFO, in the same place on
  every screen. It covers the recording timers.
- **BROWSE held 0.5 s** **(fork)** (top bar or side column): SHORTCUT.
- **Status badge** **(fork)** at the foot of the side column (without one: a thin strip along the bottom edge), empty
  while all is well: **AUDIO STOP** (the firmware's
  audio stopped), **LOW POWER** (under-voltage), **CPU SLOW** (throttling), **HOT nn C** (amber from 75 °C, red from
  80 °C).
- **VINYL / SLIP / Q** **(fork)** at the right end of each deck's title bar: the jog mode, SLIP and QUANTIZE for that
  deck, lit from the firmware's own LEDs.
- **COLOR FX** **(fork)** on the "Bars" row of the DECK 1 / DECK 2 boxes: the selected effect, blue while it is on.
- **EJECT USBn** **(fork)** on the SOURCE screen (hold 2 s) and **POWER OFF** on the UTILITY screen (hold 3 s).
- **SEARCH without accents** **(fork)**: the firmware's keyboard has no accented letters, so the search ignores
  them: NINO finds NIÑO (`RX3_SEARCH_LATIN=0` turns this off).
- **Tempo in whole BPM** **(fork)**: the TEMPO fader steps 124.0, 125.0, 126.0... within the deck's range, instead of
  the firmware's 0.02–0.05 % steps. In WIDE (0.5 % steps) it lands on the nearest step, so 125.3 can show. A track
  without a beat grid keeps the fine steps, and a track loaded with the fader off centre keeps the fader's
  percentage until the fader moves. `RX3_TEMPO_WHOLE_BPM=0` turns this off.
- **RMX** **(fork)**: the BEAT FX tab reads RMX; a tap turns the BEAT FX / X-PAD strip into the RMX row: KEY | H,
  the X-PAD, KICK SNARE CLAP H.HAT, BPM | OD | X. Drag up or down on KEY for the pitch (a semitone per 12 px),
  tap it to reset it to 0. STATUS or a pad-mode key brings the player's panels back. While the row is up, BEAT LOOP
  pads play it: deck 1 pads 1..7 roll (1/16 to 4 beats), 8 HOLD; deck 2 pads 1..4 the sounds, 5 OVERDUB, 6 DELETE
  (hold), 8 HOLD. Details in [handoff/rmx/README.md](handoff/rmx/README.md).
- **USB mouse** (when no touch panel): left = touch, wheel = browse, right = BACK, middle = ENTER.

## USB keyboard

| Key | Action |
|---|---|
| ESC (hold 1 s) or Ctrl+C | Stop the player, back to the console |
| F5 | Restart the player |
| F12 | Diagnostic snapshot to `~/rx3-diag-<time>.txt` |

## Not mapped yet

FLX4 controls that send MIDI the bridge ignores (see [`ROADMAP.md`](ROADMAP.md), phase 2):

- SHIFT + CUE (jump to track start), SHIFT + jog touch, SHIFT + BEAT FX ON/OFF, SHIFT + BROWSE turn.
- SHIFT + pads in BEAT LOOP / BEAT JUMP mode (e.g. beat jump size).
- Standalone Keyboard, Key Shift and Sampler functions. Their controller layers are used for RX3 pad modes.
- SHIFT + LOAD on deck 1.

RX3 functions with no FLX4 control: MASTER TEMPO (key lock), REVERSE, beat FX on the MIC channel, MIC/AUX inputs,
recording. VINYL, SLIP and QUANTIZE have touch buttons; most of the rest is reachable in the firmware's own touch UI.
