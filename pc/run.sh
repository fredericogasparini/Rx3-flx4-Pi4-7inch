#!/bin/sh
# run.sh -- mikayla-fox/Rx3-flx4-Pi4-7inch on this PC, in a window.
#
#   sh ~/rx3-mikayla/pc/run.sh [--usb DIR] [--no-usb] [--size WxH] [--fit|--stretch]
#                              [--touch st|mt|mt-swap] [--filter area-sharp|area|nearest]
#
#   --fit / --stretch   RX3_FIT for the presenter and touch bridge (default: theirs, stretch)
#   --filter            RX3_FILTER for the presenter (default: theirs, bilinear)
#   --touch             the fake touch panel: st single touch in pixels (default), mt
#                       type-B multitouch 0..4095 like a USB HID panel, mt-swap the same
#                       with swapped axes (add RX3_TOUCH_SWAP_XY=1 to the environment to fix)
#
# Their own pieces, unchanged, in their own places:
#   * the player: their chroot (~/rx3-mikayla/rootfs, built by their build-rootfs.sh
#     from XDJ-RX3 v1.19) with their patched rbp-pi + fbshim.so/control-shim,
#     emulated under qemu-arm in a throwaway container (inner.sh);
#   * rx3-fb-present (their presenter: scaling, sidebar, labels), rx3-touch-bridge
#     and controller-bridge.py run natively on the PC, as on the Pi's host side.
# What stands in for the Pi's hardware:
#   * the 7" DSI panel is a file (pcfake.so answers the fb ioctls, viewer.py shows it);
#   * the touchscreen is the mouse (viewer.py -> FIFO -> pcfake.so evdev -> touch-bridge);
#   * the stick is a read-only bind instead of their fuse-overlayfs copy-on-write layer;
#   * no sound (qemu-user cannot pass ALSA PCM ioctls).
# Nothing here touches rbpi4b-flx4, the Pi, or their Downloads copy.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
BASE=$(cd "$HERE/.." && pwd)
H=$BASE/handoff
R=$BASE/rootfs
B=$BASE/hostbin
RUN=$BASE/run
SIZE=800x480
FIT=${RX3_FIT:-}
TOUCH=${PCFAKE_TOUCH:-st}
FILTER=${RX3_FILTER:-}
USB=
USB_AUTO=1
IMAGE=${PC_WINDOW_IMAGE:-rbpi4b-build}

die() { echo "mikayla-pc: $*" >&2; exit 2; }

while [ $# -gt 0 ]; do
    case $1 in
        --usb) USB=$2; USB_AUTO=0; shift 2 ;;
        --no-usb) USB=; USB_AUTO=0; shift ;;
        --size) SIZE=$2; shift 2 ;;
        --fit) FIT=fit; shift ;;
        --stretch) FIT=stretch; shift ;;
        --touch) TOUCH=$2; shift 2 ;;
        --filter) FILTER=$2; shift 2 ;;
        -h|--help) sed -n '2,28p' "$0"; exit 0 ;;
        *) die "unknown option $1" ;;
    esac
done
W=${SIZE%x*}; HH=${SIZE#*x}
case $TOUCH in st|mt|mt-swap) ;; *) die "--touch takes st, mt or mt-swap" ;; esac

[ -x "$R/root/pdj/rbp-pi" ] || die "no chroot at $R (run their build-rootfs.sh first)"
[ -x "$B/rx3-fb-present" ] && [ -x "$B/rx3-touch-bridge" ] || die "no host helpers in $B"
docker image inspect "$IMAGE" >/dev/null 2>&1 || die "no docker image $IMAGE"
if pgrep -f "aseqdump -p .*" >/dev/null || pgrep -f "midi-bridge.py" >/dev/null; then
    echo "mikayla-pc: warning: something else is reading the FLX4 (aseqdump/midi-bridge); their bridge may not get it" >&2
fi

