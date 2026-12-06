# XDJ-RX3 firmware 1.19 on Raspberry Pi — engineering notes

Findings about the firmware and the host side, newest first in "This fork" and then the upstream log
(mutlisensor/Rx3-flx4 and mikayla-fox/Rx3-flx4-Pi4-7inch, started 2026-09-10 on a Pi 5, host and user `rx3`).
The upstream sections are kept as written: the older ones describe layouts that were replaced since (the
1920x1200 canvas, the sidebar, the top rail). For installing and using this fork, see the README.

## This fork (2026-12)

- Firmware LED ids (`PcControlLedData::LedDefID2Text`, table at 0x4de050, id = table index + 1), per deck in
  /tmp/rx3-leds: 1 Play/Pause, 2 Cue, 3 Vinyl, 4 Sync, 5 Master, 6 MasterTempo, 7 LoopIn, 8 LoopOut, 9 Reloop,
  10 Reverse, 11 Slip, 12 Quantize, 14 HotCue, 15 AutoBeatLoop, 16 SlipLoop, 17 BeatJump, 18-25 Pad1-8, 26 Jog,
  27 JogCenter, 28 CueMarker, 29 Load, 30 LoadIllumi, 41 CfxFilter, 42 CfxSweep, 43 CfxDubEcho, 44 CfxNoise,
  45 CfxCrush, 46 CfxSpace, 47 Tap, 48 EffectOnOff, 50 HeadphoneCue, 51 MasterCue, 54 LvMeter. Quantize (12) is
  there for both decks. The CFX lights are 1 for every effect that can be picked and 2 (blinking, 250 ms) for the
  one that is on.
- SHIFT on the FLX4 is passed on to the firmware (key 0x4103 on the deck's channel), so a SHIFT combo that stands
  for an unshifted RX3 key has to let it go while it sends: TAP (0x4492) sent with SHIFT held is AUTO.
  controller-bridge.py `unshifted()` does that for TAP and for the CFX keys.
- MEMORY (0x4125) stores the deck's current CUE point, not the playing position (as on the CDJs): set a CUE, then
  MEMORY. DELETE (0x4124) removes the memory point the paused deck sits on.
- SEARCH << / >> (0x4120 / 0x411f) are held keys: the bridge holds one while the shifted jog turns.
- COLOR FX shown on screen: the bridge writes "<NAME> <on>" to <chroot>/tmp/rx3-cfx; the presenter draws it on the
  "Bars" row of the DECK 1 / DECK 2 boxes (y 174 and 395, x 11-178), only where the box's row separators are.
- VINYL / SLIP / Q touch buttons: at the right end of each deck's title bar (y 584-633), lit from LED ids 3, 11, 12.
  The touch holds the deck's key (0x4104, 0x4110, 0x410b) while the finger is down.
- VU meters:
  - LevelMeter::THRESHOLDS_ (0x4232bc) are peak amplitudes per dB, with 0 dB at 0.0886 (-21 dBFS, GAIN_ADJUST_DB
    21.04). The channel's peak is held until the RX3's own meter reads it: ui::Mixer::checkLedStat calls
    clearInputChLevels after every read. A read from outside therefore finds anything from the peak down to silence:
    a loud track at trim centre read every 5 ms spread from -25 to +15 dB, mostly +4..+8. The bridge holds the peak
    (falling 30 dB/s).
  - The FLX4's 5 meter LEDs light from CC 0x02 values of about 37, 64, 86, 100 and 118 (pc/flx4-meter-sweep.py).
    rekordbox lights all 5 on a track that the RX3's scale puts at +8 dB (8 of its 11 segments), so the bridge maps
    the dB straight to the LEDs: -18, -9, 0, +6 and +10 dB.
  - ui::Mixer::MonoLvMeter::midi2LedValue (0x2d26a8) turns a meter value from rekordbox into the RX3's 11 segments:
    0 up to 59, then one segment from 60, 65, 70, 75, 79, 84, 89, 94, 99, 104 and 109. Sending the RX3's steps in that
    scale lit only 3 of the FLX4's LEDs, so that scale is not the one the FLX4 is driven with.
- Crossfader curve switch: key 0x6018 (FaderCurveSW), op 5, value = uif::IKeyInput::SW_FADER_CURVE.
  XFaderInnards::onEv_FaderCurveSwitched: 0 = THRU (both channels' assign THRU), 1 = curve 1, 2 = curve 0,
  3 = curve 2 (DjEngineIF::setCrossFaderCurve), each also assigning CH1 = A and CH2 = B.
- Headphone CUE on channel 1 is on at every start: that is the firmware's default, not stored in XdjSettings.dat.



## Display: Touch Display 2 (DSI) and HDMI

- The Pi 5 firmware auto-detects the 7" Touch Display 2 (`display_auto_detect=1`, nothing added to
  config.txt): connector `DSI-2` on `card0` (drm-rp1-dsi), native 720x1280 portrait, 32 bpp, its own
  `/dev/fbN` (`drm-rp1-dsidrmf`) separate from the vc4 HDMI card. Touch is a Goodix GT911 on i2c-11,
  `ID_INPUT_TOUCHSCREEN=1`, axes 0..719 x 0..1279 in panel orientation, type-B multitouch.
- `rx3-env.sh` sets `RX3_FB` to the DSI framebuffer when one exists, else the first `/dev/fb*`;
  `RX3_ROTATE` (0/90/180/270 clockwise) overrides the default of 90 for portrait panels, 0 for landscape.
  Both go in the optional `rx3.conf`, which every script sources. Framebuffers exist only for displays
  connected at boot.
- `pi-controls.h` holds the one geometry used by both binaries (`make_layout`, `panel_to_canvas`): the
  1920x1200 canvas is letterboxed and rotated onto the panel, and the touch bridge maps a touch through
  the same table, so the earlier 10 % long-axis error (bridge mapped the full 1280 px while the picture
  was 1152 px) is gone. Mounted on the FLX4 the TD2 wants rotate 90 (the default; the desk setup before that used 270).
  Rotate 90 puts the canvas's left edge at the panel's top edge (turn the panel
  anticlockwise to read it); 270 is the other way round.
- 7inch branch: no 1920x1200 canvas any more. `make_layout` gives logical = panel-upright size, a sidebar of
  LW/10 px on the right, and the firmware scaled by min((LW-col)/1280, LH/800) with bilinear tables
  (sx0/fx, sy0/fy, 8-bit weights, packed 0x00ff00ff maths). Frame change detection = FNV hash of every 61st
  word of the chroot fb + button/cursor state. FBIO_WAITFORVSYNC works on the DSI fbdev (59.9 Hz measured);
  a vsync that returns instantly falls back to a timer. Measured on the Pi 5/TD2: ~8 % of a core idle,
  ~62 % with a deck playing (firmware repaints ~38/s), the firmware itself ~54 %.
- The FLX4 covers everything the old on-screen mixer did (bridge: fader 0x13, cross 0x1F, hpmix 0x0C,
  hplv 0x0D, masterlv 0x08, hpcue note 0x54), which is why the 7inch layout drops it.
- Old layout note: on the TD2 the firmware UI ended up 960x600 px in a 1152x720 picture. `--replay` (rx3-tap.py) and
  `--mouse` feed canvas coordinates directly, independent of the panel.

## Phase 1 (2026-10-09)

- Stick names: UsbMountManager::run (0x320a28) asks libblkid for TYPE and LABEL of "/dev"+partition and keeps them,
  but the SOURCE list (SetDeviceList 0x1c88ec and the touch-panel SourceSelect) draws the slot name; even a label
  libblkid returns natively (FLOWRENS, vfat) is not shown. The chroot's libblkid returns nothing for exFAT.
  DEVSETTING.DAT has no name field (brand, writer app/version, settings bytes). So usb-attach.sh writes the host's
  label to <chroot>/tmp/rx3-labels/usbN (the touch UI uses those files to tell which stick a SOURCE row is).
- Quantize: UiSetQuantizeOnOff(deck index 0/1, on) (0xfe184) -> PlayerSkeleton::setQuantizeOnOff, which posts a
  message to the UI thread when called elsewhere. A stick's MY SETTINGS sets it per deck on load
  (TotalMySet_UtilityPac_Unpac), so rx3-start.sh sends key 0xFFFE after attaching and the control shim applies
  RX3_QUANTIZE (default on in this fork). Firmware LED id 12 (Quantize) exists for both decks.
- Loop/FX LED states (firmware): LOOP IN/OUT 1 (lit, "available") when idle; looping: IN 2 (300 ms blink), OUT 3;
  LOOP OUT again = out-adjust: OUT 2 (150 ms), IN off; RELOOP/EXIT (id 9) 1 once a loop is stored. FX ON/OFF (id 48)
  1 idle, 2 (250 ms) while on. The bridge lights loop in/out and FX only for states 2/3, rekordbox-style: a playing loop
  blinks IN and OUT together every 1 s (SHARED_BLINK_MS), in step across both decks and with any blinking PLAY/CUE/
  SYNC/RELOOP/headphone cue (the RX3 blinks PLAY/CUE at 500 ms when paused; the FLX4 does not blink those itself),
  except CUE, which blinks every 500 ms (CUE_BLINK_MS) like the FLX4's own BEAT FX blink; adjusting either end (LOOP IN
  again: IN 2 at 150 ms, OUT off) blinks that end alone every 500 ms; FX ON/OFF is just held lit, since the FLX4
  blinks it by itself (blinking it from the host too gave a double blink and a pause).
