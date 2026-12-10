#!/bin/sh
# run.sh -- run the RX3 player and this repository's host helpers on a PC, in a window (PC only).
#
#   sh pc/run.sh [--usb DIR] [--no-usb] [--size WxH] [--fit|--stretch]
#                [--touch st|mt|mt-swap] [--filter area-sharp|area|nearest] [--no-sound]
#
#   --usb DIR           a rekordbox stick to offer as USB1 (default: the first mounted one with PIONEER/)
#   --size WxH          the fake panel (default 800x480)
#   --fit / --stretch   RX3_FIT for the presenter and touch bridge (default: stretch)
#   --filter            RX3_FILTER for the presenter (default: bilinear)
#   --touch             the fake touch panel: st single touch in pixels (default), mt
#                       type-B multitouch 0..4095 like a USB HID panel, mt-swap the same
#                       with swapped axes (add RX3_TOUCH_SWAP_XY=1 to the environment to fix)
#   --no-sound          keep the player silent even with a DDJ-FLX4 plugged in
#                       (PC_AUDIO_MS=40 in the environment: a bigger sound buffer if it clicks)
#
# The same pieces as on the Pi, in the same places:
#   * the player: the chroot in ../rootfs (built by handoff/build-rootfs.sh from XDJ-RX3 v1.19)
#     with its patched rbp-pi + fbshim.so / control shim, emulated under qemu-arm in a
#     throwaway container (inner.sh; image: $PC_WINDOW_IMAGE, see pc/Dockerfile);
#   * rx3-fb-present, rx3-touch-bridge (../hostbin, from build-hostbin.sh) and
#     controller-bridge.py run natively on the PC, as on the Pi's host side.
# What stands in for the Pi's hardware:
#   * the panel is a file (pcfake.so answers the fb ioctls, viewer.py shows it);
#   * the touchscreen is the mouse (viewer.py -> FIFO -> pcfake.so evdev -> touch bridge);
#   * the stick is a read-only bind plus a writable copy of its PIONEER folder, instead of
#     the Pi's fuse-overlayfs copy-on-write layer; the stick itself is never written;
#   * the sound card: qemu-user cannot pass ALSA PCM ioctls, so the player writes to null PCMs and
#     pcaudio.so copies master and headphones to two FIFOs; audio-out.py plays them on the FLX4
#     (outputs 1/2 and 3/4, as on the Pi). Under emulation it may click and drop out.
# A DDJ-FLX4 plugged into the PC drives it as on the Pi.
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
SOUND=1
# Container image with qemu-user (pc/Dockerfile: docker build -t rx3-pc pc/). An older image named rbpi4b-build works too.
IMAGE=${PC_WINDOW_IMAGE:-rx3-pc}
docker image inspect "$IMAGE" >/dev/null 2>&1 || { docker image inspect rbpi4b-build >/dev/null 2>&1 && IMAGE=rbpi4b-build; }

die() { echo "rx3-pc: $*" >&2; exit 2; }

while [ $# -gt 0 ]; do
    case $1 in
        --usb) USB=$2; USB_AUTO=0; shift 2 ;;
        --no-usb) USB=; USB_AUTO=0; shift ;;
        --size) SIZE=$2; shift 2 ;;
        --fit) FIT=fit; shift ;;
        --stretch) FIT=stretch; shift ;;
        --touch) TOUCH=$2; shift 2 ;;
        --filter) FILTER=$2; shift 2 ;;
        --no-sound) SOUND=0; shift ;;
        -h|--help) sed -n '2,15p' "$0"; exit 0 ;;
        *) die "unknown option $1" ;;
    esac
done
W=${SIZE%x*}; HH=${SIZE#*x}
case $TOUCH in st|mt|mt-swap) ;; *) die "--touch takes st, mt or mt-swap" ;; esac

