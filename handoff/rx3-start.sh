#!/bin/bash
# Launch the XDJ-RX3 player (firmware 1.19) inside its chroot on a Raspberry Pi 4 or 5. Runs as root.
# Layout is resolved by rx3-env.sh: chroot $RX3_ROOT, tools $RX3_HOME, logs $RX3_LOGDIR/rx3-*.log
set -u
. "$(dirname "$(readlink -f "$0")")/rx3-env.sh"
R=$RX3_ROOT; H=$RX3_HOME; U=$RX3_USER
LOG=$RX3_LOGDIR/rx3-player.log
mkdir -p $RX3_LOGDIR && chown $RX3_USER: $RX3_LOGDIR   # /run is emptied at boot (install.sh also adds a tmpfiles rule)
if pgrep -x rbp-pi >/dev/null; then echo "RX3 player already running"; exit 0; fi

# --- host preparation ---------------------------------------------------------
# The console on tty1 (Raspberry Pi OS autologins a shell there) keeps blinking its text cursor on the same
# framebuffer the UI is drawn to. Hide it for the player's lifetime; rx3-stop.sh shows it again.
[ -w /sys/class/graphics/fbcon/cursor_blink ] && echo 0 > /sys/class/graphics/fbcon/cursor_blink 2>/dev/null
if [ -n "$RX3_FB" ]; then
  blank="/sys/class/graphics/${RX3_FB##*/}/blank"
  [ ! -w "$blank" ] || echo 0 > "$blank" 2>/dev/null
fi
[ -w /dev/tty1 ] && printf '\033[?25l' > /dev/tty1 2>/dev/null
$H/mount-rx3.sh >/dev/null
# Root helper that performs the firmware's own USB STOP unmounts (see rx3-priv.sh); its FIFO must exist before launch.
systemctl is-active -q rx3-priv.service || systemd-run --quiet --unit=rx3-priv --collect -p Restart=on-failure $H/rx3-priv.sh
for i in $(seq 1 20); do [ -p $R/dev/rx3-priv ] && break; sleep 0.1; done
# Cap the CPU clock while the player runs (RX3_CPU_MAX_MHZ, rx3-env.sh): less voltage, less heat. rx3-stop.sh restores it.
if [ "${RX3_CPU_MAX_MHZ:-0}" -gt 0 ] 2>/dev/null; then
  for c in /sys/devices/system/cpu/cpu[0-9]*/cpufreq; do
    [ -w $c/scaling_max_freq ] || continue
    want=$((RX3_CPU_MAX_MHZ * 1000)); hw=$(cat $c/cpuinfo_max_freq); [ $want -gt $hw ] && want=$hw
    echo $want > $c/scaling_max_freq
  done
fi
# Keep the kernel default RT throttle (95%) so runaway SCHED_RR firmware threads cannot starve Wi-Fi/USB work.
sysctl -q -w kernel.sched_rt_runtime_us=950000
touch $R/dev/printkdrv0; mountpoint -q $R/dev/printkdrv0 || mount --bind /dev/null $R/dev/printkdrv0

# --- audio card: the first connected known DJ controller (controllers.py), else the ALSA loopback ---------
CARD=""; CONTROLLER=""; PROFILE=""
# Avoid power-cycling the Pi 4 BCM2711 USB hub during controller detection.
# Keep the existing recovery behaviour on Pi 5 and other boards.