- Watchdog (rx3-watchdog.sh, unit rx3-watchdog): 60 s grace, then every 5 s: player gone, or a new "audio thread has
  stopped writing" line not followed by "writing again" within 5 s -> systemctl restart rx3. Tested: kill -9 ->
  new player in 10 s; fake stall line -> 15 s.
- /dev/gpiodrv: bind of /run/rx3-gpiodrv (4096 x 0x01), like /dev/fb0.
- Jog position (2026-10-09): PlayerInnards::onKey_Jog (0x302c9c) takes IKeyInput+16 (the command's float) as jog
  speed -> setJogSpeed, and IKeyInput+20 (the command's LAST int, "extra") as an absolute pulse position ->
  setJogPulse -> JogPulse::update (wrapping 16-bit counter, wrap threshold JOG_POS_TH_ 64383) -> the current
  receiver's notifyPulse. 6480 pulses per rotation (SEC_PER_ROTATION 1.8 s, SAMPLE_PER_PULSE 12.25). Receivers:
  LoopAdjust (loop in/out adjust: loop point moves in 294-sample steps, MIN_LOOP_WIDTH 294), AudiblePause, scan,
  vinyl mode. The bridge used to put the tick delta in "value" and 0 in "extra", so the pulse position was always 0
  and the jog did nothing in loop adjust (gdb on the chain confirmed pos=0). Now it keeps a per-deck position
  (+9 pulses per FLX4 tick, 720 ticks/rotation) in "extra". FIFO test: 1080 pulses -> ~300 ms of loop length.
- query (rx3-control.py query) now also prints loopN looping/inadj/outadj/adjtime (adjtime = loop length in ms while
  adjusting).

## Heat (2026-10-08, perf branch)

Measured with `vcgencmd pmic_read_adc` (VDD_CORE current x volt, 15 s averages), Pi 5, FLX4, TD2:
- gui_task draws the whole screen every ~18.4 ms whatever changed: 33 % idle deck screen, ~55 % library/paused,
  61 % playing at 2.4 GHz. It paces itself: draw, FBIO_WAITFORVSYNC (shim frame_done), nanosleep(rest of period).
  So sleeping in frame_done slows it down with no other effect.
- frame_done now compares rows (32-byte XOR, ~1 ms) and copies only changed ones into the snapshot, stamping
  rowseq[y] (fb-frame.h, page after the seq word, magic "ROWS"); seq only advances (and the presenter is only woken)
  when something changed. Pacing: a frame is busy if >= 24 rows changed; after 10 non-busy frames each frame is held
  to 1/RX3_FW_IDLE_FPS (20). Counting any change as busy did not work: the library screen changes a few rows ~5x/s.
- fb-present reads rowseq instead of hashing 4 MB per frame and copies only changed bands to the panel (spans of
  panel columns at rotate 90/270): 12 % -> <1 % idle, 27 % -> 18 % playing.
- CPU cap (rx3-start.sh, RX3_CPU_MAX_MHZ, restored by rx3-stop.sh on a real stop), playing: 2.4 GHz 2.58 W,
  2.0 GHz 2.07 W (gui 72 %), 1.8 GHz 1.92 W (gui 77 %). "performance" governor: no gain, more idle heat.
- Results at 2.0 GHz: deck screen empty gui 12.5 % core 1.31 W; library 23.5 %; deck loaded paused 23.5 %;
  playing 71 % 2.06 W; library while playing 44.5 % 1.88 W. RX3_FW_FPS=30 playing: gui 36 %, 1.61 W; 40: 49.5 %.

## Search without accents (2026-12-06)

- shape(dst, src, n) at 0x1644fc (local symbol; callers IsMatchSearchTarget 0x164230 and
  IsMatchSearchTargetNarrowDown 0x164018) copies up to n UTF-16 units until a NUL, a-z -> A-Z, returns the count.
- control-shim.c's constructor checks the first two words (0xe24dd018, 0xe58d000c), makes the page writable, writes
  "ldr pc, [pc, #-4]" + the address of shape_folded() over them, restores R-X and flushes the cache (ARM cacheflush,
  0xf0002). shape_folded() is the same loop plus a Latin-1 fold table. Hook point from Tratosca/rx3-toolkit's
  search-latin module.

## SD card writes (2026-12-06)

- What the firmware writes in the chroot: only root/settings/XdjSettings.dat (6 KB, MY SETTINGS and preferences),
  found by listing files newer than a marker after an emulator session; /tmp and /dev are tmpfs or bind mounts.
- Stick edits are not written to the stick: fuse-overlayfs puts them in $RX3_USB/<key>/upper on the SD card.
- Logs: RX3_LOGDIR=/run/rx3 (tmpfiles.d rule from install.sh, plus mkdir in rx3-start.sh). journald
  Storage=volatile, RuntimeMaxUse=32M (/etc/systemd/journald.conf.d/rx3.conf). The player's output goes through
  rx3-start.sh log_capped: head -c, then cat > /dev/null, so the player never gets SIGPIPE.

## Status badge (2026-12-06)

- fb-present.c status_poll() every 2 s: thermal_zone0 (>= 75 C amber, >= 80 C red), /sys/devices/platform/soc/
  soc:firmware/get_throttled (bit 0 under-voltage now, bit 2 throttled now; missing = ignored), and
  <chroot>/tmp/rx3-audio ("stopped" / "ok", written by control-shim.c watch_audio). Drawn into the chrome under the
  side column (pi-controls.h ui_col_status_rect); a change forces a redraw even on a still screen.
- RX3_STATUS_TEST=warm|hot|throttled|power|audio forces one (temperature shown as 81 C when the PC has none).

## Track-loaded wave (2026-12-06)

- FLX4 note 0x9F, channel byte = deck - 1, 0x7F plays the controller's own load animation (a wave along the pad mode
  buttons and pads); 0x00 resets it, so the bridge sends 00 then 7F. Needs the keep-alive running like every LED.
- /tmp/rx3-leds now ends with two u32 load counters after the two levels: control-shim.c put_loads() counts each
  "isLoaded && !isLoading" rising edge (DjEngineIF 0x4518c / 0x4523c), only once the PlayEngine (0x011497d0) exists.
  LED Load (29) is lit on empty decks too, so it cannot tell a loaded deck.

## Tempo fader in whole BPM (2026-12-06)

- DjEngineIF::setTempoSlider(ch, float s) at 0x45e6c has one caller, PlayerInnards::onKey_TempoSlider (key 0x4109,
  op 5). It ends in PlayEngine::setTempoSlider (0x5dd70) on the engine whose pointer is at 0x011497d0.
- Tempo::setSliderPosition (0x79ec0): tempo x100 = trunc((float)(s * A) * C * 100) * B, from Tempo::STEP_TBL_
  (0x41c8b0, 16-byte entries {int A, int B, double C}) indexed by Tempo+8 (range; raised to Tempo+40 when Tempo+36 is
  set and Tempo+37 is not): {6,2,.5} {10,5,.2} {16,5,.2} {100,50,.02}. |s| > 1 is rejected.
- The screen shows the BPM as (x100 + 5) / 10. DjEngineIF::getPlayerBpm(ch, flag) at 0x4aca0 returns BPM x 100, or -1
  without a beat grid (PlayerInnards::getStat calls it with both flags): false = the track's BPM, true = the playing
  one (checked in the emulator: 127.00 and 123.01 / 124.00 / 124.99...). UiHid_GetOriginalBpmx100 (0x125734) returns
  0 here: it belongs to the PC/HID control mode. Player = PlayEngine+12 vector[ch], Tempo = Player+0xe94.
- control-shim.c checks the first two words (0xe92d41f0, 0xe1a05001) and jumps to set_tempo_whole().

## Controller replug keeps the bridge's choices (2026-12-06)

- controller-hotplug.sh restarts only controller-bridge.py when the same controller returns. The bridge's own
  choices (pad_mode/rx3_mode, cfx_index, beatfx_index, xfader_on) go to $RX3_ROOT/tmp/rx3-bridge-state (JSON) on
  every change; a bridge that finds it skips the start-up THRU, the HOT CUE selection and the FILTER press, and
  relights from it. $RX3_ROOT/tmp is a tmpfs mounted per player start (mount-rx3.sh), so a new player starts clean;
  pc/run.sh removes the file instead.

## Firmware depth 16 bpp (2026-12-06)

- Stock rbp asks DirectFB for DSPF_RGB16 (DS_HW_Core_Layer_Create, movw/movt r3 at VA 0x1a3ab8 / 0x1a3ac0:
  0xe3003801 / 0xe3403020); upstream patched it to DSPF_RGB32 (0xe3003c03 / 0xe3403040). RX3_FW_BPP (default 16)
  picks one in patch-player.py and the matching depth/pixelformat in /etc/directfbrc (build-rootfs.sh).
- fbshim reads the word at 0x1a3ab8 to learn the depth. At 16 it reports a 1280x800x16 RGB565 fb, keeps a private
  16-bit shadow for the row compare, and widens changed rows (bit replication, alpha 0xff) into the ARGB snapshot
  at RX3_FB_SNAP, so fb-present / touch-bridge / controller-bridge see the same layout at either depth.
- PC (qemu-user, deck screen, both decks playing): 32 bpp 180 % at ~59 fps; 16 bpp 141-163 % at 50-56 fps, about
  6 % less per frame. rbpi4b on a Pi 4: 67 % -> 36 % of a core. Their known artifact (deck-1 bottom strip right
  edge faint) was not seen here; the grey band at the panel bottom on some screens is the firmware's, at 32 too.
- The shim is now built -mfpu=neon -mfloat-abi=softfp (core-register calls, like soft-float; the float maths in
  control-shim now runs on VFP instead of __aeabi_f* calls). bytes_differ (64 bytes per step) and widen_row
  (vshrn/vst4, 8 px per step) are NEON; RX3_NO_NEON builds the C reference. Watch "compare+copy avg us" in the
  player log on the Pi.
- fb-present: row_to_565 is a branch-free loop for rotation 0 to a 16-bit fb, vectorised at -O3 (PC: 0.50 ms ->
  0.03 ms per 1024x600 frame).

## Button lights from the firmware (2026-10-01)

- The firmware's panel LEDs normally go to two panel microcontrollers over SPI (/dev/subucom_spi1.0, 2.0 + _rdy3/4).
  Here those are FIFOs nobody answers, so nothing is ever sent, but the state is still computed:
  ui::PanelComController::timerCallback (0x2dd6a4, UiMain, every 20 ms) calls LedManager::refStates (0x33e2c8) on the
  LedManager at PanelComController+88, then MainGpioLed::controGpio (writes /dev/gpiodrv) and sendPanelConData.
- LedManager+48 is the published uif::LedStat: +4 u16 used, +8 Led[] (44 bytes each), +12 u16 ids (62), +14 u16
  slots per id (2 = deck 1, deck 2), +16 u16 index[id*slots + deck-1] (0 = unlit, else 1-based Led). Led: +16 state
  (1 lit, 2 blinking), +20 brightness (0 full, 1 dim), +28 blink period ms, +40..42 RGB. LedStat::update memsets and
  refills fixed buffers (no realloc), so a reader can only see a blank table for a moment.
- Ids (PcControlLedData::LedDefID2Text, table at 0x4de050): 1 Play, 2 Cue, 4 Sync, 5 Master, 7 LoopIn, 8 LoopOut,
  9 Reloop, 11 Slip, 12 Quantize, 14 HotCue (pad mode; white = HOT CUE, e6ff00 = GATE CUE), 15 AutoBeatLoop,
  17 BeatJump, 18-25 Pad1-8 (hot cue colour, dim = empty), 41-46 CFX, 48 FX on/off, 50 HeadphoneCue, 51 MasterCue.
- control-shim.c finds the PanelComController by its vtable (0x4cfb10) in its own rw-p mappings, which it reads from
  /hostproc/self/maps (a real procfs mounted by mount-rx3.sh; the chroot's /proc is the firmware's fake one), and
  publishes ids 0-63 x 2 decks to /tmp/rx3-leds (header "RXL1", seq; 8 bytes each) when two reads agree.
- controller-bridge.py drives the FLX4 from it: play 0x0B, cue 0x0C, beat sync 0x58, loop in/out 0x10/0x11,
  headphone cue 0x54 per deck; pads 0x97/0x99 at the note base of the FLX4's pad layer (hot cue 0x00, beat loop
  0x60, beat jump 0x20). FLX4 pads/buttons are single-colour on/off (Mixxx sends 0x7F/0x00 only).
