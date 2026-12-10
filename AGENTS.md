# Working on this repository

Guide for people and coding agents (Claude Code reads it through `CLAUDE.md`). What the project is: the real
XDJ-RX3 firmware 1.19 player, run in an ARM32 chroot on a Raspberry Pi 4B, with a DDJ-FLX4 as controller and sound
card and a 1024x600 HDMI panel with USB touch. User-facing docs: [README.md](README.md), [INSTALL.md](INSTALL.md),
[KEYMAP.md](KEYMAP.md), [STATUS.md](STATUS.md), [ROADMAP.md](ROADMAP.md). Technical notes: `handoff/PI-SETUP-NOTES.md`.

## Rules

- **Never commit or distribute Pioneer/AlphaTheta material**: the firmware zip, anything under `handoff/extracted/`
  or `handoff/pi-runtime/`, the player binaries `rbp` / `rbp-pi`, the decryption key `aes256.key`, the official
  source zips, or the chroot `rootfs/`. `.gitignore` covers them; check `git status` before every commit.
- **Never flash anything** to an XDJ-RX3, a controller or any other device. The firmware is only unpacked and run
  in a chroot.
- **Keep PC-only tools in `pc/`.** `handoff/` is what is copied to the Pi; nothing there may depend on `pc/`.
- Docs and code comments are in **English**. Every change goes into [`docs/CHANGES.md`](docs/CHANGES.md), and
  [`STATUS.md`](STATUS.md) says what was tested where (the PC emulator or a Pi).
- The addresses in the shims and patches are for **firmware 1.19 only**. Before writing to a firmware address,
  check the bytes there first (see "Changing the player" below).
- Upstream is [mikayla-fox/Rx3-flx4-Pi4-7inch](https://github.com/mikayla-fox/Rx3-flx4-Pi4-7inch) (remote
  `mikayla`); credit ideas taken from other projects in `docs/CHANGES.md` and the README.

## Layout

| Path | What it is |
|---|---|
| `handoff/fbshim.c` | Preloaded into the player: fakes `/dev/fb0` and device ioctls, copies each finished frame into the snapshot (`fb-frame.h`), paces idle screens, routes ALSA to the controller. Built together with `control-shim.c` into `fbshim.so` |
| `handoff/control-shim.c` | Also preloaded: reads key commands from the `/dev/rx3-control` FIFO and injects them into the firmware's key queue; publishes the panel LED table to `/tmp/rx3-leds`; sets up the mixer; runtime hooks (accent-free search) |
| `handoff/patch-player.py` | Static patches to the player binary (`rbp` → `rbp-pi`): clock, drawing depth (`RX3_FW_BPP`), GPIO stubs, audio profile |
| `handoff/fb-present.c`, `pi-controls.h`, `scale-kernel.h` | Host-side presenter: scales the snapshot to the panel, draws the side column and in-picture buttons, recognises the firmware's screens from pixels |
| `handoff/touch-bridge.c` | Touch/mouse → the firmware's touch device, and the side column's buttons |
| `handoff/controller-bridge.py`, `controllers.py` | MIDI from the DDJ → firmware keys; firmware LEDs → controller lights and meters |
| `handoff/rx3-env.sh`, `rx3_env.py` | Paths and every `RX3_*` setting with its default |
| `handoff/rx3-start.sh`, `rx3-stop.sh`, `mount-rx3.sh`, `*-hotplug.sh`, `rx3-watchdog.sh` | Start-up, mounts, USB and controller hotplug, watchdog (run by the `rx3` service) |
| `handoff/build-rootfs.sh` | Builds the chroot from the recovered firmware and compiles `fbshim.so` |
| `handoff/install.sh`, `install-rx3.sh` | Install on the Pi (`install.sh doctor` checks prerequisites) |
| `handoff/rmx/` | The RMX (MPL-2.0, from the XDJ-RX3 Toolkit): `librx3_rmx.so`, preloaded after `fbshim.so` when `RX3_RMX=1`; `make-assets.py` makes its artwork from `imagedata.dat` at build time. See its README |
| `pc/` | PC-only emulator and tools (below) |

## The firmware: recovering and unpacking it

Nothing from Pioneer is in the repository; the scripts fetch it from the official sources and check every hash:

```bash
cd handoff
python3 recover-firmware.py   # downloads XDJ-RX3_v119.zip from AlphaTheta's support site and Pioneer DJ's
                              # published GPL source package; takes the AES key from the source package,
                              # decrypts the update image and verifies the player (extracted/player/pdj/rbp)
python3 extract_cramfs.py     # unpacks the root filesystem: extracted/runtime-files/ + runtime-symlinks.json
./build-rootfs.sh             # assembles the chroot, runs patch-player.py, compiles fbshim.so
```