[ -x "$R/root/pdj/rbp-pi" ] || die "no chroot at $R (run handoff/build-rootfs.sh first)"
[ -x "$B/rx3-fb-present" ] && [ -x "$B/rx3-touch-bridge" ] || die "no host helpers in $B"
docker image inspect "$IMAGE" >/dev/null 2>&1 || die "no docker image $IMAGE"
if pgrep -f "aseqdump -p .*" >/dev/null || pgrep -f "midi-bridge.py" >/dev/null; then
    echo "rx3-pc: warning: something else is reading the FLX4 (aseqdump/midi-bridge); the bridge may not get it" >&2
fi

if [ "$USB_AUTO" = 1 ]; then
    for d in /media/"$(id -un)"/*/ /run/media/"$(id -un)"/*/ /media/*/; do
        [ -d "${d}PIONEER" ] && { USB=${d%/}; break; }
    done
fi
[ -n "$USB" ] && echo "rx3-pc: USB1 = $USB (read-only)" || echo "rx3-pc: no USB stick"

# One player at a time: a second one would share this chroot's FIFOs, LED table and controller with the first.
pgrep -f '^/usr/bin/qemu-arm /root/pdj/rbp-pi' >/dev/null &&
    die "another emulated player is still running (close its window, or wait a few seconds for it to stop)"
# The panel the presenter draws on, and the touch FIFO the mouse feeds. The previous run's logs move to run.prev/.
rm -rf "$RUN.prev"; [ -d "$RUN" ] && mv "$RUN" "$RUN.prev"; mkdir -p "$RUN"
gcc -O2 -shared -fPIC -DPANEL_W="$W" -DPANEL_H="$HH" -o "$RUN/pcfake.so" "$HERE/pcfake.c" -ldl ||
    die "could not build pcfake.so"
truncate -s $((W * HH * 4)) "$RUN/panel.fb"
mkfifo -m 600 "$RUN/touch.fifo"
# mount-rx3.sh sizes the player's screen file for the shim's frame snapshot.
truncate -s 8196096 "$R/dev/fb0"
: > "$R/dev/rx3-ui-state"   # the presenter / touch bridge set it up
# Fresh GPIO inputs every run, as mount-rx3.sh gives the Pi (from chaparro2001/Rx3-flx4): the firmware writes zeros
# into this file of 0x01 bytes, and here it is a plain file kept between runs. A zero left on pin 126, the USB
# over-current input, hangs start-up before any key or sound works.
python3 -c "open('$R/dev/gpiodrv','wb').write(bytes([1])*4096)"
# An empty /tmp, as the Pi's fresh tmpfs (mount-rx3.sh): here it is a plain directory, and files left by the last
# run (the LED table, the bridge's state, the firmware's own FIFOs and locks) would be read as this run's until
# replaced, or for good if the new player never replaces them.
[ -d "$R/tmp" ] && find "$R/tmp" -mindepth 1 -delete
# No sound card in the container: the shim sends master/cue to rx3out/rx3cue,
# which on the PC are silent null PCMs (a failed open crashes the firmware).
[ "$HERE/pcaudio.so" -nt "$HERE/pcaudio.c" ] || "$HERE/arm-linux-gnueabi-gcc" -march=armv7-a -shared -fPIC -O2 -fno-builtin -nostdlib \
    -o "$HERE/pcaudio.so" "$HERE/pcaudio.c" || die "could not build pcaudio.so"
cp "$HERE/pcaudio.so" "$R/tmp/pcaudio.so"   # 0 channels -> 2 (see pcaudio.c)
printf 'pcm.rx3out { type null }\npcm.rx3cue { type null }\n' > "$R/etc/asound.conf"
# The sound on the FLX4 plugged into the PC: pcaudio.so writes to these FIFOs only when they exist.
if [ "$SOUND" = 1 ] && aplay -l 2>/dev/null | grep -q DDJFLX4; then
    mkfifo -m 600 "$R/tmp/rx3pc-master" "$R/tmp/rx3pc-cue"
    echo "rx3-pc: sound on the DDJ-FLX4 (master 1/2, headphones 3/4; may click under emulation)"
else
    [ "$SOUND" = 1 ] && echo "rx3-pc: no DDJ-FLX4 sound card on the PC: no sound"
fi

NAME=rx3-pc-$$
PIDS=
cleanup() {
    trap - EXIT INT TERM
    [ -n "$PIDS" ] && kill $PIDS 2>/dev/null
    if docker container inspect "$NAME" >/dev/null 2>&1; then
        docker stop -t 10 "$NAME" >/dev/null 2>&1
        docker rm -f "$NAME" >/dev/null 2>&1
    fi
    echo "rx3-pc: stopped (logs in $RUN)"
}
trap cleanup EXIT
trap 'exit 130' INT TERM

set --
if [ -n "$USB" ]; then
    # Firmware 1.19 opens PIONEER/rekordbox/export.pdb read-write; on a read-only stick
    # that fails (EROFS) and it falls back to folder mode. On the Pi they put a
    # fuse-overlayfs copy-on-write layer over the stick; here PIONEER/ is copied once
    # per export (keyed, like the Pi's overlays, by the databases' hashes) and shown writable, the
    # rest of the stick stays read-only. The stick itself is never written.
    KEY=$(cat "$USB"/PIONEER/rekordbox/export.pdb "$USB"/PIONEER/rekordbox/exportExt.pdb 2>/dev/null | sha256sum | cut -c1-16)
    COW=$BASE/usb-cow/$KEY
    if [ -d "$USB/PIONEER" ] && [ ! -d "$COW/PIONEER" ]; then
        echo "rx3-pc: copying the stick's PIONEER folder once ($(du -sh "$USB/PIONEER" | cut -f1)) for the writable view"
        rm -rf "$BASE/usb-cow"; mkdir -p "$COW.tmp"
        cp -r "$USB/PIONEER" "$COW.tmp/" && mv "$COW.tmp" "$COW" || die "could not copy PIONEER"
    fi
    set -- --mount "type=bind,src=$USB,dst=/usb,readonly" -e PCW_USBNAME="$(basename "$USB")"
    [ -d "$COW/PIONEER" ] && set -- "$@" -v "$COW:/usbcow"
fi
echo "rx3-pc: starting the player under qemu-arm (the first screen takes a while)"
docker run --rm --name "$NAME" \
    --cap-add SYS_ADMIN --cap-add SYS_NICE --cap-add SYS_PTRACE --ulimit rtprio=99:99 --ulimit memlock=-1:-1 \
    --security-opt apparmor=unconfined \
    "$@" -e PCW_UID="$(id -u)" -e RX3_FW_IDLE_FPS -e RX3_QUANTIZE -e RX3_SEARCH_LATIN -e RX3_TEMPO_WHOLE_BPM -e RX3_BROWSE_BACK -e RX3_RMX \
    $(env | sed -n 's/^\(RX3_RMX_[A-Z_]*\)=.*/-e \1/p') \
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
if [ -p "$R/tmp/rx3pc-master" ]; then
    python3 -I "$HERE/audio-out.py" "$R/tmp/rx3pc-master" "$R/tmp/rx3pc-cue" >"$RUN/audio.log" 2>&1 &
    PIDS="$PIDS $!"
fi
# The controller bridge, once the player is up (rx3-start.sh waits 4 s; emulation is slower).
(
    until grep -q "control adapter ready" "$RUN/rx3-player.log" 2>/dev/null; do
        kill -0 "$DPID" 2>/dev/null || exit 0
        sleep 1
    done
    cd "$H" && RX3_BRIDGE_LOG=1 exec python3 controller-bridge.py
) >"$RUN/controller.log" 2>&1 &
PIDS="$PIDS $!"

python3 -I "$HERE/viewer.py" "$RUN/panel.fb" "$W" "$HH" "$DPID" "$RUN/touch.fifo"
echo "rx3-pc: viewer exited with status $?"