- The FLX4 pad layer follows the mode button the host lights: the old bridge sent HOT CUE/BEAT LOOP/BEAT JUMP straight
  to the firmware as keys (toggling HOT CUE <-> GATE CUE each press) and never relit the mode buttons, so after PAD FX
  or SAMPLER the pads stayed on 0x10/0x30 notes and did nothing. Mode presses now relight the buttons and press the
  RX3 mode key only on evidence (another mode lit, or GATE CUE when HOT CUE is wanted): at start-up the firmware's
  mode lights are blank for a moment, and reading that as "not in HOT CUE" toggled both decks into GATE CUE.
- Headphone CUE: the firmware always starts with channel 1's on (LED id 50; not kept in XdjSettings.dat, which is
  unchanged after turning it off), as on the real unit; left as is.
- FLX4 mixer channel (0x96): MASTER CUE is note 0x63 (the bridge had it as SMART CFX), SMART CFX is note 0x00.
  MASTER CUE -> firmware key 0x4407 (channel 0), LED id 51 slot 0 -> 0x96 0x63. SMART CFX steps the colour FX.
- VU meters: DjEngineIF::getInputChLevelMono(EnMixerInput) (0x50170, `this` unused, engine 0x11493c0) returns the
  channel level in dB (INT_MIN = silence): InputChannel+88 holds the L/R peak, matched against
  LevelMeter::THRESHOLDS_. The shim appends both channels' levels (int32) after the LED table; the bridge turns them
  into the RX3's own meter steps (MonoLvMeter::calcLedValue's table 0x4ce780: 0 below -24 dB, ~3 dB a step, 11 above
  +14 dB). This fork maps the level onto the FLX4's own 5 LEDs instead (see "This fork").
