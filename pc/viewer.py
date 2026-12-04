#!/usr/bin/env python3
"""Show the fake 7" panel in a window (~/rx3-mikayla/pc/run.sh, a copy of
rbpi4b-flx4's tools/pc-window/viewer.py adapted for mikayla-fox's helpers).

    python3 viewer.py FB_FILE WIDTH HEIGHT [WATCH_PID [TOUCH_FIFO]]

FB_FILE is what tools/qemu-fakefb.c hands DirectFB as its screen: 32 bpp,
red at bit 16, green at 8, blue at 0 -- byte order B, G, R, X -- which is
exactly cairo's FORMAT_RGB24, so a frame is drawn without converting a pixel.
The window can be resized; the picture keeps its proportions. Closing it ends
run.sh, which stops the player. WATCH_PID (the docker client) only changes the
title when the player stops.

TOUCH_FIFO (here: native x86-64 input_event, 24 bytes, for rx3-touch-bridge) turns the mouse into the panel's touch: a left click is a touch, a
drag with the button held moves it, release lifts it. Each is written as ARM
struct input_event records (16 bytes: u32 sec, u32 usec, u16 type, u16 code,
s32 value), in panel pixels, to the FIFO the player's pointsrc reads as
/dev/input/event0 (qemu-fakefb.c answers its evdev ioctls).
"""
import os
import signal
import struct
import sys
import time
import warnings

import cairo
import gi

gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
from gi.repository import Gdk, GLib, Gtk  # noqa: E402

FPS = 15
EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
ABS_X, ABS_Y, BTN_TOUCH, SYN_REPORT = 0, 1, 0x14A, 0
ABS_MT_SLOT, ABS_MT_POSITION_X, ABS_MT_POSITION_Y, ABS_MT_TRACKING_ID = 0x2F, 0x35, 0x36, 0x39


def touch_events(mode, phase, x, y, w, h, tracking_id=1):
    """Events for one finger at panel pixel x,y. mode is PCFAKE_TOUCH (st, mt, mt-swap);
    phase is "down", "move" or "up". Must match what pcfake.c announces."""
    if mode == "st":
        ev = [(EV_ABS, ABS_X, x), (EV_ABS, ABS_Y, y)]
        if phase != "move":
            ev.append((EV_KEY, BTN_TOUCH, 1 if phase == "down" else 0))
        return ev
    tx, ty = x * 4096 // w, y * 4096 // h          # hid-multitouch device units, 0..4095
    if mode == "mt-swap":
        tx, ty = ty, tx                            # the panel's touch X runs along the picture's height
    ev = [(EV_ABS, ABS_MT_SLOT, 0)]
    if phase == "down":
        ev.append((EV_ABS, ABS_MT_TRACKING_ID, tracking_id))
    if phase == "up":
        return ev + [(EV_ABS, ABS_MT_TRACKING_ID, -1), (EV_KEY, BTN_TOUCH, 0)]
    ev += [(EV_ABS, ABS_MT_POSITION_X, tx), (EV_ABS, ABS_MT_POSITION_Y, ty), (EV_ABS, ABS_X, tx), (EV_ABS, ABS_Y, ty)]
    if phase == "down":
        ev.append((EV_KEY, BTN_TOUCH, 1))
    return ev


