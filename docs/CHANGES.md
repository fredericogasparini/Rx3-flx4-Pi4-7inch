# Changes in this fork

The base is mikayla-fox/Rx3-flx4-Pi4-7inch, `main` as of 2026-11-28 (the `handoff/` directory). Everything below came
after that. Unless a change says otherwise, it has been tested only in the PC emulator, not on a Pi.

## 1024x600 HDMI panel with USB touch

- `RX3_FIT=fit` keeps the firmware's 16:10 shape instead of stretching it. If 48 px or more of width are left over
  (1024x600 leaves 64 px), the picture moves to the left edge and the spare width on the right becomes a column of
  buttons. Without `RX3_FIT`, upstream's layout is unchanged.
- Touch calibration: `RX3_TOUCH_SWAP_XY`, `RX3_TOUCH_INVERT_X`, `RX3_TOUCH_INVERT_Y`.
- Single-touch USB panels that report `BTN_LEFT` count as touches. A USB panel that marks itself as a mouse or a
  tablet but has absolute axes is now treated as a touch screen.
- Fixed: the POWER OFF button rectangle used the horizontal scale for its height too.

## Sharper scaling

- `RX3_FILTER=area` and `RX3_FILTER=area-sharp` (in `scale-kernel.h`). Both use an exact area average. `area-sharp`
  also sharpens a little with a [-a, 1+2a, -a] kernel (a = 0.15). Only the rows that change are redrawn.
- At 1024x600 in fit mode, the measured sharpness goes from 11.5 with bilinear to 13.9. The PC numbers are in
  [sharpness-comparison.png](sharpness-comparison.png).
- On the PC it costs about 4x as much as bilinear. **Still to measure on the Pi.** The default is unchanged
  (bilinear).

## Touch UI (after wilfredilagan/full-touch-ui-xdj-rx3)

- Upstream's top rail is gone, so the firmware picture uses the whole panel.
- A side column has SOURCE, BROWSE, TAG LIST, PLAYLIST, SEARCH, MENU (hold it for UTILITY) and SHORTCUT. The
  button for the current screen is lit in the RX3's selection blue. Coming back from SOURCE lights the list
  screen you came from. If there is no spare width, the first five buttons go along the top of the picture.
- Fixed: typing on the SEARCH keyboard could turn the SEARCH button's blue off. The result count is drawn where the
  screen test looked for the grey header; it now looks in the gap between the AND icon and the recording timer.
- EJECT USBn on the SOURCE screen: hold it for 2 s. POWER OFF on the UTILITY screen: hold it for 3 s.
- VINYL, SLIP and Q (QUANTIZE) sit at the right end of each deck's title bar. Wilfred's version has MT here
  instead of Q. Each button lights from the firmware's own LED (ids 3, 11 and 12). A touch holds the deck's key.
  The buttons are drawn only where the firmware has drawn the title bar.
- The touch UI tells which screen is showing from the frame's pixels (`rx3_screen`). This was checked on
  24 screens captured from v1.19.
- QUANTIZE is on by default on both decks (`RX3_QUANTIZE=on`), on the Pi and on the PC.

## DDJ-FLX4

- Jog dead zone: lifting or shaking the FLX4 rocked the platters, which sent single -1 / +1 ticks in turn and nudged
  the decks. An untouched jog (side, or top not touched) now starts a rotation only once its ticks add up to
  `RX3_JOG_DEADZONE` (default 5 of 720 per turn) in one direction, with no gap over 0.2 s; then they go out at once,
  and every tick after that until the wheel has rested for 0.2 s (so a slow pitch-bend nudge stays smooth instead of
  coming out in jumps of 5). Scratching is not affected. `RX3_JOG_SCALE` and the new setting
  are now passed to the bridge on the Pi (`bridge-start.sh`; `RX3_JOG_SCALE` was documented but never reached it).