- 2026-10-02, once: JuceALSA spun in a SIGSEGV loop in playengine::BeatSync::checkPrecision (0x7c404, [[sp+12]+4]
  is null, +0x24 read; the firmware's handler returns to the faulting instruction), ~32 000 faults/s, all audio gone
  until restart. Not reproduced in four attempts (incl. faders/trims/master cue/hot cues, 12-round soak). The shim
  now logs "audio thread has stopped writing" when writes stop for 3 s.

## Start-up: controls dead, sticks late (2026-09-30)

Boot probe (screen + SOURCE key every ~9 s + per-thread CPU), before -> after:
- The FLX4 comes up wedged at power-on most boots (usb 3-2 enumerates with no Product string). rx3.service only
  starts at ~12.7 s (network-online), then waited until wait=10 to cut USB_VBUS_EN, which also drops both sticks:
  player 31 s -> 22 s. Now the first cut happens on the first iteration when uptime >= 10 s.
- control-shim: the FIFO loop only started after engine wait + sleep(5) + routing + the 0x9000 key-name dump, ~9 s
  after the player (41 s uptime); presses before that queued and replayed together, so SOURCE twice = open+close =
  "nothing happened". Routing and the dump now run on a second thread: input live ~26 s uptime.
- USB: "sleep 8" then serial attach with "sleep 2" each: sticks at 47/51 s -> 28.6/30.5 s. rx3-start.sh now waits
  for "control adapter ready" in the player log and the firmware holding /proc/udev_usbctn2 open (a FIFO message
  written with no reader is dropped), and usb-hotplug.sh skips the settle sleep (RX3_USB_SETTLED=1).
- Once running, SOURCE -> screen change is 27-44 ms.
- Heat: fanless pod, 82-86 C from boot (before the player starts), throttled 0xe0006, ARM at 1.5 GHz. In one boot
  gui_task sat at 106 % on an idle deck screen; in the next, same screen and temperature, 40 %. Not caused by MIDI
  input (30/s knob streams: no change). The presenter now logs the SoC temperature each minute.

## Display pipeline and latency (2026-09-17, perf branch)

Measured first (Pi 5, FLX4, Touch Display 2, deck 1 playing):
- The firmware's gui_task draws straight into its mmap of the fb file at a steady 17.05 ms (58.6 Hz, its own timer)
  and calls FBIO_WAITFORVSYNC once per frame *after* drawing; never FBIOPAN_DISPLAY. It costs 60-70 % of a core on
  the deck screen whatever we do (20 % on the library screen).
- The old presenter sampled the live picture at 60 Hz and took ~20 ms per frame (bilinear sample per rotated
  pixel: every output pixel touched a new cache line of the 4 MB source), so it ran at 70 % of a core, showed
  ~35 frames/s, and every frame straddled one or two firmware draws: the tear/shimmer on the zoomed waveform.
- Hot cue: FIFO command -> first non-silent write = 1.4-5 ms (control-shim -> engine). Output buffer is what the
  firmware asks for: 44100 Hz, period 128, 2 periods (5.8 ms) into the dmix slave (buffer 512). The track streams
  from the stick through fuse-overlayfs (one read per ~240 ms; a jump = one seek + 4 reads inside ~9 ms). So the
  audible lag is ~15-20 ms end to end and the visible lag was the display.
- Thermal: no fan in the pod; at 70 % + 70 % of two cores the SoC sat at 85 °C with the soft limit active
  (throttled 0xe0006, clock 2.0-2.1 GHz), which slows everything further. Dropped to ~50 °C idle / ~70 °C playing
  once the presenter was fixed. The "performance" governor was tried and reverted (more idle heat, no measured gain).
- The fb file lived on the SD card: its 4 MB of dirty pages were written back every 30 s (~11 GB/day).

What changed:
- fb-frame.h: the chroot's /dev/fb0 file is 2 x 4 MB + a page (mount-rx3.sh binds /run/rx3-fb0, tmpfs). On
  FBIO_WAITFORVSYNC the shim copies the finished frame into the second half under a seqlock word (odd while
  copying) and FUTEX_WAKEs it; avg 1.0 ms, max 2.1 ms in gui_task. The shim build needs -march=armv7-a for dmb.
- fb-present.c: waits on the futex, hashes each source row (NEON FNV per lane) to find changed rows, scales only
  those (vertical blend auto-vectorised, horizontal pass NEON lane gathers, weights per quad), restores the chrome
  and cursor on those rows, rotates only the 32-row bands that changed (NEON 4x4 transposes, reversed lanes for
  rotate 90), then copies the back buffer to the panel after the vertical blank. Pixel-identical to the scalar
  build (-DRX3_NO_NEON). A frame with nothing changed costs the 4 MB hash (~1.2 ms); the panel copy is ~0.8 ms.
- Wi-Fi: ssh sessions to the Pi stall every few minutes (5 GHz, -70 dBm); long jobs run detached with systemd-run.

## Screens, BROWSE and the shortcut menu (2026-09-17)

- BROWSE (0x202): library -> deck; from any other screen (deck, source, shortcut) -> library, at the last
  position. BACK never leaves the library. LOAD from the library switches to the deck only if something loadable
  was highlighted. RotarySelector press (0x420c) selects/enters in the library and does nothing elsewhere.
- SHORTCUT (0x210) opens a full settings screen that was unreachable before: time/remain, auto cue, load lock,
  quantize beat value, hot cue auto load, LCD and jog LCD brightness, vinyl speed adjust per deck, waveform colour,
  MY SETTINGS load, EQ/ISO, effect quantize, headphones mono split, mixer mode XDJ-RX/MIDI, fader curve.
- MENU (0x206), pressed and released with the finger: a tap only does something on the source screen; held (~2 s)
  it opens UTILITY from any screen (firmware's own hold).
- Touch buttons (2026-12, after wilfredilagan/full-touch-ui-xdj-rx3): the old top rail is gone and the firmware
  picture fills the panel. With RX3_FIT=fit and >= 48 spare px (1024x600: 64) the picture sits left and a column
  on the right holds SOURCE, BROWSE, TAG LIST, PLAYLIST, SEARCH, MENU, SHORTCUT (pi-controls.h "Side column"),
  lit in the RX3's selection blue for the screen that is up. Without spare width the first five go into the
  firmware picture's header (x 680-956; a column under the SEARCH tab on the search screen). Always in the picture:
  EJECT USBn under MY SETTINGS MENU on SOURCE (held 2 s, USB STOP 0x8002), POWER OFF in the UTILITY header
  (held 3 s) and VINYL / SLIP / Q in each deck's title bar. The screen is told from the frame's pixels
  (rx3_screen; checked on 24 captured v1.19 screens).
- The knob push (RotarySelector) selects on every screen except the deck screen, where it does nothing: on the
  source screen it opens the focused device. So the bridge only substitutes BROWSE on the deck screen, detected
  from the firmware fb (`deck_showing`): lit pixels (>170 all channels) in the bottom-panel labels TRACK
  (36..80, 676..720 x 648..661) = 75 each and TEMPO (396..441, 1036..1081 x 648..661) = 128 each, +-25 %; loaded,
  playing and INFO-open decks match, library/source/shortcut do not. (Library signature, for reference: white
  labels in all nine category tabs x 8..92, y 104,176,248,321,393,465,537,609,682.) A tracked flag drifted.
- Console cursor: Raspberry Pi OS autologins bash on tty1, whose fbcon cursor kept blinking over the UI. Start hides
  it (`\e[?25l`, fbcon cursor_blink 0, and install.sh adds vt.global_cursor_default=0); stop shows it again and
  repaints the console with a chvt 2/1 round trip after the presenter has blanked the panel on SIGTERM.
- Testing input without hardware: uinput devices work; udev only tags a keyboard if it advertises a full key range.
  `sudo -u` does not forward SIGKILL, so terminate test bridges with SIGTERM.

## Controller unplugged mid-set (2026-09-17)

- Before: the firmware's JuceALSA thread (real-time) spun on the dead PCM (~25 000 failing SYNC_PTR ioctls/s,
  "ALSA: wait Resolving xrun"), the decks ran erratically, the bridge died, and the re-plug rule restarted the whole
  player (track lost; since the console handoff, with a sideways console flash).
- Now fbshim.c owns the two outputs (rx3out/rx3cue): the firmware gets a token (address of its slot), all 20
  pcm-taking functions it imports map token -> real handle, hw/sw settings are recorded (rate/period/periods need
  dlvsym ALSA_0.9.0rc4). writei -ENODEV/-EBADFD/-ESHUTDOWN/-EIO marks both lost; lost writes return success paced
  at real time (measured: 10.13 s of track time over 10.13 s wall) and every 0.5 s both outputs are closed and
  reopened together (shared dmix slave). Lock is re-entrant (alsa-lib calls public prepare/close internally).
  Pacing maths stays 32-bit (libgcc_s is loaded in the player and exports __aeabi_uidiv anyway).
- controller-hotplug.sh: same card as /etc/rx3-ctl -> only bridge-start.sh (bridge is unit rx3-bridge); else
  restart. rx3-stop.sh detects a restart job (`systemctl list-jobs`) and then keeps the last frame (SIGKILL to
  the presenter, no console handoff). install.sh now rebuilds fbshim.so too (to .new, then rename).
- Simulate unplug/replug: `echo 0|1 > /sys/bus/usb/devices/1-1/authorized` (FLX4 on 1-1 here).
- FAT sticks were mounted with iocharset=ascii (kernel default), so 11 non-ASCII names showed as "?" and the
  firmware's UTF-8 lookups failed (E-8306 NO FILE). usb-attach.sh adds iocharset=utf8 for vfat.

## Controllers (2026-09-14)

- `controllers.py` is the single list: id, USB ids, ALSA hint, keep-alive/init SysEx, Beat FX CH SELECT map,
  SHIFT+PLAY (censor) note. Detection reads `/proc/asound/cardN/usbid` (falls back to the card name); cards are
  numbered in plug-in order, so `detect()` sorted by index = "first connected wins". `RX3_ASOUND` points it at a
  fake tree for tests. rx3-start.sh, controller-hotplug.sh and install.sh (udev rule generation) all use it.
- DDJ-400 vs FLX4 (Mixxx XML diff): identical except CH SELECT (400: ch4 notes 0x10 CH1 / 0x11 CH2 / 0x14 MASTER;
  FLX4: (4,0x10) CH1, (5,0x11) CH2, else MASTER), SHIFT+PLAY censor (400 0x47, FLX4 0x0E), the FLX4's keep-alive
  (400: one init SysEx F0 00 40 05 00 00 02 06 00 03 01 F7), FLX4-only SMART CFX/FADER and BROWSE+SHIFT. The 400
  has the FILTER knobs (B6 17/18) too. DDJ-400 USB id 2b73:0017 (usb-ids.gowdy.us). Pad-mode notes are the same
  hardware codes on both even though Mixxx's 400 XML does not list them.
- `controller-bridge.py -` = MIDI from stdin (unbuffered!) with RX3_CONTROLLER=<id>, RX3_MIDI_OUT for outgoing;
  the synthetic test in the commit message exercised play, censor, all CH SELECT codes, CFX knob and tempo centre.

## Quoted heredocs and udev cgroups (two traps, both hit)

- A `$RX3_*` variable inside a `<<'PY'` heredoc is never expanded: rx3-start.sh created no ui-state and
  make-test-usb.sh created a directory literally named `$RX3_USERHOME`. Pass paths to Python through the
  environment or argv; `install.sh doctor` warns about stray `$RX3_*` directories and `clean` removes them.
- Anything started by a udev helper dies with the helper's transient unit (this is what killed the USB
  overlays earlier); the pointer bridge and the keyboard hotkeys now run as their own units
  (`rx3-pointer`, `rx3-hotkeys-eventN`), the latter deliberately outside rx3.service so ESC/F5 work
  while the player is stopped. Tested with a uinput virtual keyboard (see the Dev_tools commit).

