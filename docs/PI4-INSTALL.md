# Raspberry Pi 4 and 5 installation notes

Upstream's target: Raspberry Pi 4B, 4 GB; original 800×480 DSI touchscreen; Debian 13/trixie; DDJ-FLX4.
This fork's target: the same Pi 4 with a 1024×600 HDMI panel and USB touch.

Use the root `install-rx3.sh` as described in the README. `--fresh` builds a new runtime; `--update` requires an existing runtime and never calls the runtime builder, preserving settings. Use a separate checkout when updating a trial installation. Both modes leave activation to a full reboot.

## Boot splash

Fresh installs and updates hide the firmware rainbow and install the RX3
headphones artwork for Raspberry Pi OS's Plymouth `pix` theme. The artwork
appears when Plymouth starts after reboot. Systems without the `pix` theme
or `update-initramfs` skip the artwork step. The installer uses the existing
theme selection and boot arguments.

On Pi 5, a connected 720 × 1280 DSI panel gets artwork rotated 90°
counterclockwise for the tested Touch Display 2 landscape mounting. This
applies in automatic or DSI display mode. The RX3 interface rotation is
configured separately under Board and display setup.

To restore a previous setting, use the files saved under `config/` in the
printed `RX3-INSTALL-BACKUP-*` folder. Copy `config.txt` back to
`/boot/firmware/config.txt` to restore the firmware settings. Copy
`plymouth-splash.png` back to `/usr/share/plymouth/themes/pix/splash.png`
to restore the artwork, then run `sudo update-initramfs -u -k "$(uname -r)"`.
Reboot to see the restored settings.

## Board and display setup

The installer checks the board, 64-bit host and ARM32 application support
before replacing installed RX3 files. An update uses the built runtime, so
a new checkout does not need its own copy of the extracted firmware. If your
old checkout has local settings, copy `handoff/rx3.conf` and, if present,
`handoff/rx3-display.conf` into the new checkout before updating.

| Setup | Installer option | Hardware status |
| --- | --- | --- |
| Original 7-inch DSI, 800×480 | Default or `--display dsi` | Existing Pi 4 baseline tested with automatic display selection |
| Raspberry Pi Touch Display 2 on Pi 5 | `--display dsi --rotate 270 --touch auto` for the tested mounting orientation | Existing install switched from HDMI. RX3 started upright and SOURCE and BROWSE touch alignment passed. |
| Other OS-supported DSI panels | `--display dsi`, with `--rotate 90` or `270` if needed | Trial |
| 1024×600 HDMI panel with USB touch (this fork) | `--display hdmi --fit fit --filter area-sharp` | PC emulator only; not yet on a Pi |
| Other HDMI monitors or HDMI panels with USB touch | `--display hdmi`, with `--fit fit` to keep the 16:10 shape | Trial |
| Specific framebuffer | `--framebuffer /dev/fb1`, using the device your Pi reports | Trial |

Configure panel overlays and resolutions in Raspberry Pi OS. The RX3 installer
uses the framebuffer size reported by Linux. If multiple connector types share
a framebuffer, boot with only the desired screen enabled or choose the
framebuffer explicitly. If USB touches land mirrored or swapped, add `RX3_TOUCH_SWAP_XY=1`,
`RX3_TOUCH_INVERT_X=1` or `RX3_TOUCH_INVERT_Y=1` to `handoff/rx3.conf`. For USB touch, leave `--touch auto` or pass a stable
`--touch /dev/input/by-id/…` or `by-path` event device. Use `--touch mouse`
to prefer a USB mouse. Touch input and the presenter share the same rotation.
Installer choices are saved in `handoff/rx3-display.conf`. `--display auto`
resets framebuffer selection, `--rotate auto` restores rotation detection and
`--touch auto` restores input detection. `--fit stretch` and `--filter bilinear` go back to upstream's picture.

To switch an existing Pi 5 install from HDMI to Touch Display 2, boot with the DSI panel attached and HDMI unplugged. From the installer checkout, run `bash install-rx3.sh --update --display dsi --rotate 270 --touch auto` and reboot after it succeeds. The hardware test applied the equivalent settings directly and restarted RX3. The `--rotate` option applies to the RX3 interface, and Linux boot text may still appear sideways.

For further Pi 5 validation, boot with the chosen panel attached and use a spare system
image for a fresh install. Check that the display and touch logs agree on
framebuffer resolution and rotation. Test controls at the four corners,
then verify startup, both decks, master and headphone output, and update mode.
Repeat on Pi 4 with the original DSI screen to check for regressions.

## Verification after reboot

Check the picture fills the panel the right way round, and touch at the four corners. With `--fit fit` on a 1024×600
panel, the side column sits on the right: SOURCE, BROWSE, TAG LIST, PLAYLIST, SEARCH, MENU and SHORTCUT. Check that
each opens its screen and lights; that MENU held opens UTILITY; and that coming back from SOURCE lights the list
screen you came from. Check the native SEARCH keyboard.

On the deck screen, check VINYL / SLIP / Q on both decks and the COLOR FX box. On SOURCE, hold EJECT for 2 s and
remove the stick. On UTILITY, POWER OFF must need a continuous 3-second hold and cancel when released early; a
completed hold shuts down the Pi.

Check the FLX4: BROWSE-knob push from the deck screen (must open the library), rotary scrolling and push to load,
playback with both audio channels and headphones, the four-beat loop and exit, Gate Cue, Beat FX channel selection,
and the fork's combos (SHIFT + jog, DELETE / MEMORY, SMART CFX, SMART FADER with the crossfader, TAP / AUTO). Compare
the level meters with rekordbox. Look at `~/rx3-present.log` for the presenter's frame time with `area-sharp`.

## Mapping detail

Normal headphone CUE remains headphone cue; SHIFT + headphone CUE maps to per-deck QUANTIZE. This fork adds the SHIFT combinations and SMART buttons listed in [KEYMAP.md](../KEYMAP.md).

## Display timing

The preserved Pi-tested DRM VBlank implementation tries `/dev/dri/card1` and CRTC 92, then falls back to the configured software timer if unavailable. Different kernels may assign other IDs; inspect `~/rx3-present.log` if DRM timing is unavailable. No firmware renderer or audio algorithm is changed by the new top controls or keyboard colours.

## Backup and recovery

Before changing installed files, the combined installer saves host helper executables, the existing runtime shim, systemd service and RX3 udev rules in the printed `RX3-INSTALL-BACKUP-*` folder. Keep the original checkout too. If installation fails, do not reboot until the reported error is resolved or the saved files are restored. No automatic service restart or reboot is performed by the combined entry point.

The shared installer builds on the upstream Pi 5 runtime and installer in
[mutlisensor/Rx3-flx4](https://github.com/mutlisensor/Rx3-flx4). The board checks,
display selection and update path are changes in this fork.

## Checks completed

This fork: the presenter and touch bridge build for x86-64 and run in the PC emulator; `pc/test-layout.c` checks the
1024×600 fit layout, the side column and the touch mapping; the installer passes `bash -n`.

Upstream, for the v1.3 consolidation: both host C helpers compiled and linked on the build host, with implicit-function declarations treated as errors. Python bridge syntax and changed shell scripts passed syntax checks. A compiled layout check confirmed six non-overlapping button hit targets within 800×480 and the complete firmware viewport at 788×435, position (6,42). These checks do not replace ARM/Pi hardware testing.