- The lights follow rekordbox:
  - In a playing loop, LOOP IN and LOOP OUT blink together every 1 s, in step on both decks and with PLAY, SYNC and
    RELOOP.
  - While one end of a loop is being adjusted, only that end blinks, every 500 ms.
  - A paused CUE blinks every 500 ms.
  - BEAT FX ON/OFF stays lit, because the FLX4 blinks it by itself.
- SHIFT + jog runs SEARCH << or >>. It changes direction with the jog and lets go 0.15 s after the jog stops.
- SHIFT + CUE/LOOP CALL 1/2X is CUE/LOOP DELETE. SHIFT + 2X is MEMORY, which stores the current CUE point.
- SMART CFX turns the selected COLOR FX on or off. Its LED follows the firmware's CFX lights.
- SHIFT + SMART CFX selects the next COLOR FX.
- The presenter shows the selected COLOR FX on the "Bars" row of the DECK 1 / DECK 2 boxes, in blue while the
  effect is on.
- SMART FADER is the RX3's CROSS FADER CURVE switch. The crossfader starts on THRU (off) with the light off, as the
  RX3 does; SMART FADER switches it to curve 2 (`RX3_XFADER_CURVE`) and back. The player shim no longer forces the
  crossfader to A/B at start.
- Unplugging the FLX4 and plugging it back in mid-set keeps what the bridge had chosen: the crossfader curve, each
  deck's pad mode, the COLOR FX and the BEAT FX. The bridge keeps them in the chroot's `/tmp/rx3-bridge-state`,
  which lives as long as the player. Before, the restarted bridge set the crossfader to THRU, the pads to HOT CUE
  and pressed FILTER again, which switched an active effect off. A new player still starts from the defaults.
- The channel level meters read like rekordbox's. The bridge holds the peak, because the firmware clears its level each
  time its own meter reads it. Each of the FLX4's 5 LEDs also gets its own dB threshold (-18, -9, 0, +6, +10), set
  from the CC values that light them. Before, a loud track at trim centre lit only 3 LEDs, and all 5 only at full
  trim.
- SHIFT + BEAT > is TAP, and SHIFT + BEAT < is AUTO. The FLX4's SHIFT reaches the firmware too, so the bridge lets go
  of it while it sends TAP or a CFX key.

## PC emulator (`pc/`, development only)

- `pc/run.sh` runs the player under qemu-user. It also runs this repository's presenter and touch bridge, built
  for x86-64, and a Python viewer window.
- Options: `--size`, `--fit` / `--stretch`, `--filter`, `--usb` and `--touch st|mt|mt-swap`. The `mt` modes fake a
  type-B multitouch USB panel (0..4095).
- `pc/run.sh` rewrites the chroot's `/dev/gpiodrv` (4096 bytes of 0x01) on every run, as `mount-rx3.sh` does on the
  Pi. The firmware writes zeros into it, and a zero left on pin 126 (USB over-current) hangs start-up (found by
  chaparro2001/Rx3-flx4).
- `pc/run.sh` empties the chroot's `/tmp` on every run, like the Pi's fresh tmpfs: the last run's LED table, bridge
  state and the firmware's own FIFOs and locks were read by the next run until replaced. It keeps the previous
  run's logs in `run.prev/` and refuses to start while another emulated player is still running.
- The player log names the LedManager the control shim found and after how many scans.
- Sound on the PC: with a DDJ-FLX4 plugged into the PC, `pc/pcaudio.c` copies the firmware's master and headphone
  blocks to two FIFOs in the chroot's `/tmp`, and `pc/audio-out.py` plays them on the FLX4, master on outputs 1/2 and
  headphones on 3/4 as on the Pi. The player is never held up by the PC side (non-blocking writes; with no reader the
  copy is dropped). Delay is about 20 ms of card buffer (`PC_AUDIO_MS`) plus the emulator's own. Only a backlog of
  more than three buffers is dropped (dropping every short burst was heard as clicks), and the headphones are paired
  with the master block for block, as the firmware writes them (timing them separately was heard as an echo and as
  clicks); `run/audio.log` counts drops and gaps. Under qemu it may click and drop out. `--no-sound` turns it off; `run/audio.log` has aplay's
  messages. `run.sh` now rebuilds `pcaudio.so` whenever `pcaudio.c` is newer.