## Paths and identity are resolved, not hardcoded

`rx3-env.sh` (shell) and `rx3_env.py` (Python) work out the layout at run time, so no username,
uid or gid is baked into any script:

- `RX3_HOME` is the directory the scripts live in; `RX3_USER` is whoever owns it; `RX3_USERHOME`
  is that account's home, which holds `rx3-rootfs`, `rx3-usb` and the logs.
- `RX3_UID`/`RX3_GID` come from that account, and `RX3_GROUPS` resolves audio/video/input **by name**
  because the numbers differ between machines (here they happen to be 29/44/996).
- Every value can be overridden by exporting it first.

The udev rules and the systemd unit need absolute paths, so they are shipped as `.in` templates and
`install.sh` fills in `@RX3_HOME@` at install time. `install.sh doctor` checks prerequisites without
changing anything. Note that `uhubctl` lives in `/usr/sbin`, off a normal user's PATH.


## Layout
- `/home/rx3/rx3-handoff/` — recovery scripts, sources, deployment scripts (this directory).
  - `extracted/` — hash-verified official firmware: `player/pdj/rbp` (original), `gui/`, `runtime-files/` (cramfs), `update/`.
  - `rbp-pi` — patched player (pi-clock + GPIO/audio-profile patches from `patch-player.py`).