if [ "$USB_AUTO" = 1 ]; then
    for d in /media/"$(id -un)"/*/ /run/media/"$(id -un)"/*/ /media/*/; do
        [ -d "${d}PIONEER" ] && { USB=${d%/}; break; }
    done
fi
[ -n "$USB" ] && echo "mikayla-pc: USB1 = $USB (read-only)" || echo "mikayla-pc: no USB stick"

# The panel the presenter draws on, and the touch FIFO the mouse feeds.
rm -rf "$RUN"; mkdir -p "$RUN"
gcc -O2 -shared -fPIC -DPANEL_W="$W" -DPANEL_H="$HH" -o "$RUN/pcfake.so" "$HERE/pcfake.c" -ldl ||
    die "could not build pcfake.so"
truncate -s $((W * HH * 4)) "$RUN/panel.fb"
mkfifo -m 600 "$RUN/touch.fifo"
# mount-rx3.sh sizes the player's screen file for the shim's frame snapshot.
truncate -s 8196096 "$R/dev/fb0"
python3 -c "import struct;open('$R/dev/rx3-ui-state','wb').write(struct.pack('<I6fII',0x52583332,1,.6,0,1,.5,.5,0,1))"
# No sound card in the container: their shim sends master/cue to rx3out/rx3cue,
# which on the PC are silent null PCMs (a failed open crashes the firmware).
cp "$HERE/pcaudio.so" "$R/tmp/pcaudio.so"   # 0 channels -> 2 (see pcaudio.c)
printf 'pcm.rx3out { type null }\npcm.rx3cue { type null }\n' > "$R/etc/asound.conf"

NAME=mikayla-pc-$$
PIDS=
cleanup() {
    trap - EXIT INT TERM
    [ -n "$PIDS" ] && kill $PIDS 2>/dev/null
    if docker container inspect "$NAME" >/dev/null 2>&1; then
        docker stop -t 10 "$NAME" >/dev/null 2>&1
        docker rm -f "$NAME" >/dev/null 2>&1
    fi
    echo "mikayla-pc: stopped (logs in $RUN)"
}
trap cleanup EXIT
trap 'exit 130' INT TERM

set --
if [ -n "$USB" ]; then
    # Firmware 1.19 opens PIONEER/rekordbox/export.pdb read-write; on a read-only stick
    # that fails (EROFS) and it falls back to folder mode. On the Pi they put a
    # fuse-overlayfs copy-on-write layer over the stick; here PIONEER/ is copied once
    # per export (keyed like theirs by the databases' hashes) and shown writable, the
    # rest of the stick stays read-only. The stick itself is never written.
    KEY=$(cat "$USB"/PIONEER/rekordbox/export.pdb "$USB"/PIONEER/rekordbox/exportExt.pdb 2>/dev/null | sha256sum | cut -c1-16)
    COW=$BASE/usb-cow/$KEY
    if [ -d "$USB/PIONEER" ] && [ ! -d "$COW/PIONEER" ]; then
        echo "mikayla-pc: copying the stick's PIONEER folder once ($(du -sh "$USB/PIONEER" | cut -f1)) for the writable view"
        rm -rf "$BASE/usb-cow"; mkdir -p "$COW.tmp"
        cp -r "$USB/PIONEER" "$COW.tmp/" && mv "$COW.tmp" "$COW" || die "could not copy PIONEER"
    fi
    set -- --mount "type=bind,src=$USB,dst=/usb,readonly" -e PCW_USBNAME="$(basename "$USB")"
    [ -d "$COW/PIONEER" ] && set -- "$@" -v "$COW:/usbcow"
fi
echo "mikayla-pc: starting their player under qemu-arm (the first screen takes a while)"
docker run --rm --name "$NAME" \
    --cap-add SYS_ADMIN --cap-add SYS_NICE --cap-add SYS_PTRACE --ulimit rtprio=99:99 --ulimit memlock=-1:-1 \
    --security-opt apparmor=unconfined \
    "$@" -e PCW_UID="$(id -u)" \
    -v "$R:/r" -v "$RUN:/out" -v "$HERE/inner.sh:/inner.sh:ro" \
    "$IMAGE" sh /inner.sh >"$RUN/container.log" 2>&1 &
DPID=$!
PIDS="$DPID"

export RX3_HOME="$H" RX3_ROOT="$R" RX3_USERHOME="$BASE" RX3_ALLOW_SYSTEM_USER=1
export RX3_FB="$RUN/panel.fb" RX3_ROTATE=0 RX3_FIT="$FIT" RX3_FILTER="$FILTER" PCFAKE_TOUCH="$TOUCH"
LD_PRELOAD="$RUN/pcfake.so" FAKEFB_PATH="$RUN/panel.fb" \
    "$B/rx3-fb-present" "$R/dev/fb0" "$RUN/panel.fb" >"$RUN/present.log" 2>&1 &
PIDS="$PIDS $!"
LD_PRELOAD="$RUN/pcfake.so" FAKEFB_PATH="$RUN/panel.fb" FAKETOUCH_DEV="$RUN/touch.fifo" \
    "$B/rx3-touch-bridge" "$RUN/touch.fifo" "$R/dev/tsc2007_2-0048" >"$RUN/touch.log" 2>&1 &
PIDS="$PIDS $!"
# Their bridge, once the player is up (rx3-start.sh waits 4 s; emulation is slower).
(
    until grep -q "control adapter ready" "$RUN/rx3-player.log" 2>/dev/null; do
        kill -0 "$DPID" 2>/dev/null || exit 0
        sleep 1
    done
    cd "$H" && RX3_BRIDGE_LOG=1 exec python3 controller-bridge.py
) >"$RUN/controller.log" 2>&1 &
PIDS="$PIDS $!"

python3 -I "$HERE/viewer.py" "$RUN/panel.fb" "$W" "$HH" "$DPID" "$RUN/touch.fifo"
echo "mikayla-pc: viewer exited with status $?"
