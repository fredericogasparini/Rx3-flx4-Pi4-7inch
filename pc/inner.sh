#!/bin/sh
# Container half of run.sh: run the chroot (/r) under qemu-arm the way
# handoff/rx3-start.sh + mount-rx3.sh do on the Pi, minus what a PC cannot have
# (sound, GPIO power cycling, fuse-overlayfs). Runs as root in a throwaway
# container; the player itself runs as the host user, like on the Pi.
set -u
R=/r
U=${PCW_UID:-1000}
LOG=/out/rx3-player.log

cleanup() {
    trap - EXIT INT TERM
    kill -KILL -1 2>/dev/null
    sleep 1
    for m in $(awk '$2 ~ "^/r/media/usb1/sda1/" {print substr($2, 4)}' /proc/mounts); do umount -l "$R/$m"; done
    for m in media/usb1/sda1 hostproc dev/shm dev/null dev/zero dev/urandom dev/random dev/full; do
        mountpoint -q "$R/$m" && umount -l "$R/$m"
    done
    # The chroot's fake /proc/mounts is rewritten here as root: hand it back.
    chown "$U:$U" "$R/proc/mounts" "$R/proc/mounts.new" 2>/dev/null
    chown -R "$U:$U" /out 2>/dev/null
}
trap cleanup EXIT
trap 'exit 143' INT TERM

# mount-rx3.sh, the parts that apply
for f in null zero urandom random full; do
    [ -e "$R/dev/$f" ] || touch "$R/dev/$f"
    mount --bind "/dev/$f" "$R/dev/$f"
done
mkdir -p "$R/dev/shm" "$R/hostproc"
mount -t tmpfs -o size=64m,mode=1777 tmpfs "$R/dev/shm"
mount -t proc proc "$R/hostproc"        # control-shim.c reads the player's maps here
echo "1.19" > "$R/tmp/smdj.rev"; echo "1.19 [1.19:1.19]" > "$R/tmp/smdj2.rev"
chown "$U:$U" "$R/tmp/smdj.rev" "$R/tmp/smdj2.rev"
echo "hw:CARD=DDJFLX4" > "$R/etc/rx3-ctl"

# rx3-mtab.sh: the firmware drops any USB slot its mount table does not list
mtab() {
    {
        printf 'rootfs / rootfs rw 0 0\nproc /proc proc rw,relatime 0 0\nsysfs /sys sysfs rw,relatime 0 0\ntmpfs /tmp tmpfs rw,relatime 0 0\n'
        printf 'ubi6:settings /root/settings ubifs rw,relatime 0 0\nubi10:gui /root/gui ubifs ro,relatime 0 0\n'
        mountpoint -q "$R/media/usb1/sda1" && printf '/dev/sda1 /media/usb1/sda1 vfat rw,noatime 0 0\n'
    } > "$R/proc/mounts.new" && mv "$R/proc/mounts.new" "$R/proc/mounts" && chmod 644 "$R/proc/mounts"
}

# The stick: a read-only bind where they use a fuse-overlayfs copy-on-write layer
# (the firmware's writes to it fail here instead of landing in an overlay).
if [ -d /usb ]; then
    mkdir -p "$R/media/usb1/sda1" "$R/tmp/rx3-labels"
    if [ -d /usbcow/PIONEER ]; then
        # A writable root (the firmware's TMP0000.TMP lands here), the copied PIONEER/
        # read-write, and every other entry of the stick bound read-only.
        mount -t tmpfs -o mode=0777 tmpfs "$R/media/usb1/sda1"
        for e in /usb/* /usb/.[!.]*; do
            [ -e "$e" ] || continue
            n=$(basename "$e"); t="$R/media/usb1/sda1/$n"
            [ "$n" = PIONEER ] && continue
            if [ -d "$e" ]; then mkdir -p "$t"; else : > "$t"; fi
            mount --bind -o ro "$e" "$t"
        done
        chown -R "$U:$U" /usbcow/PIONEER
        mkdir -p "$R/media/usb1/sda1/PIONEER"
        mount --bind /usbcow/PIONEER "$R/media/usb1/sda1/PIONEER"
    else
        mount --bind -o ro /usb "$R/media/usb1/sda1"
    fi
    printf '%s\n' "${PCW_USBNAME:-USB}" > "$R/tmp/rx3-labels/usb1"
    chown -R "$U:$U" "$R/tmp/rx3-labels"
fi
mtab

# The RMX as on the Pi (rx3-start.sh): its library preloaded unless RX3_RMX=0, every RX3_RMX_* setting passed on.
PRELOAD=/lib/fbshim.so
[ "${RX3_RMX:-1}" != 0 ] && [ -f "$R/lib/librx3_rmx.so" ] && PRELOAD=$PRELOAD:/lib/librx3_rmx.so
RMX_ENV=$(env | grep '^RX3_RMX_[A-Z_]*=[^ ]*$' | tr '\n' ' ')
echo "pc: starting rbp-pi under qemu-arm (preloading $PRELOAD)"
chroot --userspec="$U:$U" "$R" /bin/busybox sh -c \
    "cd /root/pdj && exec env LD_PRELOAD=$PRELOAD:/tmp/pcaudio.so $RMX_ENV RX3_FW_IDLE_FPS=${RX3_FW_IDLE_FPS:-10} RX3_QUANTIZE=${RX3_QUANTIZE:-on} RX3_SEARCH_LATIN=${RX3_SEARCH_LATIN:-1} RX3_TEMPO_WHOLE_BPM=${RX3_TEMPO_WHOLE_BPM:-1} RX3_BROWSE_BACK=${RX3_BROWSE_BACK:-1} /root/pdj/rbp-pi -a" \
    >"$LOG" 2>&1 </dev/null &
RBP=$!

# rx3-start.sh's tail: once the control adapter is up and the USB FIFOs are open,
# attach the stick with the firmware's own udev protocol (rx3-control.py mount),
# then send the 0xFFFE "start-up done" record.
(
    n=0
    while [ "$n" -lt 90 ] && kill -0 "$RBP" 2>/dev/null; do
        grep -q "control adapter ready" "$LOG" 2>/dev/null &&
            ls -l /proc/[0-9]*/fd 2>/dev/null | grep -q udev_usbctn2 && break
        sleep 1; n=$((n + 1))
    done
    echo "pc: player ready after ${n}s"
    if [ -d /usb ]; then
        sleep 2
        timeout 5 sh -c 'printf connect > "$1"' sh "$R/proc/udev_usbctn1"
        sleep 1.5
        timeout 5 sh -c 'printf "mount /media/usb1/sda1" > "$1"' sh "$R/proc/udev_usb1"
        echo "pc: USB1 announced"
    fi
    sleep 4
    python3 -c "import os,struct; f=os.open('$R/dev/rx3-control',os.O_WRONLY|os.O_NONBLOCK); os.write(f,struct.pack('<iiiifi',0xFFFE,0,0,0,0.0,0))" 2>/dev/null ||
        echo "pc: could not send the start-up record"
) &

wait "$RBP"
echo "pc: rbp-pi exited with status $?"