- `/home/rx3/rx3-rootfs/` — isolated ARM32 chroot built by `build-rootfs.sh` (re-runnable; rebuilds from `extracted/`).
  - `/root/pdj/rbp-pi`, `/root/gui`, `/root/settings` (writable), `/lib/fbshim.so` (fbshim.c + control-shim.c).
  - `/dev/fb0` regular 1280x800 RGB32 file; `/dev/tsc2007_2-0048` touch FIFO; `/dev/rx3-control` control FIFO;
    `/dev/gpiodrv` 4096x0x01; `/dev/subucom_spi*` FIFOs; `/dev/printkdrv0` bind of /dev/null; null/zero/urandom/full/snd binds.
  - `/proc` is a fake directory: `cpuinfo`, `mounts`, `udev_usb*` FIFOs, `jog/*`. `/sys` fake backlight + paudiog.
  - `/etc/rx3-ctl` = ALSA ctl name used by the shim (`hw:CARD=...`); `/etc/asound.conf` generated from `asound.conf` template.
- `/home/rx3/rx3-usb/usb1/{lower,upper,work}` — copy-on-write view of the USB stick (fuse-overlayfs; kernel overlayfs
  refuses FAT lowers). The firmware's writes (PIONEER/, TMP0000.TMP, export.pdb rw open) land in `upper`, originals untouched.

## Launch
- `systemctl start rx3` runs `rx3-start.sh` (enabled at boot). Essentials it performs:
  - bind mounts (`mount-rx3.sh`), `kernel.sched_rt_runtime_us=-1`, **`ulimit -r 99`** (without RT priority the firmware's
    `acre_tsk` fails -> `CmnFunc_Error` sleeps forever -> NetworkMonitor timer segfaults on a null UI manager),
  - picks the audio card: DDJ-FLX4/FLX6 if present, else `snd_aloop pcm_substreams=1` (dmix's O_APPEND slave sharing
    needs exactly one substream),
  - starts the player as uid 1000 in the chroot, then the FLX4 MIDI bridge / presenter / touch bridge when hardware exists,
  - starts the `rx3-priv` root helper, attaches present `/dev/sd?1` partitions as USB1/USB2 and sends the mount events.
- PipeWire/WirePlumber are masked for user rx3 (they grabbed the sound cards and would seize the FLX4).
- Hot-plug: `99-rx3-usb.rules` -> `usb-hotplug.sh` attaches/detaches USB partitions while running.

## Tools
- `rx3-control.py <key|0xHEX> [deck] [analog]` / `mount usb1` / `rotary ±N` — drive the firmware (keys in keycodes.txt).
- `rx3-test-play.sh` — headless smoke test (browse -> load deck 1 -> play). `fb2png.py` snapshots the virtual screen.
- `usb-attach.sh <dev|image> usb1`, `make-test-usb.sh` (64 MB FAT image with two WAV tones).
- `flx4-bridge.py` — DDJ-FLX4 raw MIDI -> control FIFO (map per Mixxx/DDJ-400 layout; jog + pad modes need on-hardware tuning).