`firmware_image.py` holds the decryption and image parsing that `recover-firmware.py` uses. Run both scripts, in
that order (INSTALL.md, section 2). On a PC without the ARM cross compiler, put `pc/` first in `PATH`:
`pc/arm-linux-gnueabi-gcc` runs the compiler from the container image.

## Changing the player

The player (`rbp`) is an ARM32 soft-float EABI5 binary that is **not stripped**, so function names are there:

```bash
docker run --rm -v "$PWD/handoff:/h:ro" rx3-pc sh -c \
  'arm-linux-gnueabi-nm -C /h/rbp-pi | grep -i Search; arm-linux-gnueabi-objdump -d --start-address=0x1644fc --stop-address=0x164560 /h/rbp-pi'
```

Two ways to change its behaviour:

- **Static patch** in `patch-player.py` (`words(address, ...)`, `patch(address, bytes)`): fixed at chroot build
  time. Used for the drawing depth and the clock.
- **Runtime hook** in `control-shim.c`, from its constructor: check the first instruction words, `mprotect` the page,
  write `ldr pc, [pc, #-4]` plus the address of a replacement, restore R-X, flush the cache (ARM `cacheflush`
  syscall). Example: `install_search_fold()`. Firmware data is reached through fixed addresses (singletons such as
  the engine at `0x011492d8`) and its own functions are called through typed pointers (see `leave_cue_standby()`).

Shim rules: it is built with `-nostdlib -fno-builtin -march=armv7-a -mfpu=neon -mfloat-abi=softfp` (call-compatible
with the firmware's soft-float ABI), so declare the libc functions you use and keep it small. Log to stderr with a
`RX3 <area>:` prefix; it lands in `rx3-player.log`.

**Screen detection is by pixels.** The presenter decides which firmware screen is up from fixed pixels of the
firmware's own picture (`rx3_screen()` in `pi-controls.h`; the comments give the measured values). Anything the
firmware draws in a new place (a result count, a theme) can break it: capture the firmware frame (the snapshot in
the chroot's `/dev/fb0` at offset `RX3_FB_SNAP`, ARGB 1280x800) and pick points that stay clear on every screen.

## The PC emulator (`pc/`)

Runs the same chroot under qemu-user in a container, with the presenter, touch bridge and controller bridge
natively on the PC. A DDJ-FLX4 plugged into the PC works, sound included: `pc/pcaudio.c` copies master and
headphones to FIFOs and `pc/audio-out.py` plays them on the FLX4 (outputs 1/2 and 3/4). Under qemu it may click.

```bash
docker build -t rx3-pc pc/                       # once: cross compiler + qemu-user image
sh pc/build-hostbin.sh                           # after changing fb-present.c, touch-bridge.c or pi-controls.h
sh pc/run.sh --size 1024x600 --fit --touch mt    # the fork's panel; --usb DIR picks the rekordbox stick
sh pc/fw-depth.sh 16|32                          # switch the built chroot's drawing depth
gcc -O2 -Wall -Wno-misleading-indentation -Wno-unused-function -o /tmp/test-layout pc/test-layout.c -lm && /tmp/test-layout
```

After changing a shim, rebuild `rootfs/lib/fbshim.so` with the `build-rootfs.sh` compiler line (via
`pc/arm-linux-gnueabi-gcc`). Logs of the last run are in `run/`: `rx3-player.log` (player and shims, including the
"RX3 frames" statistics), `present.log`, `touch.log`, `controller.log`, `audio.log`; the run before it is kept in `run.prev/`. The panel is `run/panel.fb` (BGRX at the
`--size`).

Testing ARM code without the player: compile a small harness that `#include`s the shim source, statically, with
`-Wl,--unresolved-symbols=ignore-all`, and run it with `qemu-arm` in the container. Compare against a plain C
reference (the NEON paths and the search fold were checked this way).

## Checks before a commit

- `git status` shows no firmware, key, binary or generated directory.
- Shell: `bash -n`; Python: `python3 -m py_compile`; C: builds without new warnings; `test-layout` passes.
- Behaviour changes were tried in the emulator, and STATUS.md says so (or says it is untested).
- `docs/CHANGES.md` has an entry; README / KEYMAP / INSTALL updated when a setting or a control changed.
