#!/bin/sh
# fw-depth.sh -- switch the PC chroot's firmware drawing depth between 32 and 16 bpp (PC only).
#
#   sh pc/fw-depth.sh 16|32
#
# On the Pi the depth is RX3_FW_BPP when build-rootfs.sh builds the chroot. Here the chroot is already built, so redo
# just the two pieces that depend on it: the patched player (patch-player.py) and /etc/directfbrc. The player shim
# reads the depth back from the player itself. Run it with the emulator stopped.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd); H="$HERE/../handoff"; R="$HERE/../rootfs"
case "${1:-}" in 16|32) BPP=$1;; *) sed -n '2,8p' "$0"; exit 2;; esac
[ -f "$H/pi-runtime/rbp" ] || { echo "fw-depth: no $H/pi-runtime/rbp (run build-rootfs.sh once)" >&2; exit 1; }
(cd "$H" && RX3_FW_BPP=$BPP python3 patch-player.py) && cp -f "$H/rbp-pi" "$R/root/pdj/rbp-pi"
if [ "$BPP" = 16 ]; then D='depth=16'; F='pixelformat=RGB16'; else D='depth=32'; F='pixelformat=ARGB'; fi
sed -i -e "s/^depth=.*/$D/" -e "s/^pixelformat=.*/$F/" "$R/etc/directfbrc"
echo "fw-depth: the firmware now draws at $BPP bpp"; grep -E '^(depth|pixelformat)=' "$R/etc/directfbrc"