## Verified headless (before display / controller were attached)
- Player boots, renders the stock RX3 UI to the virtual framebuffer, browses USB1, loads a WAV on deck 1, plays.
- Master on loopback ch1/2 and headphone cue on ch3/4 both carry the 440 Hz test tone (dmix routing from asound.conf).

## Boot/reboot findings (evening of 2026-09-10)
- First unattended reboot came up with the RX3 UI on HDMI but no Wi-Fi: NetworkManager's netplan-backed profiles in
  `/etc/netplan/90-NM-*.yaml` were found truncated to 0 bytes (written during shutdown, not flushed). The Wi-Fi profile was
  recreated from the rpi-imager seed `/boot/firmware/network-config` with nmcli and now lives in
  `/etc/NetworkManager/system-connections/preconfigured.nmconnection`. Ethernet works out of the box.
- The DDJ-FLX4 failed USB enumeration at that boot (`device not accepting address, error -71`) and the Pi logged
  under-voltage (`vcgencmd get_throttled` = 0x50000, 5V rail 4.80-4.85 V). **Use the official 27 W Pi 5 supply or a
  powered USB hub for the controller.** With the FLX4 absent the start script falls back to the loopback card;
  `98-rx3-flx4.rules` restarts the service onto the FLX4 when it appears.
- `rx3.service` now waits for network-online, keeps the default RT throttle (950000), and `rx3-stop.sh` unmounts the
  overlays/binds so shutdown does not hang. Kill patterns are anchored (`pkill -f "^python3 .../flx4-bridge"`) because an
  unanchored pattern killed the SSH session that contained the same text.

## Still to do on real hardware
- DDJ-FLX4 controls: card id `DDJFLX4`, 4 outputs at 44.1 kHz (1/2 master, 3/4 phones) confirmed streaming. The MIDI bridge
  is unverified by a human: check play/cue/load/browse first, then jog scaling (`RX3_JOG_SCALE`), pad modes, Smart CFX.
  `journalctl`/`/home/rx3/rx3-flx4.log` shows every MIDI event and the key it sent (RX3_BRIDGE_LOG=1).
- Display: HDMI 2560x1440 16 bpp works via the generic presenter (letterboxed 1920x1200 canvas). No touchscreen is attached,
  so the on-screen interim buttons are display-only; a USB/DSI touch panel will be picked up by the touch bridge automatically.
- **DDJ-FLX4 keep-alive**: the controller stops sending MIDI (and its outputs go silent) unless the host sends the vendor
  SysEx `F0 00 40 05 00 00 04 05 00 50 02 F7` every ~200 ms (rekordbox/Mixxx do this). `flx4-bridge.py` now sends it from a
  thread; it also exits when the MIDI device disappears so the hot-plug rule restarts everything on re-plug.
- (2026-09-14) FLX4 attached at Pi power-on comes up LIT BUT SILENT on USB: no enumeration attempt at all in the
  kernel log, and no uhubctl cycle (2/8/20 s) revives it because the Pi 5 has no per-port VBUS switching
  ("off" only disables the port). Worse, a boot-time uhubctl cycle on the USB3 root hub made a USB3 stick
  vanish for good. The RP1 has one `USB_VBUS_EN` line (gpiochip0 line 42, no kernel consumer) for all ports:
  `timeout 5 gpioset -c gpiochip0 USB_VBUS_EN=0; gpioset ... =1` is a real power cut and brought the FLX4 and
  the stick back. `rx3-start.sh` does that at 10 s (and 22 s) when the FLX4 is absent and nothing is mounted.
  Verified across a reboot: card DDJFLX4 chosen at 30 s, both sticks attached, bridge up.
- Older note: FLX4 present at power-on frequently fails enumeration (error -71); `rx3-start.sh` power-cycled USB hub 1 (uhubctl) after
  10 s without the card. Otherwise re-plug it; `98-rx3-flx4.rules` restarts the service onto it.
- **Crossfader**: the firmware's crossfader assign per channel defaults to THRU (inert) because the CROSS FADER CURVE panel
  switch state never arrives. `control-shim.c` now calls `djengine::DjEngineIF::setCrossFaderAssign` (0x4cc0c, uses the
  global engine pointer at 0x011493c0) with CH1=A (0,1) and CH2=B (1,2), mirroring the firmware's `allinone_debug::mixeron`.
  Enum values: EnMixerInput 0/1 = CH1/CH2; EnCrossFaderAssign 1 = A, 2 = B, other = THRU.
- Firmware debug UDP socket on 127.0.0.1:20001 (thread DebugSub, commands in `allinone_debug::*`) — packet format not yet
  worked out; plain "mixeron" had no effect.
- Bridge v2 maps Beat FX (ch4/5 notes 0x47 on/off, 0x4A/0x4B beat -/+, 0x63/0x64 select, 0x10/0x11 CH SELECT; CC ch4 0x02/0x22
  level/depth), Sound Color FX (ch6 CC 0x17/0x18 -> COLOR knob ch1/ch2; FILTER selected at start, ch6 note 0x63 cycles
  effects), CUE/LOOP CALL (0x51/0x53 -> memory cue prev/next), pad-mode and headphone-cue LEDs (local state only).
- Crossfader verified with the meter after the assign fix (deck1 silent at full B, deck2 silent at full A).
- `rx3-tap.py x y` injects a tap at native 1280x800 coordinates through the bridge's replay mode (landscape layout), e.g.
  TRACK category (50,230), on-screen LOAD 1 (1079,124) / LOAD 2 (1208,124) in the track list.
- Library views (ARTIST/ALBUMS/TRACK/KEY/PLAYLIST/HISTORY) work with the user's stick after re-attach.
- **Player routing**: without the INPUT SELECT panel switches both mixer inputs were fed by player 1 (deck 2 inaudible,
  CH2 fader/EQ acting on deck 1). `control-shim.c` calls `djengine::DjEngineIF::setRoute(player, input)` (0x50598) with
  (0,0) and (1,1) five seconds after the crossfader assign. Verified by toggling each deck's play while metering each channel.
- **Tempo slider key 0x4109 requires operation 5 and a signed analog**: -1 = full minus, 0 = centre, +1 = full plus (confirmed on screen: -0.5 shows -5.00 % with the 10 % range). The FLX4 fader sends 0 at the top, so the bridge sends (fader-0.5)*2. Note DjEngineIF::getTempoSlider reads back the magnitude for values between -1 and 0.
- (old note) (`PlayerInnards::onKey_TempoSlider` rejects anything else); analog
  0.0 = -range (fader top), 1.0 = +range. Faders/EQ/trim accept op 4. `rx3-control.py tempo <deck> <0..1>` uses op 5.