class Touch:
    """Writes touches to the FIFO; silently does nothing if it cannot."""

    def __init__(self, path):
        self.fd = -1
        if path:
            try:  # O_RDWR: never blocks on a FIFO, and keeps it open for the reader
                self.fd = os.open(path, os.O_RDWR | os.O_NONBLOCK)
            except OSError as e:
                print(f"viewer: no touch ({e})", file=sys.stderr)

    def send(self, *events):
        if self.fd < 0:
            return
        now = time.time()
        sec, usec = int(now), int((now % 1) * 1e6)
        data = b"".join(struct.pack("<qqHHi", sec, usec, t, c, v) for t, c, v in events)
        data += struct.pack("<qqHHi", sec, usec, EV_SYN, SYN_REPORT, 0)
        try:
            os.write(self.fd, data)
        except BlockingIOError:
            pass  # the player is not reading yet: drop it, like a missed tap


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    path, w, h = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    watch = int(sys.argv[4]) if len(sys.argv) > 4 else 0
    touch = Touch(sys.argv[5] if len(sys.argv) > 5 else None)
    mode = os.environ.get("PCFAKE_TOUCH") or "st"
    if mode not in ("st", "mt", "mt-swap"):
        sys.exit(f"viewer: PCFAKE_TOUCH={mode}: use st, mt or mt-swap")
    taps = {"id": 0}
    stride = cairo.ImageSurface.format_stride_for_width(cairo.FORMAT_RGB24, w)
    if stride != w * 4:
        sys.exit(f"viewer: unexpected cairo stride {stride} for width {w}")
    size = stride * h
    buf = bytearray(size)
    surface = cairo.ImageSurface.create_for_data(buf, cairo.FORMAT_RGB24, w, h, stride)

    win = Gtk.Window(title="mikayla-fox no PC — carregando…")
    win.set_default_size(w, h)
    area = Gtk.DrawingArea()
    area.add_events(Gdk.EventMask.BUTTON_PRESS_MASK | Gdk.EventMask.BUTTON_RELEASE_MASK
                    | Gdk.EventMask.BUTTON1_MOTION_MASK)
    win.add(area)
    state = {"seen": False, "dead": False}

    def fit():
        aw, ah = area.get_allocated_width(), area.get_allocated_height()
        s = min(aw / w, ah / h)
        return s, (aw - w * s) / 2, (ah - h * s) / 2

    def panel_xy(ev):
        s, dx, dy = fit()
        x = min(max(int((ev.x - dx) / s), 0), w - 1)
        y = min(max(int((ev.y - dy) / s), 0), h - 1)
        return x, y

    def on_press(_widget, ev):
        if ev.button == 1 and ev.type == Gdk.EventType.BUTTON_PRESS:
            x, y = panel_xy(ev)
            taps["id"] += 1
            touch.send(*touch_events(mode, "down", x, y, w, h, taps["id"]))
        return True

    def on_motion(_widget, ev):
        x, y = panel_xy(ev)
        touch.send(*touch_events(mode, "move", x, y, w, h))
        return True

    def on_release(_widget, ev):
        if ev.button == 1:
            x, y = panel_xy(ev)
            touch.send(*touch_events(mode, "up", x, y, w, h))
        return True

    def draw(_widget, cr):
        cr.set_source_rgb(0, 0, 0)
        cr.paint()
        s, dx, dy = fit()
        cr.translate(dx, dy)
        cr.scale(s, s)
        cr.set_source_surface(surface, 0, 0)
        cr.get_source().set_filter(cairo.FILTER_GOOD)
        cr.paint()
        return False

    def tick():
        # The page on show: qemu-fakefb.c writes each pan's yoffset to FILE.pan.
        try:
            with open(path + ".pan", "rb") as f:
                yoff = int.from_bytes(f.read(4) or b"\0", "little")
        except OSError:
            yoff = 0
        try:
            with open(path, "rb") as f:
                f.seek(yoff * stride)
                n = f.readinto(memoryview(buf))
        except OSError:
            n = 0
        if n == size:
            surface.mark_dirty()
            if not state["seen"] and any(buf[i] for i in range(0, size, 4097)):
                state["seen"] = True
                win.set_title("mikayla-fox no PC")
            area.queue_draw()
        if watch and not state["dead"]:
            try:
                os.kill(watch, 0)
            except ProcessLookupError:
                state["dead"] = True
                win.set_title("mikayla-fox no PC — o player parou (feche a janela)")
        return True

    area.connect("draw", draw)
    area.connect("button-press-event", on_press)
    area.connect("motion-notify-event", on_motion)
    area.connect("button-release-event", on_release)
    win.connect("destroy", Gtk.main_quit)
    GLib.timeout_add(1000 // FPS, tick)
    # PyGObject warns that this is deprecated even when the replacement it
    # names (GLibUnix) is used, so the warning is just silenced.
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        for sig in (signal.SIGINT, signal.SIGTERM):  # Ctrl+C in the terminal
            GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, sig, Gtk.main_quit)
    win.show_all()
    Gtk.main()


if __name__ == "__main__":
    main()
