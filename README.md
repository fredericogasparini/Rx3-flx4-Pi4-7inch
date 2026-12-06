# XDJ-RX3 firmware on a Raspberry Pi, with a DDJ-FLX4 and a touch screen

This is a personal fork of [mikayla-fox/Rx3-flx4-Pi4-7inch](https://github.com/mikayla-fox/Rx3-flx4-Pi4-7inch).
It runs the Pioneer XDJ-RX3 player application (firmware 1.19) on a Raspberry Pi, in an ARM32 chroot. A DDJ-FLX4
works as the deck and mixer controls, and a touch screen shows the player's own picture.

This fork adds:

- support for a 1024x600 HDMI panel with a USB touch screen;
- touch buttons drawn inside the picture and in a side column, after the ideas of
  [wilfredilagan/full-touch-ui-xdj-rx3](https://github.com/wilfredilagan/full-touch-ui-xdj-rx3);
- more of the RX3's buttons reachable from the FLX4, using SHIFT combinations;
- FLX4 lights that blink like they do in rekordbox;
- a sharper scaling filter;
- a way to run the whole thing on a PC, in a window, for development.

**Status.** This is a personal build. It is not a release. Everything below has been tested in the PC emulator.
The newer features have not been tested on a real Pi yet. See [docs/CHANGES.md](docs/CHANGES.md) for what changed
and what still needs checking on the hardware.

**No Pioneer files are in this repository.** The installer downloads Pioneer's public 1.19 update. It checks the
download's hash and takes the application files out of it on your machine. Nothing is ever written (flashed) to a
Pioneer device.

## Credits

- [mutlisensor/Rx3-flx4](https://github.com/mutlisensor/Rx3-flx4): the original work. It got the RX3 player running
  on a Pi and wrote the controller bridge.
- [mikayla-fox/Rx3-flx4-Pi4-7inch](https://github.com/mikayla-fox/Rx3-flx4-Pi4-7inch): the base of this fork. It added
  the Pi 4, the 7-inch DSI panel, the presenter, the touch bridge and the installer.
- [wilfredilagan/full-touch-ui-xdj-rx3](https://github.com/wilfredilagan/full-touch-ui-xdj-rx3) (MIT): the design of
  the touch buttons (side column, deck buttons, QUANTIZE).
- `handoff/firmware_image.py` is MPL-2.0, as its header says. It comes from Tratosca's rx3-toolkit, which works on
  Pioneer update images.

## Hardware

- A Raspberry Pi 4 (a Pi 5 should also work) running Raspberry Pi OS 64-bit (Bookworm).
- A screen. This fork is set up for a 1024x600 HDMI panel with USB touch. The 7-inch DSI panel from upstream still
  works.
- A Pioneer DDJ-FLX4. The DDJ-400, DDJ-GRV6 and DDJ-FLX6 have profiles too. Those profiles come from upstream and
  were not tested here.
- USB sticks prepared with rekordbox.

## Install on the Pi

All the steps run from `handoff/`, as your normal user. The scripts ask for `sudo` when they need it.

```bash
./install.sh deps                # Debian packages
python3 recover-firmware.py      # downloads Pioneer's 1.19 update and takes the player out of it
python3 extract_cramfs.py        # unpacks the firmware's root filesystem
./install.sh doctor              # checks everything, changes nothing
./build-rootfs.sh                # builds the ARM32 chroot in ~/rx3-rootfs
./install.sh                     # helper binaries, udev rules, the rx3 systemd unit
sudo systemctl enable --now rx3
```

Read [handoff/PI-SETUP-NOTES.md](handoff/PI-SETUP-NOTES.md) before you put this on a Pi. It explains the system
changes these steps make: PipeWire is masked for the player's user, the Pi boots to the console instead of the
desktop, and the CPU clock is limited while the player runs. `./install.sh desktop` gives the Pi back to its desktop. `./install.sh clean` removes the install.

## Configuration

Settings go in `handoff/rx3.conf`, a shell file read by every script. The file is per machine, so it is not in git.
For a 1024x600 HDMI panel with USB touch:

```sh
RX3_DISPLAY=hdmi
RX3_FIT=fit
RX3_FILTER=area-sharp
```

| Variable | Default | What it does |
|---|---|---|
| `RX3_DISPLAY` | `auto` | Which framebuffer to draw on: `auto` (the DSI panel if there is one), `dsi` or `hdmi`. `RX3_FB=/dev/fbN` picks one directly. |
| `RX3_ROTATE` | `0`, or `90` on a portrait panel | Rotates the picture: 0, 90, 180 or 270. |
| `RX3_FIT` | stretch | `fit` keeps the firmware's 16:10 shape. If 48 px or more of width are left over, they become the side column of buttons. |
| `RX3_FILTER` | bilinear | The scaling filter: `area-sharp` (the sharpest), `area`, `nearest` (the cheapest) or bilinear. |
| `RX3_FPS` | `60` | The presenter's frame rate. |
| `RX3_FW_FPS`, `RX3_FW_IDLE_FPS` | none, `20` | Frame-rate caps for the firmware's own drawing, while playing and while idle. |
| `RX3_TOUCH_DEVICE` | `auto` | The touch input device. |
| `RX3_TOUCH_SWAP_XY`, `RX3_TOUCH_INVERT_X`, `RX3_TOUCH_INVERT_Y` | off | Touch calibration (`1` turns one on). |
| `RX3_CPU_MAX_MHZ` | `2000` | The CPU clock limit while the player runs. `0` leaves the clock alone. |
| `RX3_QUANTIZE` | `on` | QUANTIZE on both decks at start: `on` or `off`. |
| `RX3_AUTO_RESTART` | `1` | Restarts the player if it stops. |
| `RX3_CONTROLLER` | detected | Forces a controller profile: `flx4`, `ddj400`, `grv6` or `flx6`. |
| `RX3_CUE_BLINK_MS`, `RX3_LOOP_ADJUST_BLINK_MS`, `RX3_SHARED_BLINK_MS` | `500`, `500`, `1000` | Blink periods of the FLX4 lights. |
| `RX3_JOG_SCALE` | `1` | Jog sensitivity. |
| `RX3_METER_FALL_DB_S` | `30` | How fast the FLX4 level meters fall after a peak, in dB per second. |
| `RX3_XFADER_CURVE` | `2` | The CROSS FADER CURVE switch position that SMART FADER selects: 1, 2 or 3. |

## Controls

### DDJ-FLX4 additions

| On the FLX4 | On the RX3 |
|---|---|
| SHIFT + jog | SEARCH << / >> |
| SHIFT + CUE/LOOP CALL 1/2X | CUE/LOOP DELETE |
| SHIFT + CUE/LOOP CALL 2X | CUE/LOOP MEMORY (stores the current CUE point) |
| SMART CFX | turns the selected COLOR FX on or off (the LED shows its state) |
| SHIFT + SMART CFX | selects the next COLOR FX: FILTER, SPACE, DUB, SWEEP, NOISE, CRUSH |
| SMART FADER | CROSS FADER CURVE: switches between THRU (the default, light off) and a curve (light on) |
| SHIFT + BEAT > | BEAT FX TAP |
| SHIFT + BEAT < | BEAT FX AUTO |

### Touch screen

- **Side column** (when `RX3_FIT=fit` leaves spare width): SOURCE, BROWSE, TAG LIST, PLAYLIST, SEARCH, MENU (hold it
  for UTILITY) and SHORTCUT. The button for the screen you are on is lit. If there is no spare width, the first five
  buttons are drawn along the top of the picture instead.
- **VINYL / SLIP / Q** at the right end of each deck's title bar. Each one lights from the firmware's own LED.
- **COLOR FX** on the "Bars" row of the DECK 1 / DECK 2 boxes: shows the effect that is selected. It is blue while
  the effect is on.
- **EJECT USBn** on the SOURCE screen: hold it for 2 s.
- **POWER OFF** on the UTILITY screen: hold it for 3 s.

## Running on a PC

`pc/` runs the same player and the same presenter and touch bridge on an x86-64 Linux PC. The player runs under
qemu-user. The picture appears in a Python window, which also fakes a touch panel. These files are for the PC only
and are never installed on the Pi. You need Docker and a recovered firmware tree.

```bash
docker build -t rx3-pc pc                # once: the image with the ARM cross compiler and qemu
sh pc/build-hostbin.sh                   # builds the presenter and touch bridge for the PC
sh pc/run.sh --size 1024x600 --fit --touch mt --filter area-sharp
```

`sh pc/run.sh --help` lists the options: the panel size, fit or stretch, single-touch or multitouch, the filter, and
which USB stick to use. The FLX4 works when it is plugged into the PC. `pc/test-layout.c` checks the touch layout
maths.

## Repository layout

| Path | What is in it |
|---|---|
| `handoff/` | Everything that goes to the Pi: install and start-up scripts, `fb-present.c` (draws the firmware picture and the buttons on the panel), `touch-bridge.c` (turns touches into firmware touches and keys), `controller-bridge.py` (FLX4 MIDI to RX3 keys and lights), `control-shim.c` (runs inside the player and takes those keys), `pi-controls.h` (the layout shared by the presenter and the touch bridge). |
| `handoff/PI-SETUP-NOTES.md` | Engineering notes: what was found about the firmware, and why the host is set up the way it is. |
| `pc/` | The PC emulator (development only). |
| `docs/` | The changelog of this fork, and a comparison image of the scaling filters. |
