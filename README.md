# XDJ-RX3 firmware on a Raspberry Pi, with a DDJ-FLX4 and a touch screen

This is a personal fork of [mikayla-fox/Rx3-flx4-Pi4-7inch](https://github.com/mikayla-fox/Rx3-flx4-Pi4-7inch)
(v1.4.0, 28 November 2026). It runs the Pioneer XDJ-RX3 player application (firmware 1.19) on a Raspberry Pi, in an
ARM32 chroot. A DDJ-FLX4 works as the deck and mixer controls, and a touch screen shows the player's own picture.

This fork adds:

- support for a 1024x600 HDMI panel with a USB touch screen;
- touch buttons drawn inside the picture and in a side column, after the ideas of
  [wilfredilagan/full-touch-ui-xdj-rx3](https://github.com/wilfredilagan/full-touch-ui-xdj-rx3);
- more of the RX3's buttons reachable from the FLX4, using SHIFT combinations and the SMART buttons;
- FLX4 lights and level meters that behave like they do in rekordbox;
- a sharper scaling filter;
- a way to run the whole thing on a PC, in a window, for development.

**Status.** This is a personal build. It is not a release. The fork's changes have been tested in the PC emulator
with a real DDJ-FLX4, but not on a Pi yet. What mikayla-fox and mutlisensor verified on their Pis is listed in
[STATUS.md](STATUS.md). [docs/CHANGES.md](docs/CHANGES.md) lists every change in this fork and what still needs
checking on the hardware.

## Screenshots

From the PC emulator, at 1024x600 with `RX3_FIT=fit` and `RX3_FILTER=area-sharp`.

### Deck screen

![RX3 deck screen with both waveforms, the VINYL / SLIP / Q buttons in each deck's title bar, the COLOR FX box and the side column](docs/screenshots/deck.png)

### SOURCE

![RX3 SOURCE screen with the USB sticks, the EJECT button and the side column with SOURCE lit](docs/screenshots/source.png)

### BROWSE

![RX3 BROWSE screen listing tracks, with BROWSE lit in the side column](docs/screenshots/browse.png)

### SEARCH

![RX3 native SEARCH screen with the on-screen keyboard](docs/screenshots/search.png)

## Hardware

- A Raspberry Pi 4 (or 5) running 64-bit Raspberry Pi OS or Debian 13 (trixie).
- A screen. This fork is set up for a 1024x600 HDMI panel with USB touch. The original 7-inch DSI panel and Touch
  Display 2 from upstream still work.
- A Pioneer DDJ-FLX4 (see below for other controllers).
- USB sticks prepared with rekordbox (classic `export.pdb`).

### Included controller mappings

| Controller | Mapping status |
|---|---|
| Pioneer DDJ-FLX4 | Tested on a Pi 4 by mikayla-fox. The fork's additions were tested in the PC emulator with a real FLX4. |
| Pioneer DDJ-400 | Tested on a Pi 4 by mikayla-fox (USB ID `2b73:0026`). The fork's additions are untested on it. |
| Pioneer DDJ-GRV6 | Experimental two-deck profile from upstream. Untested on GRV6 hardware. |
| Pioneer DDJ-FLX6 | Experimental two-deck profile from upstream. Untested on FLX6 hardware. |

The GRV6 and FLX6 trial profiles map play/cue, load, browsing, tempo, basic mixer controls, loop in/out/reloop and
the Hot Cue, Beat Loop and Beat Jump pads. Jogs, LED feedback and decks 3/4 are outside the trial. Test one
controller at a time and check the master and headphones at low volume first.

## Install

Run as your normal user, on the Pi. The installer installs the packages, downloads and unpacks the firmware from
Pioneer's public downloads, builds the runtime and the host helpers, and enables RX3 at boot. It does not reboot by
itself.

```bash
git clone https://github.com/fredericogasparini/Rx3-flx4-Pi4-7inch.git ~/rx3
cd ~/rx3
bash install-rx3.sh --fresh --display hdmi --fit fit
sudo reboot
```

Those options are for a 1024x600 HDMI panel with USB touch. For the original 7-inch DSI panel, use
`bash install-rx3.sh --fresh` alone.

### Updating an existing installation

Use a separate new checkout, so the old one stays available:

```bash
git clone https://github.com/fredericogasparini/Rx3-flx4-Pi4-7inch.git ~/rx3-new
cd ~/rx3-new
cp ~/rx3/handoff/rx3.conf ~/rx3/handoff/rx3-display.conf handoff/ 2>/dev/null
bash install-rx3.sh --update
```

Update mode keeps the existing runtime and firmware settings. It saves the old host binaries, shim, service and
rule files to a printed `RX3-INSTALL-BACKUP-*` folder. Reboot when ready, and not during a DJ set.

### Installer options

| Option | What it does |
|---|---|
| `--display auto\|dsi\|hdmi` | Which display to draw on. `auto` prefers a DSI panel. |
| `--framebuffer /dev/fbN` | A specific framebuffer. |
| `--rotate auto\|0\|90\|180\|270` | Rotates the picture and the touch. |
| `--touch auto\|mouse\|/dev/input/...` | The touch device, or `mouse` to prefer a USB mouse. |
| `--fit fit\|stretch` | `fit` keeps the firmware's 16:10 shape. The spare width becomes the side column of buttons. **(fork)** |
| `--filter bilinear\|area-sharp\|area\|nearest` | The presenter's scaling filter. **(fork)** |

The choices are saved in `handoff/rx3-display.conf`. The installer also hides the firmware's rainbow splash and
installs a headphones boot image for Raspberry Pi OS's Plymouth theme. The old files are kept in the backup folder.
[docs/PI4-INSTALL.md](docs/PI4-INSTALL.md) has the board and display details, and [INSTALL.md](INSTALL.md) has the
step-by-step manual install and troubleshooting.

Read [handoff/PI-SETUP-NOTES.md](handoff/PI-SETUP-NOTES.md) before you put this on a Pi you also use for something
else. The install masks PipeWire for the player's user, boots the Pi to the console instead of the desktop, and
limits the CPU clock while the player runs. `handoff/install.sh desktop` gives the Pi back to its desktop.

## Configuration

Settings go in `handoff/rx3.conf`, a shell file read by every script. The file is per machine, so it is not in git.
The installer's display options go in `handoff/rx3-display.conf`, which overrides `rx3.conf`.

| Variable | Default | What it does |
|---|---|---|
| `RX3_DISPLAY` | `auto` | Which framebuffer to draw on: `auto` (the DSI panel if there is one), `dsi` or `hdmi`. `RX3_FB=/dev/fbN` picks one directly. |
| `RX3_ROTATE` | `0`, or `90` on a portrait panel | Rotates the picture: 0, 90, 180 or 270. |
| `RX3_FIT` | stretch | `fit` keeps the firmware's 16:10 shape. If 48 px or more of width are left over, they become the side column of buttons. |
| `RX3_FILTER` | bilinear | The scaling filter: `area-sharp` (the sharpest), `area`, `nearest` (the cheapest) or bilinear. |
| `RX3_FPS` | `60` | The presenter's frame rate when the display has no vertical-blank wait. |
| `RX3_FW_BPP` | `16` | The firmware's drawing depth, set when the chroot is built (rerun `build-rootfs.sh` after changing it): `16`, the player's own format, or `32`, as upstream. |
| `RX3_FW_FPS`, `RX3_FW_IDLE_FPS` | none, `10` | Frame-rate caps for the firmware's own drawing, while playing and while idle. |
| `RX3_TOUCH_DEVICE` | `auto` | The touch input device. |
| `RX3_TOUCH_SWAP_XY`, `RX3_TOUCH_INVERT_X`, `RX3_TOUCH_INVERT_Y` | off | Touch calibration (`1` turns one on). |
| `RX3_CPU_MAX_MHZ` | `2000` | The CPU clock limit while the player runs. `0` leaves the clock alone. |
| `RX3_SEARCH_LATIN` | `1` | SEARCH ignores accents: NINO finds NIÑO. `0` keeps the firmware's own search. |
| `RX3_TEMPO_WHOLE_BPM` | `1` | The tempo fader moves in whole BPM (124.0, 125.0, 126.0...). `0` keeps the firmware's fine steps. |
| `RX3_BROWSE_BACK` | `1` | The BROWSE knob push in a list of tracks goes back a level (like SHIFT + push). `0` keeps the firmware's push, which opens the track's menu. |
| `RX3_QUANTIZE` | `on` | QUANTIZE on both decks at start: `on` or `off`. |
| `RX3_AUTO_RESTART` | `1` | Restarts the player if it stops or its audio stops. |
| `RX3_LOGDIR` | `/run/rx3` | Where the `rx3-*.log` files go. The default is RAM, so the SD card is not written during a set and the logs are lost on a reboot; `~` keeps them on the card. |
| `RX3_LOG_MAX_MB` | `20` | `rx3-player.log` stops growing at this size until the next start. `0`: no limit. |
| `RX3_BRIDGE_LOG` | `0` | `1` logs every MIDI message and key in `rx3-controller.log`, to debug a mapping. |
| `RX3_CONTROLLER` | detected | Forces a controller profile: `flx4`, `ddj400`, `grv6` or `flx6`. |
| `RX3_CUE_BLINK_MS`, `RX3_LOOP_ADJUST_BLINK_MS`, `RX3_SHARED_BLINK_MS` | `500`, `500`, `1000` | Blink periods of the FLX4 lights. |
| `RX3_JOG_SCALE` | by jog size | Jog sensitivity. Empty: the same distance under the hand moves the track as far as on the RX3's 153 mm jog (FLX4, 111.6 mm: 0.73). `1`: a turn of the controller's jog = a turn of the RX3's. Any other number scales it. **(fork)** |
| `RX3_JOG_DEADZONE` | `5` | Ticks (720 per turn) an untouched jog must turn in one direction before the deck moves, so lifting or shaking the controller does not nudge it. `0` = off. |
| `RX3_METER_FALL_DB_S` | `30` | How fast the FLX4 level meters fall after a peak, in dB per second. |
| `RX3_XFADER_CURVE` | `2` | The CROSS FADER CURVE switch position that SMART FADER selects: 1, 2 or 3. |
| `RX3_RMX` | `1` | The RMX remix effect on the BEAT FX tab ([handoff/rmx/README.md](handoff/rmx/README.md)). `0` leaves the player as it is. Its own `RX3_RMX_*` settings are listed there. |
| `RX3_RMX_LEVEL_CC` | `0x05` | The mixer knob (its CC on MIDI channel 7) that becomes the RMX level: the MIC LEVEL knob. Empty: none. |

## Controls

[KEYMAP.md](KEYMAP.md) lists every control. In short, this fork adds:

| On the FLX4 | On the RX3 |
|---|---|
| SHIFT + jog | SEARCH ◀◀ / ▶▶ |
| SHIFT + CUE/LOOP CALL 1/2X | CUE/LOOP DELETE |
| SHIFT + CUE/LOOP CALL 2X | CUE/LOOP MEMORY (stores the current CUE point) |
| SMART CFX | Turns the selected COLOR FX on or off (the light shows its state) |
| SHIFT + SMART CFX | Selects the next COLOR FX: FILTER, SPACE, DUB, SWEEP, NOISE, CRUSH |
| SMART FADER | CROSS FADER CURVE: THRU (the default, light off) ↔ curve 2 (light on) |
| SHIFT + BEAT ▶ / ◀ | BEAT FX TAP / AUTO |
| MIC LEVEL | The RMX's level |
| BROWSE push in a list of tracks | BACK a level |
| SHIFT + LOAD (deck 2) | Back to the decks from any screen |

On the touch screen: the side column (SOURCE, BROWSE, TAG LIST, PLAYLIST, SEARCH, MENU, SHORTCUT; without spare width,
as at 1280x800, a top bar with the first five and the MENU gear), VINYL / SLIP / Q in
each deck's title bar, the selected COLOR FX in the deck boxes, EJECT USBn on SOURCE and POWER OFF on UTILITY, and the
RMX: the BEAT FX tab becomes an RMX-1000 style remix row (rolls, drum sounds, OVERDUB, KEY).

## Optional Pi cleanup

On a Raspberry Pi OS Desktop installation dedicated to RX3, `./provision.sh --packages` previews the removal of
unused desktop apps (browsers, LibreOffice, printing tools). `./provision.sh --apply-packages` removes them after
APT's own confirmation. `./provision.sh` alone prints a read-only system report. See
[INSTALL.md](INSTALL.md#optional-pi-provisioning).

## Running on a PC

`pc/` runs the same player and the same presenter and touch bridge on an x86-64 Linux PC. The player runs under
qemu-user. The picture appears in a Python window, which also fakes a touch panel. These files are for the PC only
and are never installed on the Pi. You need Docker and a recovered firmware tree.

```bash
docker build -t rx3-pc pc                # once: the image with the ARM cross compiler and qemu
sh pc/build-hostbin.sh                   # builds the presenter and touch bridge for the PC
sh pc/run.sh --size 1024x600 --fit --touch mt
```

`sh pc/run.sh --help` lists the options: the panel size, fit or stretch, single-touch or multitouch, the filter, and
which USB stick to use, and `--no-sound`. The FLX4 works when it is plugged into the PC, sound included: master on
its master outputs, headphones on its phones jack (it may click under emulation). `pc/test-layout.c` checks the touch layout
maths. `pc/flx4-meter-sweep.py` finds the CC values that light the FLX4's level meter LEDs.

## Firmware is not included

No Pioneer code, firmware image, decryption key or patched player binary is in this repository, and none should
ever be committed to it. They are Pioneer/AlphaTheta property, and `.gitignore` blocks them.

`handoff/recover-firmware.py` downloads them from the official sources and checks their hashes: the XDJ-RX3 v1.19
update package, and Pioneer DJ's GPL source distribution, which is where the per-sector AES key comes from.
`handoff/extract_cramfs.py` unpacks the result into `handoff/extracted/`, and `handoff/build-rootfs.sh` builds the
chroot from it. Nothing is ever written (flashed) to a Pioneer device.

## Repository layout

| Path | What is in it |
|---|---|
| `install-rx3.sh` | The one-command installer for a Pi 4 or 5 (fresh install or update). |
| `provision.sh` | Optional Pi report and desktop-app cleanup. |
| `handoff/` | Everything that runs on the Pi: install and start-up scripts, `fb-present.c` (draws the firmware picture and the buttons on the panel), `touch-bridge.c` (turns touches into firmware touches and keys), `controller-bridge.py` (FLX4 MIDI to RX3 keys and lights), `control-shim.c` (runs inside the player and takes those keys), `pi-controls.h` (the layout shared by the presenter and the touch bridge). |
| `handoff/rmx/` | The RMX: `librx3_rmx.so` (preloaded into the player), its artwork generator and drum sounds. MPL-2.0, derived from the XDJ-RX3 Toolkit. |
| `handoff/PI-SETUP-NOTES.md` | Engineering notes: what was found about the firmware, and why the host is set up the way it is. |
| `pc/` | The PC emulator (development only). |
| `docs/` | The fork's changelog, the Pi install notes, screenshots and a comparison image of the scaling filters. |
| `assets/` | The boot image the installer sets up. |
| `KEYMAP.md`, `INSTALL.md`, `STATUS.md`, `ROADMAP.md` | Controls, the manual install, what works, and what is planned. |

## Upstream history

mikayla-fox's releases, which this fork includes:

- **v1.4.0**: XDJ-RX3 pad banks on both decks, with lights from the firmware. A mode button pressed again switches
  to its alternate bank. Hold LOOP IN during playback for a four-beat loop.
- **v1.3.3**: LCD BRIGHTNESS in the SHORTCUT menu sets the physical backlight.
- **v1.3.2**: the presenter syncs to the display's vertical blank, for smoother waveforms.
- **v1.3.1**: DDJ-400, DDJ-FLX4, DDJ-GRV6 and DDJ-FLX6 detection by USB and ALSA IDs, and the DDJ-400 reconnect fix.
- **v1.3.0**: one installer for the Pi 4 and Pi 5, with DSI or HDMI selection; native four-beat loop on 4 BEAT/EXIT.

Her [README](https://github.com/mikayla-fox/Rx3-flx4-Pi4-7inch#readme) has the full notes.

## Credits

- [mutlisensor/Rx3-flx4](https://github.com/mutlisensor/Rx3-flx4): the original work. It got the RX3 player running
  on a Pi 5 and wrote the controller bridge.
- [mikayla-fox/Rx3-flx4-Pi4-7inch](https://github.com/mikayla-fox/Rx3-flx4-Pi4-7inch): the base of this fork. It
  added the Pi 4 and the 7-inch DSI panel, the presenter's display work, the touch UI, the pad banks, the shared
  installer and the boot image.
- [wilfredilagan/full-touch-ui-xdj-rx3](https://github.com/wilfredilagan/full-touch-ui-xdj-rx3) (MIT): the design of
  the touch buttons (side column, VINYL / SLIP buttons, QUANTIZE), Liberation Sans for the labels.
- The [Mixxx controller mapping contributors](https://github.com/mixxxdj/mixxx/tree/main/res/controllers): the
  mapping and initialisation references used by the bridge.
- [mortalinstrument/xdj-rx3-pi4](https://github.com/mortalinstrument/xdj-rx3-pi4): the GRV6 and FLX6 profile
  behaviour and audio routing.
- ghztomash's [StandaloneMixxx](https://github.com/ghztomash/StandaloneMixxx): the provisioning workflow
  `provision.sh` builds on.
- The [XDJ-RX3 Toolkit](https://rx3.marcocinquantasei.com) (MPL-2.0): `handoff/rmx/` is derived from its core and its
  RMX-1000 Roll module, cut down to that one effect.
- `handoff/firmware_image.py` is MPL-2.0, as its header says. It comes from Tratosca's rx3-toolkit, which works on
  Pioneer update images.
