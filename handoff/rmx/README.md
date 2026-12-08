# The RMX

An RMX-1000 style remix effect on the RX3's MASTER output, played from the touch screen and the pads. It is a
library preloaded into the player (`librx3_rmx.so`, after `fbshim.so`), built for firmware 1.19 only.

## Using it

- **The BEAT FX tab is RMX.** Tap it and the BEAT FX / X-PAD strip becomes one row of controls:
  `KEY | H`, the X-PAD (a window of LED dots), `KICK SNARE CLAP H.HAT`, `BPM | OD | X`.
  STATUS, or any pad-mode key, brings the player's own panels back.
- **KEY**: drag up or down on it to change the pitch, one semitone per 12 px. A single tap resets it to 0.
- **X-PAD**: a finger on it rolls the selected sound at its zone's length, 1 beat at the left down to 1/16 at the
  right (with a loop recorded, it also speeds the loop up); slide to change it, lift to stop. Off while OVERDUB is on.
  The X-PAD is 65 px tall, the other controls 39 px.
- **H** latches HOLD. **OD** (OVERDUB) records a one-bar loop of the sounds, **X** clears it.
- **BPM** opens the second page: `TAP`, then `AUTO /2 - (tempo) + x2` (hold + or - to keep stepping; a tap on the tempo
  takes the MASTER deck's), `QUANTIZE` (a tap turns it on or off; on, a roll starts on the beat grid and OVERDUB hits
  snap to it), and `>` back to the first page.
- **Pads**, while the RMX row is up and the pads are in BEAT LOOP mode: deck 1 pads 1..7 roll at 1/16, 1/8, 1/4,
  1/2, 1, 2 and 4 beats, pad 8 is HOLD; deck 2 pads 1..4 are the sounds, 5 OVERDUB, 6 DELETE (hold it), 8 HOLD.
- **Level**: the FLX4's MIC LEVEL knob (`RX3_RMX_LEVEL_CC`). The controller bridge sets the AUX selector to
  PORTABLE, which arms the RMX, and the knob becomes the RMX's level. The BEAT FX itself is never touched.
- The tempo comes from the music (an onset tracker), helped by the MASTER deck's BPM.

## Settings

`RX3_RMX=0` (in `rx3-env.sh` or the environment) leaves the player exactly as it is. The other `RX3_RMX_*` settings
are read by the library itself; they are listed at the top of [`roll/rx3_rmx.c`](roll/rx3_rmx.c).

## How it is built

`build-rootfs.sh` does all of it:

| Piece | Where it comes from | In the chroot |
|---|---|---|
| `librx3_rmx.so` | `core/*.c` and `roll/rx3_rmx.c`, cross compiled `-nostdlib` like the shims | `/lib/` |
| The tab and the row's lettering | `make-assets.py`, from the player's own `imagedata.dat` and Liberation Sans (needs `python3-pil`, `fonts-liberation`) | `/root/pdj/rmx/*.rgb565` |
| The four drum sounds | `sounds/*.wav` | `/root/pdj/rmx/` |
| The image lookup's bound | `patch-player.py` (0x1d192c), so the private images are found | `rbp-pi` |

Nothing taken from the firmware is stored here: the artwork is generated from the recovered firmware at build time.

| File | What it does |
|---|---|
| `core/rx3_core.h` | The interface between the core and the module |
| `core/rx3_hooks.c` | Detours at firmware functions (guarded by their first 8 bytes), the log, the clock |
| `core/rx3_input.c` | Panel keys, pads and pad lights |
| `core/rx3_audio.c` | The master bus, before the microphone talkover |
| `core/rx3_screen.c`, `rx3_pad_layout.h` | The tab, the row (drawn by the player's own renderer) and its touch, and the library's start-up |
| `roll/rx3_rmx.c` and its headers | The effect: roll, sounds, OVERDUB, KEY, tempo, the row's widgets |

## Licence and credit

Derived from the [XDJ-RX3 Toolkit](https://rx3.marcocinquantasei.com) 1.42 (its core and its RMX-1000 Roll module),
cut down to this one effect. The code in this directory is under the Mozilla Public License 2.0 ([LICENSE](LICENSE)),
as each file's SPDX header says; the drum sounds in `sounds/` are the ones the Toolkit's Roll module ships. The firmware, its artwork and Pioneer's trademarks are not
covered by it, and none of them is distributed here.