- **Switch-type keys use operation 5 with the value**: BeatEffectSW 0x448b (0 DELAY, 1 ECHO, 2 PING PONG, 3 SPIRAL, 4 HELIX,
  5 REVERB, 6 FLANGER, 7 PHASER, 8 FILTER, 9 TRANS, 10 ROLL, 11 SLIP ROLL, 12 PITCH, 13 VINYL BRAKE) and BfxChSW 0x448c
  (0 CH1, 1 CH2, 2 MIC, 3 CF.A, 4 CF.B, then MASTER). The bridge's FX SELECT cycles the list; CH SELECT maps 1/2/MASTER
  (`RX3_FXCH_MASTER` env overrides the MASTER value).
- **Jog**: after JogWheel (0x4305, op 4, value = ticks) the RX3 keeps a "rotating" state until a zero-value jog report
  arrives; a scratch (touch, ticks, release) otherwise leaves Play ignored until a needle click. The bridge sends value 0
  when the wheel is idle for 80 ms and on touch release. JogTouch: op 0 = touch, any other op = release.
- **HOT CUE key (0x4113) toggles HOT CUE <-> GATE CUE**; the bridge only forwards pad-mode keys when the mode changes.
- Colour FX: keys 0x50a1..0x50a6 are normal press/release (op 0/2) but **must carry the mixer channel (1/2)**; global
  (ch 0) and op 5 do nothing. 0x509d colour knob works with op 4. Verified with `rx3-control.py query`
  (engine getters: route, crossfader assign, fader, trim, cfx type/colour, playing, tempo, realmixer). FILTER = type 1.
- `rx3-control.py query` dumps engine state via the control shim (key 0xFFFF) to `/tmp/rx3-query.txt` in the chroot; the
  getters need the DjEngineIF instance (global 0x011492d8) as `this` — passing NULL crashes the player.
- **USB STOP (0x8002)**: send a plain press (code 0) and release (code 2) on channel = slot (1 = USB1, 2 = USB2); the
  firmware times the hold itself and ejects ~1.9 s after the press, a release before that cancels. Code 1 is its internal
  "long-pressed" event: sending it without a preceding press ejects instantly but leaves the slot poisoned — the next
  mount on that slot is unmounted immediately (`do_umount0` 0.4 s after the mount message, then E-8307). A single tap
  (0 then 2) on the slot clears that state. The touch bridge and `rx3-control.py usbstop <slot>` therefore only send 0/2.
  Eject unloads the decks and drops the slot from SOURCE (key 0x201).
- Firmware udev FIFO protocol (from its own rules): plug = `connect` on `/proc/udev_usbctnN`, then `mount /media/usbN/<part>`
  on `/proc/udev_usbN`; unplug = `umount <path>` then `disconnect`. `rx3-control.py mount|umount|remount <usbN> [path]` and
  `usb-hotplug.sh` follow this. The firmware opens the FIFOs O_RDWR, so short writer sessions are fine.
- What the firmware does with a mount (strace, 2026-09-11): probes `/dev/<basename of path>` with libblkid, reads
  `/etc/mtab` (-> fake `/proc/mounts`), stats the mountpoint, scans PIONEER/, and **orders `do_umount0 <path>` for every
  slot whose path is missing from mtab**. Hence: mount paths use the real partition name (`/media/usb1/sda1`,
  `/media/usb2/sdb1`), `usb-attach.sh` creates a read-only block node in the chroot `/dev`, and `rx3-mtab.sh` regenerates
  the fake mount table after every attach/detach.
- On USB STOP the firmware unmounts the path itself (`do_umount0`, then `do_umount1` MNT_DETACH every 10 s, then E-8307
  "no response"). It runs unprivileged, so `fbshim.so` hooks `umount`/`umount2` for `/media/usb*` and writes
  `umount <path>` to the `/dev/rx3-priv` FIFO; root helper `rx3-priv.sh` (transient unit `rx3-priv`, started by
  `rx3-start.sh`) performs the unmount and refreshes mtab; the hook waits until the mountpoint is gone (raw stat64 syscall:
  glibc 2.13 exports no `stat64` symbol and an unresolved one kills the player with exit 127).
- USB hot-plug: `usb-hotplug.sh` assigns slots by checking which `rx3-usb/usbN/lower` has a source (findmnt), serializes
  with `flock -w 30` on /run/rx3-usb.lock, and closes fd 9 for children (`9>&-`). The udev rule runs it through
  `systemd-run` (udevd has PrivateMounts=yes, so mounts from a RUN program would be invisible to the player), and
  fuse-overlayfs runs as its own transient unit `rx3-overlay-usbN` — inside the helper's cgroup systemd killed it the
  moment the helper exited, which is why re-inserted sticks showed up empty / not at all. `rx3-start.sh` attaches present
  sticks in the background. Verified 2026-09-11 with simulated unplug/replug (`echo 0/1 > /sys/bus/usb/devices/<port>/authorized`):
  USB STOP -> pull -> re-insert relists the slot; surprise removal + re-insert too.
- Key operation codes seen in handlers: Jog 4/0/1/5, Sync fires on release (2), AutoBeatLoop 1, BeatJumpLoopMove 3, Pad 1/3.
- `rx3-deck.sh state|play|pause <deck>` — screen-verified deck helpers (only valid on the main screen, not the browser).
- Verified with the meter: both channel faders, trims, EQ and tempo work; tempo appears dead only after SYNC until the
  fader passes the synced value (Pioneer takeover behaviour).
- Power: replace the supply (see above) before judging USB stability.
- Pointer: `rx3-touch-bridge --mouse <event>` gives a cursor (drawn by the presenter): left click = touch, wheel = browse
  selector, right = BACK, middle = ENTER. `input-hotplug.sh` (also via `97-rx3-input.rules`) prefers a touchscreen
  (udev ID_INPUT_TOUCHSCREEN) over a mouse, so the touch panel will take over automatically when connected.
- USB overlay upper/work dirs are keyed by partition UUID (`rx3-usb/usb1/cow-<UUID>/`); a shared upper once hid the real
  PIONEER folder behind an opaque directory created for the test image.
- Rekordbox library: firmware 1.19 only reads `PIONEER/rekordbox/export.pdb` (classic "Device Library"). The user's stick
  FLOWRENS carries only `exportLibrary.db` (Device Library Plus) + `exportExt.pdb`, so library mode is empty; folder browsing
  of the audio files works. Re-export from rekordbox with the classic Device Library format enabled, then re-test analysed
  waveforms/beatgrids through the copy-on-write layer.