- `pc/run.sh` passes `RX3_FW_IDLE_FPS`, `RX3_QUANTIZE`, `RX3_SEARCH_LATIN` and `RX3_TEMPO_WHOLE_BPM` from the PC's
  environment to the player (they used to be ignored there).
- `pc/Dockerfile` builds the image with the ARM cross compiler and qemu. `pc/build-hostbin.sh` builds the host
  helpers. `pc/test-layout.c` checks the layout and the touch mapping.

## Cleanup before publishing

- All code comments and docs are now in English. This README and the notes have been updated for this fork.
- Removed upstream's `handoff/legacy/` scripts and an old agent prompt. Removed some unused code from the presenter.
- The presenter and the touch bridge share a `struct ui_state` with a magic number, instead of a raw packed
  record. Each program sets the file up when the magic is wrong, so the start-up scripts only create an empty file.
- `vsync_ok` is now cleared when DRM vblank is not available.

## Upstream installer and docs

- Brought in mikayla-fox's root files: `install-rx3.sh` (one-command install or update on a Pi 4 or 5),
  `provision.sh` (optional Pi report and desktop-app cleanup) and `assets/RX3-Plymouth.png` (the boot image).
  `install-rx3.sh` now points at `handoff/` and has `--fit` and `--filter`.
- Brought in and updated her `INSTALL.md`, `KEYMAP.md`, `STATUS.md`, `ROADMAP.md` and `docs/PI4-INSTALL.md`. The
  fork's controls are marked "(fork)" in the key map, and the status separates emulator tests from upstream's
  hardware tests.
- New screenshots from the emulator at 1024x600 in `docs/screenshots/`.

## Firmware draws at 16 bpp (after salesforcedoc/rbpi4b)

- The player now draws in its own stock format, RGB565, instead of the 32-bit ARGB upstream patched in.
  `RX3_FW_BPP=32` (read when `build-rootfs.sh` builds the chroot) brings the old depth back. `patch-player.py` and
  `/etc/directfbrc` follow the setting, and `fbshim.c` reads the depth back from the player, so they always agree.
- The shim compares rows in 16 bits and widens only the changed ones to ARGB in the snapshot. The presenter, the
  touch bridge and the controller bridge read only the snapshot, so they are unchanged.
- The touch bridge and the controller bridge now read the snapshot instead of the live frame.
- The shim logs its compare-and-copy time, changed rows per frame and frames per 100 s, at 600, 1200, 2400... frames.
- In the emulator: the same picture, and about 6 % less CPU per frame (qemu on a PC hides the memory saving).
  rbpi4b measured 67 % of a core at 32 bpp and 36 % at 16 bpp on a Pi 4. **Still to measure here on a Pi.**
- `pc/fw-depth.sh 16|32` switches an already built PC chroot.
- The shim is built with NEON (`-mfpu=neon -mfloat-abi=softfp`, still call-compatible with the firmware). Its row
  compare and the 565 → ARGB widening, which run on the firmware's own drawing thread every frame, use NEON
  intrinsics; the C versions stay as the fallback (`RX3_NO_NEON`). Checked against them under qemu-arm for all
  65536 colours and a one-bit change at every byte of a row.