# When the service starts well after power-on (it waits for the network), the kernel has long since enumerated
# everything, so a controller that is still missing is wedged: cut its power straight away instead of waiting 10 s.
first_cut=10; [ "$(cut -d. -f1 /proc/uptime)" -ge 10 ] && first_cut=1
for wait in $(seq 1 30); do                       # the controller can enumerate a few seconds after boot
  if det=$(python3 "$H/controllers.py" detect 2>/dev/null); then
    CARD=${det##*alsa=}
    PROFILE=${det#* id=}; PROFILE=${PROFILE%% *}
    CONTROLLER=${det#* name=}; CONTROLLER=${CONTROLLER%% *}
  fi
  [ -n "$CARD" ] && break
  # A bus-powered controller that was attached while the Pi powered up often comes up wedged: lit, but never
  # signalling on USB, and nothing short of removing its power revives it. The Pi 5 has no per-port power
  # switching (uhubctl "off" only disables the port; the device stays lit), but the RP1 has one USB_VBUS_EN
  # line for all ports, so cut that for a few seconds. Every USB device re-enumerates afterwards, which is
  # why this only runs before any media is attached, and at most twice.
  if [ "$RX3_BOARD" != pi4 ] && { [ $wait = $first_cut ] || [ $wait = $((first_cut + 12)) ]; } && ! findmnt -rn -o TARGET | grep -q "^$R/media/"; then
    chip=$(gpioinfo 2>/dev/null | awk '/^gpiochip/{c=$1} /USB_VBUS_EN/{print c}' | head -1)
    if [ -n "$chip" ] && command -v gpioset >/dev/null; then
      logger -t rx3 "no DJ controller after ${wait}s: cutting USB power (USB_VBUS_EN on $chip) for 5 s"
      timeout 5 gpioset -c "$chip" USB_VBUS_EN=0; timeout 1 gpioset -c "$chip" USB_VBUS_EN=1
    elif command -v uhubctl >/dev/null; then
      # Other boards: uhubctl can switch real power on some hubs (Pi 4 root hub, powered hubs).
      for hub in $(uhubctl 2>/dev/null | sed -n 's/^Current status for hub \([^ ]*\).*/\1/p'); do
        logger -t rx3 "no DJ controller after ${wait}s: power-cycling hub $hub"
        uhubctl -l "$hub" -a cycle -d 5 >/dev/null 2>&1
      done
    fi
  fi
  sleep 1
done
if [ -z "$CARD" ]; then
  lsmod | grep -q snd_aloop || modprobe snd_aloop pcm_substreams=1
  CARD=Loopback
fi
echo "hw:CARD=$CARD" > $R/etc/rx3-ctl
audio_settings=(-e "s/hw:2,0/hw:CARD=$CARD,DEV=0/")
if [ "$PROFILE" = grv6 ]; then
  # Match the reference GRV6 route's PCM buffering.
  audio_settings+=(-e 's/period_size 128/period_size 256/' -e 's/buffer_size 512/buffer_size 1024/')
fi
sed "${audio_settings[@]}" "$H/asound.conf" > "$R/etc/asound.conf"
echo "audio card: $CARD${CONTROLLER:+ ($CONTROLLER)}"

# --- reset the touch UI state (the presenter / touch bridge set it up again), then start the firmware ---
: > $R/dev/rx3-ui-state
chmod 600 $R/dev/rx3-ui-state
chown $U:$U $R/dev/rx3-ui-state
ulimit -r 99; ulimit -l unlimited; ulimit -c 0
cd $RX3_USERHOME
# The player's output, up to RX3_LOG_MAX_MB; past that it is read and dropped, so the player never blocks on it.
log_capped() {
  if [ "${RX3_LOG_MAX_MB:-0}" -gt 0 ]; then { head -c $((RX3_LOG_MAX_MB * 1048576)); printf '\n[log stopped at %s MB]\n' "$RX3_LOG_MAX_MB"; cat > /dev/null; } > "$1"
  else cat > "$1"; fi
}
# The RMX: one more preload, and the player gets every RX3_RMX_* setting the environment has.
PRELOAD=/lib/fbshim.so
[ "$RX3_RMX" = 1 ] && [ -f $R/lib/librx3_rmx.so ] && PRELOAD=$PRELOAD:/lib/librx3_rmx.so
RMX_ENV=$(env | grep '^RX3_RMX_[A-Z_]*=[^ ]*$' | tr '\n' ' ')
nohup chroot --userspec=$RX3_UID:$RX3_GID --groups=$RX3_GROUPS $R /bin/busybox sh -c \
  "cd /root/pdj && exec env LD_PRELOAD=$PRELOAD $RMX_ENV RX3_FW_IDLE_FPS=$RX3_FW_IDLE_FPS RX3_FW_FPS=$RX3_FW_FPS RX3_QUANTIZE=$RX3_QUANTIZE RX3_SEARCH_LATIN=$RX3_SEARCH_LATIN RX3_TEMPO_WHOLE_BPM=$RX3_TEMPO_WHOLE_BPM RX3_BROWSE_BACK=$RX3_BROWSE_BACK /root/pdj/rbp-pi -a" 2>&1 < /dev/null | log_capped $LOG &
echo "player started"

# --- host-side helpers: controller MIDI bridge, display presenter, touch bridge ------------------
sleep 4
if [ -n "$CONTROLLER" ]; then
  : > $RX3_LOGDIR/rx3-controller.log; chown $U: $RX3_LOGDIR/rx3-controller.log
  $H/bridge-start.sh
fi
# A framebuffer only exists for a display that was connected at boot: with nothing plugged in, the kernel
# finds no CRTC and creates none, so there is nothing for the presenter to draw on. rx3-env.sh picks the
# DSI touch panel when there is one, else the first framebuffer (RX3_FB overrides).
if [ -z "$RX3_FB" ] || [ ! -e "$RX3_FB" ]; then
  echo "no framebuffer for display selection $RX3_DISPLAY: the player is running without a display."
  echo "  Connect a display (HDMI or the DSI touch panel) and reboot: framebuffers are created at boot, not on hotplug."
  for c in /sys/class/drm/card*-*; do
    [ -e "$c/status" ] && echo "  $(basename "$c"): $(cat "$c/status")"
  done
elif [ ! -x $RX3_BINDIR/rx3-fb-present ]; then
  echo "rx3-fb-present is missing from $RX3_BINDIR: run ./install.sh to build it."
else
  echo "display: $RX3_FB ($(cat /sys/class/graphics/$(basename $RX3_FB)/name 2>/dev/null) $(cat /sys/class/graphics/$(basename $RX3_FB)/virtual_size 2>/dev/null))${RX3_ROTATE:+ rotate=$RX3_ROTATE}"
  pgrep -x rx3-fb-present >/dev/null || nohup sudo -u $U env RX3_FB="$RX3_FB" RX3_ROTATE="$RX3_ROTATE" RX3_FIT="$RX3_FIT" RX3_FPS="$RX3_FPS" RX3_FILTER="$RX3_FILTER" RX3_FONT="${RX3_FONT:-}" $RX3_BINDIR/rx3-fb-present $R/dev/fb0 > $RX3_LOGDIR/rx3-present.log 2>&1 < /dev/null &
fi
$H/input-hotplug.sh     # touchscreen if present, else USB mouse

# --- USB media: attach the first removable partition via copy-on-write overlay and notify -------
# The firmware learns about a stick from "connect"/"mount" messages on its udev FIFOs; a message written before it
# has them open is lost. Wait until the control adapter is up and the FIFOs are held open, then attach at once.
(
  for i in $(seq 1 60); do
    P=$(pgrep -x rbp-pi) || break
    grep -q "control adapter ready" $LOG 2>/dev/null && ls -l /proc/$P/fd 2>/dev/null | grep -q "udev_usbctn2" && break
    sleep 0.5
  done
  for dev in /dev/sd?1; do [ -b "$dev" ] && RX3_USB_SETTLED=1 $H/usb-hotplug.sh add "$dev"; done
  # Quantize: a stick's MY SETTINGS can set it per deck when the stick loads, so apply RX3_QUANTIZE after attaching
  # (control-shim.c key 0xFFFE).
  sleep 4; python3 -c "import os,struct; f=os.open('$R/dev/rx3-control',os.O_WRONLY|os.O_NONBLOCK); os.write(f,struct.pack('<iiiifi',0xFFFE,0,0,0,0.0,0))"
) > $RX3_USB.log 2>&1 < /dev/null &
# Watchdog: restart the player if it exits or its audio thread stops (rx3-watchdog.sh, RX3_AUTO_RESTART).
[ "$RX3_AUTO_RESTART" = 1 ] && { systemctl reset-failed rx3-watchdog.service 2>/dev/null; systemd-run --quiet --unit=rx3-watchdog --collect $H/rx3-watchdog.sh; }
exit 0