- The presenter converts to a 16-bit panel (what the Pi 4's HDMI framebuffer usually is) in a loop the compiler
  vectorises, instead of a per-pixel call: about 18x faster on the PC, the same output. Rotations 90/180/270 are
  unchanged.

## Search without accents (after Tratosca/rx3-toolkit)

- SEARCH ignores accents: typing NINO finds NIÑO, CAFE finds Café, ACAO finds Ação. The firmware compares the
  query and each title through `shape()` (0x1644fc), which only upper-cases a-z. At start-up the control shim
  replaces it with a version that also folds the Latin-1 letters (U+00C0..U+00FF) and Ÿ to plain capitals, one for
  one. The idea and the hook point come from the search-latin module of
  [Tratosca/rx3-toolkit](https://github.com/Tratosca/rx3-toolkit) (MPL-2.0); the code here is our own.
- It is installed only when the function's first two instructions are the v1.19 ones. `RX3_SEARCH_LATIN=0` turns it
  off. Checked under qemu-arm against the original for every UTF-16 unit, and in the emulator with a real library.

## Idle screens at 10 fps

- `RX3_FW_IDLE_FPS` now defaults to 10 (upstream: 20). Once a screen has been static for 10 frames (no frame changing
  24 rows or more), the shim holds each frame to 100 ms; the first busy frame (a playing waveform, a scrolling list)
  returns to the firmware's own rate, so playback is unaffected. A small change on a static screen, such as a
  blinking light, now waits up to 100 ms instead of 50.

## Tempo fader in whole BPM

- The TEMPO fader steps through whole BPM (124.0, 125.0, 126.0...) instead of the firmware's 0.02 % (±6 %) or
  0.05 % (±10/16 %) steps. The centre gives the whole BPM nearest the track's own. In WIDE the firmware's step is
  0.5 %, so the fader lands on the step nearest each whole BPM.
- A runtime hook in `control-shim.c` on `DjEngineIF::setTempoSlider`. It reads the track's BPM and the deck's range
  and moves the fader position to the firmware step nearest the whole BPM. The rounding was checked over every
  14-bit fader position, all four ranges and several BPMs, with an ARM harness under qemu.
- A track without a beat grid keeps the fine steps. A track loaded with the fader off centre keeps the fader's
  percentage until the fader moves. `RX3_TEMPO_WHOLE_BPM=0` turns it off.

## Track-loaded wave on the pads

- When a deck finishes loading a track, the FLX4 plays its own "track loaded" wave along that deck's pad mode
  buttons and pads, as rekordbox does (note `0x9F`, deck - 1, `0x7F`; message from Mixxx's FLX4 script).
- `control-shim.c` counts finished loads per deck (`DjEngineIF::isLoaded` and `isLoading`) and publishes the counts
  after the level meters in `/tmp/rx3-leds`. The bridge plays the wave when a count changes, so replacing a track
  plays it too.

## Status badge in the side column

- A slot at the foot of the side column shows the worst problem, read every 2 s, and stays empty while all is well:
  AUDIO STOP (the firmware's audio thread stopped writing), LOW POWER (under-voltage), CPU SLOW (throttling), HOT
  (amber from 75 °C, red from 80 °C, where a Pi 4 throttles).
- The presenter reads `/sys/class/thermal/thermal_zone0/temp`, the Pi firmware's `get_throttled` (bits 0 and 2) and
  `<chroot>/tmp/rx3-audio`, which `control-shim.c` now writes when the audio stops and starts again. The column's
  gaps shrink a little to make room (20 px to 13 px at 600 px high).
- `RX3_STATUS_TEST=warm|hot|throttled|power|audio` shows one badge, to check the look.

## Fewer SD card writes

- The rx3 logs go to `/run/rx3` (RAM) by default (`RX3_LOGDIR`). `install.sh` adds a tmpfiles rule that creates
  the folder at boot, keeps the system journal in RAM (32 MB), and warns if swap is a file on the SD card.
- `rx3-controller.log` logs only events. `RX3_BRIDGE_LOG=1` brings back every MIDI message and key, which is tens
  of MB in a busy set.
- `rx3-player.log` stops growing at `RX3_LOG_MAX_MB` (20). Past that the output is read and dropped, so the player
  never blocks.
- The watchdog reads the shim's `/tmp/rx3-audio` instead of looking for a line in the player log, which the cap
  could cut off.
- During a set the SD card is now written only for the player's settings (`root/settings/XdjSettings.dat` in the
  chroot) and the sticks' cue and analysis edits (`RX3_USB`). Both have to survive a reboot. A read-only system
  with a data partition was considered and not done.

## Guide for contributors and agents

- `AGENTS.md` (read by Claude Code through `CLAUDE.md`): the rules (no Pioneer material in git, never flash), the
  layout, recovering and unpacking the firmware, how to change the player (static patches and runtime hooks),
  the PC emulator and the checks before a commit.

## Labels in the firmware's style (after wilfredilagan/full-touch-ui-xdj-rx3)

- The presenter's labels (VINYL / SLIP / Q, CFX and its effect, EJECT, POWER OFF, the status badge) use Liberation
  Sans Regular, sized by capital height to match the firmware's own labels as measured on the deck screen (9-10 px
  small labels, 13 px toggle buttons, 16 px values), with half a pixel between letters at the small sizes. The
  firmware's fixed labels are images in a Helvetica-like face; its bitmap font (`NS_FONT_ID_ISO8859_w.bin`) is used
  only for dynamic text such as titles, and matched the labels less well. DejaVu Sans is the fallback, and
  `install.sh deps` now installs `fonts-liberation`. Each label is rendered once and kept, where FreeType used to
  render it on every frame that touched its rows.

## Deck title scrolling: tried and taken out

- Long deck titles scrolled while the deck played (after wilfredilagan/full-touch-ui-xdj-rx3: the shim moved the
  firmware's title text object and called `ui_com_draw_RefreshObject`). That function draws at once in the calling
  thread, and the firmware's own drawing waits for it: in the emulator its frames stalled for 0.3-0.7 s several
  times a minute while a title moved, even at a third of the calls. With the scroll off there were no stalls, so it
  was removed. A version that redraws from the firmware's own drawing thread could come back later.

## Review fixes

- Jog dead zone: once a turn has passed it, the zone stays open until the wheel rests for 0.2 s. Before, the jog's own
  0.08 s idle stop closed it again, so a slow nudge on the side ring went out in jumps of 5 ticks and lost the last
  1-4 ticks of each nudge.
- The bridge saves its state (`/tmp/rx3-bridge-state`) under a lock: the MIDI thread and the light thread both write
  it, and a torn file made a restarted bridge reset the crossfader, pads and effects of a running set. A state file
  of the wrong shape is ignored instead of stopping the bridge.
- Presenter labels longer than the cache key (23 characters) are drawn from their full text instead of matching
  another label that starts the same way.
- Checked and left as is: `put_loads` in `control-shim.c` passes the engine pointer to `DjEngineIF::isLoaded` /
  `isLoading`, but both ignore it and read the PlayEngine at 0x011497d0, which the shim checks first.

## The RMX (after the XDJ-RX3 Toolkit)

- `handoff/rmx/`: an RMX-1000 style remix effect on the MASTER output, as a library preloaded into the player
  (`librx3_rmx.so`). It is derived from the [XDJ-RX3 Toolkit](https://rx3.marcocinquantasei.com) 1.42 (MPL-2.0): its
  core and its RMX-1000 Roll module. Everything else the Toolkit carries was left out: the module framework and
  loader, the browse service, the OSC, the master roll, the KEY knob mode and the opt-in chain tempo. What remains is one core (hooks, keys
  and pads, the master bus, the screen) and one module.
- The BEAT FX tab reads RMX and shows one row in the BEAT FX / X-PAD strip: KEY | H, the X-PAD, the four sounds,
  BPM | OD | X. KEY is changed by dragging up or down on it (a semitone per 12 px, after 10 px of slop, so a
  finger fits), and a single tap resets it to 0. The X-PAD is 65 px tall; the other controls keep 39 px.
- The row is drawn by the player's own renderer. The tab artwork and the lettering are generated at build time by
  `rmx/make-assets.py`, from the player's `imagedata.dat` and Liberation Sans, so nothing from the firmware is
  stored in the repository. `patch-player.py` raises the image lookup's bound (0x1d192c) so the private images are
  found.
- The second page (BPM): QUANTIZE is one on/off button, + and - of the tempo repeat while held, the tempo buttons
  are wider (the page has its own shares of the row) and `>` takes you back. OVERDUB is labelled OD, with more room
  for the BPM button.
- The tempo hint from the MASTER deck now works: the Toolkit's version never found the deck's BPM; it is read from
  the master deck directly.
- The controller bridge puts the AUX selector on PORTABLE (which arms the RMX) and makes the MIC LEVEL knob the RMX's
  level (`RX3_RMX_LEVEL_CC`, `0x05`).
- `RX3_RMX=0` leaves the player as it was. `build-rootfs.sh` compiles the library, makes the artwork and copies the
  sounds; `rx3-start.sh` and the emulator preload it and pass the `RX3_RMX_*` settings on.

## Jog scaled to the RX3's jog size

- The FLX4's jog (111.6 mm, Pioneer's spec) is smaller than the RX3's (153 mm, the DDJ-800's jog). Ticks used to map
  by angle, a turn for a turn, so the same distance under the hand moved the track 1.37x as far as on the RX3 and the
  jog felt too sensitive. `RX3_JOG_SCALE` unset or empty now scales by the diameters (0.73 for the FLX4; `jog_mm` in
  `controllers.py`); `1` gives the old mapping. The default in `rx3-env.sh` was `1` and is now empty.
- A scale below 1 no longer drops slow turns: the fraction of a tick (and of a position pulse) left over is carried
  to the next one. Before, `int(1 * 0.73)` sent nothing.

## Browsing from the controller

- The BROWSE knob push in a list of tracks (a playlist, a folder's tracks) goes back a level, as SHIFT + push does,
  instead of opening the track's menu. A runtime hook in `control-shim.c` on `BrowseEnter` (0x101b84) acts only when
  the knob called it (`UiKey_EncoderPush`), so a touch on a track still opens its menu. `RX3_BROWSE_BACK=0` turns it
  off.
- SHIFT + LOAD on deck 2 (FLX4: note 0x7A on MIDI channel 7) closes the screen that is up and goes back to the decks:
  the bridge taps BROWSE (with the firmware's SHIFT let go) until the deck screen is back, at most three times.

## Top bar without a side column (1280x800)

- Where the panel has no spare width (1280x800, the firmware's own size, and any stretched panel), the touch buttons
  sit in one top bar, in the same place on every screen (deck, browse, SEARCH, SOURCE, UTILITY, SHORTCUT): x 784..1176,
  y 4..48 in firmware pixels, from just right of the SEARCH screen's search field to just left of INFO. They cover the
  result count, the AND filter and the recording timers. The SEARCH screen's column of buttons under the SEARCH tab is
  gone, and on the deck screen the bar moved right from x 690..965.
- A sixth button, the side column's MENU gear: held, it opens UTILITY (the firmware times the hold); it is lit while
  UTILITY is up. SHORTCUT stays on BROWSE held, now for 0.5 s instead of 2 s, like the
  firmware's own MENU hold (UTILITY appeared 0.46-0.52 s after the touch, measured in the emulator).
- The buttons are 62x44 instead of 52x36. The bar has a backing in the header's own colour, so nothing shows between
  the buttons.
- POWER OFF on the UTILITY screen moved left of the bar (x 546..776).
- The status badge (AUDIO STOP, LOW POWER, CPU SLOW, HOT nn C) is a thin strip over the bottom 12 rows of the picture,
  full width, drawn only while something is wrong.
- With a side column (1024x600 with `RX3_FIT=fit`) nothing changed.

## Still to check on a Pi

- The 1024x600 HDMI panel: EDID, `RX3_DISPLAY=hdmi` and the USB touch axes.
- The presenter's CPU at 60 fps with the default bilinear filter.
- POWER OFF, and EJECT with a real stick (holding it, then removing it).
- The new FLX4 combos and the VINYL / SLIP / Q buttons with the real firmware timing.
- `install-rx3.sh` with `--fit fit`.
- The CPU saving of the 16 bpp firmware depth.
- The RMX: its CPU on the audio thread, and the sound on the FLX4.
