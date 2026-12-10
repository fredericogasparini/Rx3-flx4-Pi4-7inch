#!/usr/bin/env python3
"""DJ controller -> XDJ-RX3 firmware control bridge (DDJ-FLX4, DDJ-400, DDJ-GRV6, DDJ-FLX6).

Reads raw MIDI from the controller and translates it into the RX3 firmware's
queued key messages on the chroot control FIFO (see control-shim.c):
  struct command {int key,operation,channel,value; float analog; int extra;}
  operation: 0 press, 2 release, 4 rotary/analog, 5 switch/tempo.  channel: 0 global, 1 deck1, 2 deck2.

MIDI map is the DDJ-400 family layout (documented by Pioneer, cross-checked against Mixxx's mappings):
  note-on/off on ch0/ch1 = deck 1/2 buttons, ch6 = mixer/browse buttons, ch4/5 = Beat FX,
  ch7/ch9 = deck 1/2 pads (ch8/10 with SHIFT), CC on ch0/ch1 = deck knobs/faders, ch6 = master.
Usage: controller-bridge.py [/dev/snd/midiC?D0]   (auto-detects the first connected known controller)
       RX3_CONTROLLER=flx4|ddj400|grv6|flx6 forces the controller profile; a device of "-" reads MIDI from stdin and writes
       outgoing MIDI (LEDs, keep-alive) to $RX3_MIDI_OUT, for testing a mapping without the hardware.
"""
import os, struct, sys, time, threading

import rx3_env, controllers
ROOT = rx3_env.ROOT
FIFO = ROOT + '/dev/rx3-control'

# ---- RX3 firmware key ids (keycodes.txt) ----
K = dict(play=0x4101, cue=0x4102, shift=0x4103, vinyl=0x4104, temporange=0x4107, mastertempo=0x4108,
         tempo=0x4109, quantize=0x410b, loopin=0x410c, loopout=0x410d, reloop=0x410e, slip=0x4110,
         master=0x4111, sync=0x4112, hotcue=0x4113, autobeatloop=0x4114, beatjump=0x4116,
         searchfwd=0x411f, searchrev=0x4120, cuedelete=0x4124, cuememory=0x4125, rotary=0x420c, back=0x420d, trackfwd=0x4214, trackrev=0x4215,
         jog=0x4305, jogtouch=0x4306, load=0x4311, masterlv=0x4403, hpmix=0x4405, hplv=0x4406,
         fxonoff=0x448d, tap=0x4492, fxtime=0x448e, fxdepth=0x448f, beatprev=0x4490, beatnext=0x4491, fxselect=0x448b, fxch=0x448c,
         callnext=0x4322, callprev=0x4323,
         trim=0x5019, eqh=0x501a, eqm=0x501b, eql=0x501c, fader=0x501e, hpcue=0x5020, color=0x509d,
         cfxfilter=0x50a6, cfxknob=0x50a7, cross=0x6017, xfcurve=0x6018, browse=0x202, usb1=0x209, mastercue=0x4407)
PAD = [0x4117 + i for i in range(8)]
LEAVE_CUE_STANDBY = 0xFFFC   # control-shim.c: before a jog or loop move on a paused deck

fifo = os.open(FIFO, os.O_RDWR | os.O_NONBLOCK)
LOG = os.environ.get('RX3_BRIDGE_LOG', '') not in ('', '0')   # every MIDI message and key, for debugging

# ---- What the bridge chose, kept for its next start in the same player session ----
# The bridge is restarted when the controller is unplugged and plugged back in, while the player keeps playing. Without
# this it would start over: the crossfader back to THRU, both decks' pads back to HOT CUE, the colour and beat effects
# back to the first. The file is in the chroot's /tmp, which mount-rx3.sh mounts afresh for each player start (pc/run.sh
# removes it), so a new player still starts from the defaults.
import json
BRIDGE_STATE = ROOT + '/tmp/rx3-bridge-state'
def state_load():
    try:
        with open(BRIDGE_STATE) as f: st = json.load(f)
        st['pad_mode'] = {int(k): v for k, v in st['pad_mode'].items()}
        st['rx3_mode'] = {int(k): v for k, v in st['rx3_mode'].items()}
        return st
    except (OSError, ValueError, KeyError, AttributeError, TypeError): return None
restored = state_load()
state_lock = threading.Lock()               # the MIDI thread and the LED thread (xfader_set) both save
def remember():
    with state_lock:
        try: st = dict(pad_mode=pad_mode, rx3_mode=rx3_mode, cfx_index=cfx_index, beatfx_index=beatfx_index, xfader_on=xfader_on)
        except NameError: return            # still starting up: nothing chosen yet
        try:
            with open(BRIDGE_STATE + '.new', 'w') as f: json.dump(st, f)
            os.replace(BRIDGE_STATE + '.new', BRIDGE_STATE)
        except OSError: pass
def send(key, op, ch=0, value=0, analog=0.0, extra=0):
    if LOG: print('%s key=%04x op=%d ch=%d val=%d a=%.3f x=%d' % (time.strftime('%H:%M:%S'), key, op, ch, value, analog, extra), flush=True)
    try: os.write(fifo, struct.pack('<iiiifi', key, op, ch, value, analog, extra))
    except BlockingIOError: pass
def press(key, ch, down): send(key, 0 if down else 2, ch)
# The FLX4's SHIFT is passed on to the firmware (SHIFT + a deck key is often the RX3's own SHIFT function), so a
# SHIFT combo that stands for an unshifted RX3 key lets the firmware's SHIFT go for the moment it is sent.
shift_down = {1: False, 2: False}
def unshifted(fn):
    held = [d for d in (1, 2) if shift_down[d]]
    for d in held: send(K['shift'], 2, d)
    fn()
    for d in held: send(K['shift'], 0, d)
def analog(key, ch, v): send(key, 4, ch, 0, v)

# ---- is the firmware showing its deck (play) screen? ----
# The deck screen always has the same white labels in its two bottom panels ("TRACK", "TEMPO" for each deck),
# whether or not tracks are loaded or playing, and with the INFO panel open. Measured on firmware 1.19:
# the first two regions have 75/75 lit pixels on deck versus 204/0 in the library. Reading the
# firmware's own 1280x800 picture is self-correcting, unlike tracking screen changes we cannot all see.
FW_FB = ROOT + '/dev/fb0'
# The shim's 32-bit snapshot of the last finished frame (fb-frame.h: after the 1280x800x4 live area), which stays 32-bit
# when the firmware draws at 16 bpp. An older shim has no snapshot: read the live picture then.
FW_SNAP = 1280 * 800 * 4
# Pi-tested 5 Nov 2026: only these two label regions remain stable on the main deck.
# Actual white-pixel counts: deck 75/75; library 204/0. The old additional
# regions returned 0/0 on the deck and prevented BROWSE from opening by knob.
DECK_LABELS = (((36, 648, 80, 661), 75), ((676, 648, 720, 661), 75))
def deck_showing():
    try: fd = os.open(FW_FB, os.O_RDONLY)
    except OSError: return False
    try:
        base = FW_SNAP if os.fstat(fd).st_size >= 2 * FW_SNAP + 4096 else 0
        for (x0, y0, x1, y1), expect in DECK_LABELS:
            lit = 0
            for y in range(y0, y1):
                row = os.pread(fd, (x1 - x0) * 4, base + (y * 1280 + x0) * 4)   # BGRX
                lit += sum(1 for k in range(0, len(row) - 3, 4) if row[k] > 170 and row[k + 1] > 170 and row[k + 2] > 170)
            if abs(lit - expect) > expect // 4: return False
        return True
    finally: os.close(fd)

# SHIFT + LOAD (right) closes whatever screen is up and goes back to the decks. Tapping BROWSE on the browse screens
# closes them; from another screen (SOURCE, SEARCH...) the first tap opens the browse screen and the next closes it.
# So: tap BROWSE until the deck screen is back, at most three times, on a thread of its own (the screen takes a
# moment to change).
closing = [False]
def close_screen():
    if closing[0]: return
    closing[0] = True
    def run():
        try:
            for _ in range(3):
                if deck_showing(): return
                unshifted(lambda: (send(K['browse'], 0), send(K['browse'], 2)))   # not SHIFT + BROWSE
                time.sleep(0.6)
        finally: closing[0] = False
    threading.Thread(target=run, daemon=True).start()

# ---- MIDI note -> (key, channel-kind) for deck note channels (0x90/0x91) ----
DECK_NOTES = {0x0B: 'play', 0x0C: 'cue', 0x3F: 'shift', 0x10: 'loopin', 0x11: 'loopout', 0x4D: 'reloop',
              0x4C: 'loopin', 0x4E: 'loopout', 0x50: 'reloop',   # SHIFT + LOOP IN/OUT/RELOOP: during a loop, LOOP IN or
              # LOOP OUT puts the RX3 in loop in/out adjust (turn the jog, press again to finish), as on the RX3 itself
              0x58: 'sync', 0x5C: 'master', 0x60: 'temporange', 0x54: 'hpcue', 0x36: 'jogtouch', 0x68: 'quantize',
              0x40: 'searchfwd', 0x51: 'callprev', 0x53: 'callnext',   # 1/2X, 2X = CUE/LOOP CALL << >>
              0x3E: 'cuedelete', 0x3D: 'cuememory'}   # SHIFT + 1/2X, 2X = DELETE, MEMORY (SEARCH is on SHIFT + jog)
# SHIFT+PLAY (censor) is added per controller at start-up: 0x0E on the FLX4, 0x47 on the DDJ-400.
MIXER_NOTES = {0x46: ('load', 1), 0x47: ('load', 2), 0x41: ('rotary_press', 0), 0x42: ('back', 0)}
DECK_CC_14 = {0x00: 'tempo'}                       # MSB 0x00 + LSB 0x20 (14-bit)
DECK_CC = {0x04: 'trim', 0x07: 'eqh', 0x0B: 'eqm', 0x0F: 'eql', 0x13: 'fader'}
MASTER_CC = {0x1F: 'cross', 0x0C: 'hpmix', 0x0D: 'hplv', 0x08: 'masterlv'}
JOG_CC = {0x21: 'bend', 0x22: 'scratch', 0x23: 'bend'}
SEARCH_JOG_CC = (0x26, 0x29)                       # SHIFT + jog (side, top): SEARCH << / >>

msb = {}
rotary_forwarding = [False]    # browse knob: did the matching press go to the firmware's select key?
# The RX3 treats jog ticks as an ongoing rotation until it sees a zero-value jog report (the physical jog reports its
# stopping). These controllers only send ticks while turning, so report zero when the wheel has been idle for a moment.
jog_last = {1: 0.0, 2: 0.0}; jog_active = {1: False, 2: False}
# The RX3's jog also reports an absolute position: a wrapping 16-bit pulse counter, 6480 pulses per rotation
# (playengine::JogPulse: 1.8 s of audio per rotation, 12.25 samples per pulse), in the key message's last field. The
# firmware uses it for loop in/out adjust (turn the jog to move the loop point), positioning a paused deck and vinyl
# needle work; speed alone moves nothing there. These controllers send 720 ticks per rotation: 9 pulses per tick.
JOG_PULSES_PER_TICK = 6480 // 720
jog_pos = {1: 0, 2: 0}
def jog_stop(deck):
    if jog_active[deck]: jog_active[deck] = False; send(K['jog'], 4, deck, 0, 0.0, jog_pos[deck])
def jog_moved(deck): jog_last[deck] = time.time(); jog_active[deck] = True
# SHIFT + jog = the RX3's SEARCH << / >> buttons, held while the wheel turns: turning forward holds SEARCH >>, back
# SEARCH <<; a change of direction swaps them, and the button is let go once the wheel has rested for SEARCH_IDLE s.
SEARCH_IDLE = 0.15
search_dir = {1: 0, 2: 0}; search_last = {1: 0.0, 2: 0.0}
def search_set(deck, d):
    if search_dir[deck] == d: return
    if search_dir[deck]: press(K['searchfwd' if search_dir[deck] > 0 else 'searchrev'], deck, False)
    search_dir[deck] = d
    if d: press(K['searchfwd' if d > 0 else 'searchrev'], deck, True)
def search_tick(deck, delta):
    if delta: search_set(deck, 1 if delta > 0 else -1); search_last[deck] = time.time()
def jog_watchdog():
    while True:
        time.sleep(0.03); now = time.time()
        for d in (1, 2):
            if jog_active[d] and now - jog_last[d] > 0.08: jog_stop(d)
            if search_dir[d] and now - search_last[d] > SEARCH_IDLE: search_set(d, 0)
threading.Thread(target=jog_watchdog, daemon=True).start()
# Jog sensitivity. The ticks map by angle (a turn of the controller's jog = a turn of the RX3's), but a smaller wheel
# then moves the track further for the same distance under the hand. RX3_JOG_SCALE unset or empty ("auto") matches the
# distance at the rim instead: the controller's jog diameter (controllers.py jog_mm) over the RX3's, 153 mm (the
# DDJ-800's jog, which the XDJ-RX3 shares); FLX4 111.6 mm -> 0.73. A number sets the scale itself (1 = by angle).
RX3_JOG_MM = 153.0
jog_scale_env = os.environ.get('RX3_JOG_SCALE', '').strip()
# Fractions of a tick (and of a pulse) left over by a scale below 1, carried to the next tick so slow turns still move.
jog_frac = {1: 0.0, 2: 0.0}; jog_pulse_frac = {1: 0.0, 2: 0.0}
# The RMX (rmx/, librx3_rmx.so) arms with the AUX selector (key 0x4409) on PORTABLE and takes its level from the AUX
# knob (key 0x440a, operation 5, raw 0..1023 like the panel's). The FLX4 has neither: the bridge puts the selector on
# PORTABLE once it starts, and RX3_RMX_LEVEL_CC names the mixer knob (MIDI channel 7, its CC) that becomes the AUX
# knob: 0x05, the MIC LEVEL knob, by default. With RX3_RMX=0, or an empty RX3_RMX_LEVEL_CC, the bridge does neither.
RMX_ON = os.environ.get('RX3_RMX', '1') != '0'
RMX_LEVEL_CC = int(os.environ.get('RX3_RMX_LEVEL_CC', '0x05') or '-1', 0) if RMX_ON else -1
RMX_PORTABLE_RAW = int(os.environ.get('RX3_RMX_PORTABLE_RAW', '2'))
def rmx_level(v):
    raw = v * 1023 // 127
    send(0x440A, 5, 0, raw, raw / 1023.0)
def rmx_arm():
    send(0x4409, 5, 0, RMX_PORTABLE_RAW, float(RMX_PORTABLE_RAW))
    print('controller-bridge: RMX level on mixer CC 0x%02X, AUX selector on PORTABLE' % RMX_LEVEL_CC, flush=True)
# Dead zone for a jog that nobody is touching (the side ring, or the top while not touched): lifting or shaking the
# controller rocks the platters, which send single ticks of -1 / +1 in turn (seen in the log as b0/b1 21 3f / 41)
# and moved the decks. A rotation only starts once the ticks add up to RX3_JOG_DEADZONE in one direction, with no gap
# over JOG_DEADZONE_GAP s between them; then they are sent all at once, and every tick after that passes at once
# until the wheel rests for JOG_DEADZONE_GAP s (a slow nudge stays smooth: the jog's own 0.08 s idle stop does not
# close the dead zone again). A hand turning the wheel gets there within a few degrees (720 ticks per turn). Touched
# (scratch) ticks pass at once. 0 turns it off.
JOG_DEADZONE = max(0, int(os.environ.get('RX3_JOG_DEADZONE', '5')))
JOG_DEADZONE_GAP = 0.2
jog_held = {1: 0, 2: 0}; jog_held_t = {1: 0.0, 2: 0.0}; jog_open = {1: False, 2: False}

# Track the FLX4 physical LOOP IN button state.
physical_loop_in = {1: False, 2: False}

def note(status, n, vel):
    ch = status & 0x0F; down = (status & 0xF0) == 0x90 and vel > 0
    # SHIFT + HOT CUE: toggle RX3 HOT CUE / GATE CUE.
    # FLX4 sends 0x69 (normally Keyboard mode).
    if ch in (0, 1) and n == 0x69:
        if down:
            deck = ch + 1
            if pad_mode[deck] != 0x1B:
                # From another pad mode, return to HOT CUE first.
                select_pad_mode(deck, 0x1B)
            else:
                # Keep FLX4 pads on the HOT CUE MIDI layer.
                show_pad_mode(deck)
                # RX3 HOT CUE key toggles HOT CUE / GATE CUE.
                press(K['hotcue'], deck, True)
                press(K['hotcue'], deck, False)
        return

    if ctl_id in PAD_BANKS and ch in (0, 1) and n == 0x1B:
        if down:
            deck = ch + 1
            if pad_mode[deck] != 0x1B:
                select_pad_mode(deck, 0x1B)
            elif (pad_feedback.read()
                  and pad_feedback.lit(14, deck, steady=True)
                  and pad_feedback.rgb(14, deck) in ((255, 255, 255), (230, 255, 0))):
                press(K['hotcue'], deck, True)
                press(K['hotcue'], deck, False)
        return

    if ch in (0, 1) and n in PAD_BANKS.get(ctl_id, {}):
        if down:
            deck = ch + 1
            alternate = PAD_ALTERNATES[ctl_id].get(n)
            select_pad_mode(deck, alternate if alternate and pad_mode[deck] == n else n)
        return
    if ch in (0, 1) and n in PAD_MODES:
        if down: select_pad_mode(ch + 1, n)
        return
    if ch in (0, 1):
        deck = ch + 1
        if n == 0x4D and ctl_id in PAD_BANKS:
            press(K['reloop'], deck, down)
            return
        if n == 0x4D:  # RELOOP/EXIT on the other profiles: EXIT a loop, or start a 4-beat loop when none runs
            if not down:
                return
            if not firmware_leds.read():
                # Keep original behaviour if loop state is unavailable.
                press(K['reloop'], deck, True)
                time.sleep(0.08)
                press(K['reloop'], deck, False)
                return

            leds = firmware_leds.data
            def loop_on(led_id):
                offset = 16 + (led_id * 2 + deck - 1) * 8
                return leds[offset] and leds[offset + 1] in (2, 3)

            if loop_on(7) or loop_on(8):
                # Existing loop: EXIT.
                press(K['reloop'], deck, True)
                time.sleep(0.08)
                press(K['reloop'], deck, False)
            else:
                # No active loop: use BEAT LOOP pad 5.
                was_mode = pad_mode[deck]
                if was_mode != 0x6D:
                    select_pad_mode(deck, 0x6D)
                    time.sleep(0.12)
                press(PAD[4], deck, True)
                time.sleep(0.08)
                press(PAD[4], deck, False)
                if was_mode != 0x6D:
                    time.sleep(0.12)
                    select_pad_mode(deck, was_mode)
            return
        name = DECK_NOTES.get(n)
        if name == 'loopin' and ctl_id == 'flx4':
            if physical_loop_in[deck] != down:
                physical_loop_in[deck] = down
                press(K['loopin'], deck, down)
            return
        if name == 'jogtouch':
            if down and ctl_id == 'flx4':
                send(LEAVE_CUE_STANDBY, 0, deck)
            if not down: jog_stop(deck)     # the RX3 needs a zero jog report or Play stays blocked after a scratch
            press(K['jogtouch'], deck, down); return
        if name == 'hpcue': press(K['hpcue'], deck, down); return
        if name == 'shift': shift_down[deck] = down
        if name: press(K[name], deck, down); return
    if ch in (4, 5):                        # BEAT FX section
        global beatfx_index
        if n == 0x47: press(K['fxonoff'], 0, down); return
        if n == 0x4A: press(K['beatprev'], 0, down); return
        if n == 0x4B: press(K['beatnext'], 0, down); return
        # SHIFT + BEAT < / > arrive on both channels 4 and 5 at once: take channel 4 only.
        if n == 0x6B:                       # SHIFT + BEAT > = TAP (tap the BPM the effect follows), without the SHIFT
            if ch == 4: unshifted(lambda: press(K['tap'], 0, down))
            return
        if n == 0x66:                       # SHIFT + BEAT < = AUTO: SHIFT + TAP on the RX3's panel (SHIFT is already held)
            if ch == 4: press(K['tap'], 0, down)
            return
        # RX3 BEAT FX list (switch keys use operation 5 with the value): 0 DELAY 1 ECHO 2 PING PONG 3 SPIRAL 4 HELIX 5 REVERB
        # 6 FLANGER 7 PHASER 8 FILTER 9 TRANS 10 ROLL 11 SLIP ROLL 12 PITCH 13 VINYL BRAKE
        if n == 0x63 and down: beatfx_index = (beatfx_index + 1) % 14; remember(); send(K['fxselect'], 5, 0, beatfx_index, float(beatfx_index)); return
        if n == 0x64 and down: beatfx_index = (beatfx_index - 1) % 14; remember(); send(K['fxselect'], 5, 0, beatfx_index, float(beatfx_index)); return
        if n in (0x10, 0x11, 0x14) and down:   # CH SELECT slide -> RX3 values: 0 CH1, 1 CH2, 2 MIC, 3 CF.A, 4 CF.B, MASTER = FXCH_MASTER
            # On the DDJ-FLX4 the "1 & 2" position does not send a distinct note: it
            # fires both selector notes back-to-back -- (ch4, 0x10) then (ch5, 0x11).
            # Without this debounce the second press overwrites the first, leaving
            # Beat FX applied to one deck only. Only the FLX4 pattern is debounced;
            # DDJ-400 sends CH2 on (ch4, 0x11), which never matches (ch5, 0x11).
            if (ch, n) in ((4, 0x10), (5, 0x11)):
                now = time.time()
                fx_sel_last[(ch, n)] = now
                other = (5, 0x11) if (ch, n) == (4, 0x10) else (4, 0x10)
                if (now - fx_sel_last.get(other, 0)) < 0.04:
                    sel = FXCH_BOTH
                else:
                    sel = CTL['fxch'].get((ch, n), 'master'); sel = FXCH_MASTER if sel == 'master' else sel
            else:
                sel = CTL['fxch'].get((ch, n), 'master'); sel = FXCH_MASTER if sel == 'master' else sel
            send(K['fxch'], 5, 0, sel, float(sel)); return
        return
    elif ch == 6:
        global cfx_index
        if n == 0x63: press(K['mastercue'], 0, down); return                               # MASTER CUE
        if n == 0x00 and down: cfx_toggle(); return                                          # SMART CFX: effect on / off
        if n == 0x08 and down: cfx_index = (cfx_index + 1) % len(CFX); remember(); unshifted(select_cfx); return  # SHIFT + SMART CFX: next effect
        if n == 0x01 and down: xfader_set(not xfader_on); return                            # SMART FADER: crossfader THRU / curve
        if n == 0x7A and down: close_screen(); return                                        # SHIFT + LOAD (right): back to the decks
        m = MIXER_NOTES.get(n)
        if m:
            key, deck = m
            if key == 'rotary_press':
                # Browse knob push: the firmware uses it to select/open on every screen except the deck screen,
                # where it does nothing; there, open the library instead, like the BROWSE key.
                if down:
                    rotary_forwarding[0] = not deck_showing()
                    if rotary_forwarding[0]: press(K['rotary'], 0, True)
                    else: send(K['browse'], 0); send(K['browse'], 2)
                elif rotary_forwarding[0]: press(K['rotary'], 0, False)
            else: press(K[key], deck, down)
            return
        if down: print('controller-bridge: mixer note 0x%02X is not mapped' % n, flush=True)
    elif ch in (7, 9):                      # performance pads, deck 1 / deck 2
        deck = 1 if ch == 7 else 2
        if ctl_id in PAD_BANKS:
            held = bank_pads_held[deck]
            if not down and n in held:
                held.remove(n)
                press(PAD[n & 7], deck, False)
                return
            bank = PAD_BANKS[ctl_id].get(pad_mode[deck])
            if bank is not None:
                if (down and bank[0] <= n < bank[0] + 8 and n not in held
                        and pad_feedback.read() and pad_bank_active(pad_feedback, bank, deck)):
                    press(PAD[n & 7], deck, True)
                    held.add(n)
                return
        if n < 0x08 or 0x20 <= n < 0x28 or 0x40 <= n < 0x48 or 0x60 <= n < 0x68:
            press(PAD[n & 7], deck, down); return
    elif ch in (8, 10):                     # shift + pads
        deck = 1 if ch == 8 else 2
        if n < 0x08 or 0x40 <= n < 0x48: press(K['shift'], deck, True); press(PAD[n & 7], deck, down); press(K['shift'], deck, False); return

def cc(status, c, v):
    ch = status & 0x0F
    if ch in (0, 1):
        deck = ch + 1
        if c in DECK_CC_14: msb[(ch, c)] = v; return
        if c in (0x20,):                    # tempo LSB
            m = msb.get((ch, 0x00), 0); val = (m << 7 | v) / 16383.0
            # The engine's tempo slider is signed: -1 = full minus, 0 = centre, +1 = full plus (DjEngineIF::getTempoSlider
            # reads back exactly what is sent). Feeding it the raw 0..1 fader made the centre detent +half range and the
            # top 0 %. The FLX4 sends 0 at the top, which is the minus end, like the RX3's own fader.
            send(K['tempo'], 5, deck, 0, (val - 0.5) * 2.0); return   # op 5 only
        if c in DECK_CC: analog(K[DECK_CC[c]], deck, v / 127.0); return
        if c in (0x24, 0x27, 0x2B, 0x2F, 0x33): return   # LSB echoes of the knobs, ignore
        if c in SEARCH_JOG_CC: search_tick(deck, v - 64); return
        if c in JOG_CC:
            delta = v - 64                  # the controller sends 64 +/- ticks
            if JOG_DEADZONE and JOG_CC[c] == 'bend':
                now = time.time()
                if now - jog_held_t[deck] > JOG_DEADZONE_GAP: jog_held[deck] = 0; jog_open[deck] = False   # rested
                jog_held_t[deck] = now
                if not jog_open[deck]:
                    jog_held[deck] += delta
                    if abs(jog_held[deck]) < JOG_DEADZONE: return
                    delta = jog_held[deck]; jog_held[deck] = 0; jog_open[deck] = True
            p = jog_pulse_frac[deck] + delta * JOG_PULSES_PER_TICK * jog_scale; whole = int(p); jog_pulse_frac[deck] = p - whole
            jog_pos[deck] = (jog_pos[deck] + whole) & 0xFFFF
            t = jog_frac[deck] + delta * jog_scale; ticks = int(t); jog_frac[deck] = t - ticks
            if not ticks: return            # under one tick so far: it goes out with the next
            if ctl_id == 'flx4' and not jog_active[deck]:
                send(LEAVE_CUE_STANDBY, 0, deck)
            send(K['jog'], 4, deck, ticks, float(ticks), jog_pos[deck]); jog_moved(deck); return
    elif ch == 4:
        if c == 0x02: msb[(4, 2)] = v; return
        if c == 0x22: analog(K['fxdepth'], 0, (msb.get((4, 2), 0) << 7 | v) / 16383.0); return
    elif ch == 6:
        if c == 0x17: analog(K['color'], 1, v / 127.0); return
        if c == 0x18: analog(K['color'], 2, v / 127.0); return
        if c in (0x37, 0x38): return
        if c == 0x40: send(K['rotary'], 4, 0, v if v < 64 else v - 128, 0.0); return   # relative encoder: 1..63 cw, 127..65 ccw
        if c in MASTER_CC: analog(K[MASTER_CC[c]], 0, v / 127.0); return
        if c == RMX_LEVEL_CC: rmx_level(v); return

found = controllers.detect()
forced = os.environ.get('RX3_CONTROLLER')
if forced:
    ctl_id = forced
elif found:
    ctl_id = found[0][1]
    if len(found) > 1: print('controller-bridge: %d controllers connected, using the first plugged in (%s)' % (len(found), controllers.CONTROLLERS[ctl_id]['name']), flush=True)
else:
    print('controller-bridge: no known DJ controller connected (%s)' % ', '.join(c['name'] for c in controllers.CONTROLLERS.values()), file=sys.stderr); sys.exit(1)
CTL = controllers.CONTROLLERS[ctl_id]
if jog_scale_env and jog_scale_env != 'auto': jog_scale = float(jog_scale_env)
else: jog_scale = round(CTL['jog_mm'] / RX3_JOG_MM, 3) if CTL.get('jog_mm') else 1.0
print('controller-bridge: jog scale %.3f%s' % (jog_scale, '' if jog_scale_env and jog_scale_env != 'auto' else ' (auto: jog size)'), flush=True)
dev = sys.argv[1] if len(sys.argv) > 1 else (controllers.midi_device(found[0][0]) if found else None)
if not dev: print('controller-bridge: %s has no MIDI device' % CTL['name'], file=sys.stderr); sys.exit(1)
print('controller-bridge: %s on %s' % (CTL['name'], dev), flush=True)
if CTL['censor'] is not None:
    DECK_NOTES[CTL['censor']] = 'slip'          # SHIFT+PLAY (censor) drives the RX3's SLIP; the note differs per controller

try: midi_out = os.open(dev if dev != '-' and not CTL.get('trial') else os.environ.get('RX3_MIDI_OUT', '/dev/null'), os.O_WRONLY | (0 if dev != '-' else os.O_CREAT | os.O_APPEND), 0o644)   # keep-alive, init, LEDs
except OSError as e: print('controller-bridge: cannot open MIDI out:', e, file=sys.stderr, flush=True); sys.exit(3)
out_lock = threading.Lock()
def midi_write(b):
    with out_lock:
        try: os.write(midi_out, b)
        except OSError as e: print('controller-bridge: MIDI out failed:', e, file=sys.stderr, flush=True); os._exit(3)
if CTL['init']: midi_write(CTL['init'])
if CTL['keepalive']:
    def keepalive():
        while True: midi_write(CTL['keepalive']); time.sleep(CTL['keepalive_period'])
    threading.Thread(target=keepalive, daemon=True).start()

# ---- LED feedback: the controller's lights follow the firmware's own panel LEDs (FirmwareLeds below) ----
def led(status, note, on):
    if not CTL.get('trial'):
        midi_write(bytes([status, note, 0x7F if on else 0x00]))

PAD_MODES = [0x1B, 0x6D, 0x20, 0x22, 0x1E, 0x6B, 0x69, 0x6F]  # hot cue, beat loop, beat jump, sampler, pad fx1/2, keyboard, key shift
# The FLX4 pads send a different note range per pad mode, and only switch range when the host lights that mode's
# button, so every mode press relights the mode buttons. Three modes exist on the RX3 too; the rest have no RX3
# equivalent and their pads are ignored.
PAD_LAYER = {0x1B: 0x00, 0x6D: 0x60, 0x20: 0x20}             # FLX4 pad note base for the modes the RX3 has
RX3_PAD_MODE = {0x1B: ('hotcue', 14), 0x6D: ('autobeatloop', 15), 0x20: ('beatjump', 17)}   # RX3 key, firmware LED id
pad_mode = restored['pad_mode'] if restored else {1: 0x1B, 2: 0x1B}
rx3_mode = restored['rx3_mode'] if restored else {1: 0x1B, 2: 0x1B}       # last RX3 mode we set; only used while the firmware LED table is unavailable
def gate_cue_mode(deck):
    return (
        pad_mode[deck] == 0x1B
        and firmware_leds.data is not None
        and firmware_leds.lit(14, deck, steady=True)
        and firmware_leds.rgb(14, deck) == (230, 255, 0)
    )

def show_pad_mode(deck):
    # Use FLX4 shifted HOT CUE mode LED for Gate Cue.
    visible = 0x69 if gate_cue_mode(deck) else pad_mode[deck]
    for n in PAD_MODES:
        led_set(0x90 + deck - 1, n, n == visible)
# Selector note: (pad note base, firmware key, firmware LED, required RGB).
PAD_BANKS = {
    'ddj400': {
        0x6D: (0x60, 0x4115, 16, (0, 0, 255)),
        0x1E: (0x10, 0x4115, 16, (230, 255, 0)),
        0x20: (0x20, 0x4116, 17, None),
        0x6B: (0x50, 0x4116, 17, None),
        0x22: (0x30, 0x4114, 15, None),
        0x6F: (0x70, 0x4114, 15, None),
    },
    'flx4': {
        0x1E: (0x10, 0x4115, 16, (0, 0, 255)),
        0x6B: (0x50, 0x4115, 16, (230, 255, 0)),
        0x20: (0x20, 0x4116, 17, None),
        0x6D: (0x60, 0x4116, 17, None),
        0x22: (0x30, 0x4114, 15, None),
        0x6F: (0x70, 0x4114, 15, None),
    },
}
PAD_ALTERNATES = {
    'ddj400': {0x6D: 0x1E, 0x20: 0x6B, 0x22: 0x6F},
    'flx4': {0x1E: 0x6B, 0x20: 0x6D, 0x22: 0x6F},
}
bank_pads_held = {1: set(), 2: set()}


def pad_bank_active(feedback, bank, deck):
    _, _, mode_led, color = bank
    return feedback.lit(mode_led, deck, steady=True) and (
        color is None or feedback.rgb(mode_led, deck) == color
    )


def select_pad_mode(deck, n):
    pad_mode[deck] = n; show_pad_mode(deck); remember()
    for k in [k for k in led_sent if k[0] == 0x97 + 2 * (deck - 1)]: del led_sent[k]   # the new layer's pads: resend
    banks = PAD_BANKS.get(ctl_id, {})
    if n in banks:
        bank = banks[n]
        if bank[2] == 16:
            if bank_pads_held[deck] or not pad_feedback.read():
                return
            if pad_bank_active(pad_feedback, bank, deck):
                return
            if bank[3] == (230, 255, 0):
                slip_selector = 0x6D if ctl_id == 'ddj400' else 0x1E
                if not pad_bank_active(pad_feedback, banks[slip_selector], deck):
                    return
        press(bank[1], deck, True)
        press(bank[1], deck, False)
        return
    if n not in RX3_PAD_MODE: return
    key, led_id = RX3_PAD_MODE[n]
    # Press the RX3's own mode key only on positive evidence that it is in another mode (its mode lights are blank for
    # a moment at start-up), or in GATE CUE when HOT CUE is wanted: its HOT CUE key toggles HOT CUE <-> GATE CUE, and
    # the HOT CUE light is white in HOT CUE and yellow-green in GATE CUE.
    if firmware_leds.read():
        if firmware_leds.lit(led_id, deck, steady=True):
            if led_id != 14 or firmware_leds.rgb(14, deck) == (255, 255, 255): return
        elif not any(firmware_leds.lit(other, deck, steady=True) for other in ((14, 15, 16, 17) if ctl_id in PAD_BANKS else (14, 15, 17)) if other != led_id): return
    elif rx3_mode[deck] == n: return
    rx3_mode[deck] = n; remember()
    press(K[key], deck, True); press(K[key], deck, False)

# ---- Button lights from the firmware (control-shim.c publishes its panel LED table to /tmp/rx3-leds) ----
# Per LED id and deck: present, state (1 lit, 2 blinking), brightness (0 full, 1 dim), r, g, b, blink period in ms.
# The FLX4's buttons and pads are single-colour on/off; "dim" means off (the FLX4 keeps its own low backlight).
class FirmwareLeds:
    PATH = ROOT + '/tmp/rx3-leds'
    def __init__(self): self.data = None; self.seq = None; self.blink_start = {}
    def read(self):
        try:
            with open(self.PATH, 'rb') as f: d = f.read(16 + 64 * 16 + 16)
        except OSError: self.data = None; return False
        if len(d) < 16 + 64 * 16 or d[:4] != b'RXL1': self.data = None; return False
        self.data = d; return True
    def level_db(self, deck):
        # Mixer channel level in dB (DjEngineIF::getInputChLevelMono), published after the LED table.
        o = 16 + 64 * 16 + 4 * (deck - 1)
        return struct.unpack_from('<i', self.data, o)[0] if len(self.data) >= o + 4 else None
    def loads(self, deck):
        # Loads finished on this deck so far (control-shim.c put_loads), after the two levels; None from an older shim.
        o = 16 + 64 * 16 + 8 + 4 * (deck - 1)
        return struct.unpack_from('<I', self.data, o)[0] if len(self.data) >= o + 4 else None
    def rgb(self, led_id, deck):
        o = 16 + (led_id * 2 + deck - 1) * 8; return tuple(self.data[o + 3:o + 6])
    def active(self, led_id, deck, now=None):
        # Loop and Beat FX lights: the RX3 keeps these lit as "available" (state 1) and uses state 2 (blinking) and
        # 3 (on) for an active loop, loop adjust or a running effect. The FLX4 lights them only when active.
        o = 16 + (led_id * 2 + deck - 1) * 8; e = self.data[o:o + 8]
        if not e[0]: self.blink_start.pop((led_id, deck), None); return False
        if e[1] == 2: return self.blink_on(led_id, deck, e[6] | e[7] << 8 or 500, now)
        self.blink_start.pop((led_id, deck), None)
        return e[1] == 3
    def blink_on(self, led_id, deck, period, now=None):
        # A blink starts lit at the moment the firmware starts it (or changes its period), not on the wall clock's
        # phase, so a light reacts at once and lights that start together stay together.
        now = now or time.time(); key = (led_id, deck); start = self.blink_start.get(key)
        if start is None or start[1] != period: start = self.blink_start[key] = (now, period)
        return ((now - start[0]) * 1000) % period < period / 2
    def entry(self, led_id, deck):
        o = 16 + (led_id * 2 + deck - 1) * 8; return self.data[o:o + 8]
    def shared_lights(self, now=None):
        # LOOP IN / OUT and the DECK_LEDS of both decks and BEAT FX ON/OFF, as ({deck: (in, out)}, fx,
        # {deck: {led_id: on}}). The FLX4 does not blink these itself (held lit, PLAY and CUE stay steady), so the host
        # blinks them. The RX3's own periods (PLAY/CUE paused 500 ms, LOOP IN 300 ms with OUT steady) are faster than
        # rekordbox's, so every blinking deck light and every playing loop (IN and OUT) of both decks shares one blink of
        # SHARED_BLINK_MS, started by whichever begins first and joined by the others. Adjusting either end of a loop
        # (LOOP IN or LOOP OUT pressed again while looping: that one blinks at the firmware's 150 ms, the other is off)
        # blinks it alone every LOOP_ADJUST_BLINK_MS. CUE (paused) is the exception: it blinks every CUE_BLINK_MS, close
        # to the FLX4's own BEAT FX blink, both decks in step.
        now = now or time.time()
        looping = {d: self.entry(7, d)[0] and self.entry(7, d)[1] == 2 and self.entry(8, d)[0] and self.entry(8, d)[1] == 3
                   for d in (1, 2)}
        fx = self.entry(BEAT_FX_LED, 1); fx_blinks = bool(fx[0]) and fx[1] == 2
        deck_blinks = {(i, d) for d in (1, 2) for i in DECK_LEDS
                       if self.entry(i, d)[0] and self.entry(i, d)[1] == 2 and self.entry(i, d)[2] == 0}
        cue_blinks = {k for k in deck_blinks if k[0] == CUE_LED}; deck_blinks -= cue_blinks
        if cue_blinks: cue_on = self.blink_on('cue', 0, CUE_BLINK_MS, now)
        else: self.blink_start.pop(('cue', 0), None); cue_on = False
        if any(looping.values()) or deck_blinks: on = self.blink_on('shared', 0, SHARED_BLINK_MS, now)
        else: self.blink_start.pop(('shared', 0), None); on = False
        loops = {}
        for d in (1, 2):
            if looping[d]: loops[d] = (on, on); continue
            loops[d] = tuple(self.blink_on(i, d, LOOP_ADJUST_BLINK_MS, now) if self.entry(i, d)[0] and self.entry(i, d)[1] == 2
                             else self.active(i, d, now) for i in (7, 8))
        # The FLX4 blinks its BEAT FX ON/OFF light by itself while the host holds it lit; blinking it from here as well
        # gave a double blink and a pause. So it is just held lit while an effect runs.
        decks = {d: {i: on if (i, d) in deck_blinks else cue_on if (i, d) in cue_blinks else self.lit(i, d, steady=True)
                     for i in DECK_LEDS} for d in (1, 2)}
        return loops, fx_blinks or (bool(fx[0]) and fx[1] == 3), decks
    def lit(self, led_id, deck, steady=False, now=None):
        o = 16 + (led_id * 2 + deck - 1) * 8; e = self.data[o:o + 8]
        if not e[0] or e[2] != 0: return False
        if e[1] == 2 and not steady:
            period = e[6] | e[7] << 8 or 500
            return ((now or time.time()) * 1000) % period < period / 2
        return e[1] in (1, 2)
firmware_leds = FirmwareLeds()
pad_feedback = FirmwareLeds()
DECK_LEDS = {1: 0x0B, 2: 0x0C, 4: 0x58, 9: 0x4D, 50: 0x54}   # play, cue, beat sync, reloop/exit (a loop is stored), headphone cue
LOOP_LEDS = (0x10, 0x11)                                       # loop in, loop out: only while a loop runs / is adjusted
CUE_LED = 2
CUE_BLINK_MS = int(os.environ.get('RX3_CUE_BLINK_MS', '500'))  # CUE (track paused), both decks in step
SHARED_BLINK_MS = int(os.environ.get('RX3_SHARED_BLINK_MS', '1000'))  # blinking deck lights and playing loops, both decks, in step
LOOP_ADJUST_BLINK_MS = int(os.environ.get('RX3_LOOP_ADJUST_BLINK_MS', '500'))  # LOOP IN or OUT alone while adjusting that end
BEAT_FX_LED = 48                                               # BEAT FX ON/OFF: blinks while an effect is on (0x94/0x95 0x47)
MASTER_CUE_LED = 51                                                    # mixer channel (0x96) note 0x63
# VU meters. The firmware's channel level is in the RX3 meter's dB (LevelMeter::THRESHOLDS_: 0 dB = -21 dBFS peak,
# +21 = full scale). The FLX4's 5 meter LEDs light from CC 0x02 values of about 37, 64, 86, 100 and 118 (measured with
# pc/flx4-meter-sweep.py). rekordbox drives them hotter than the RX3's own 11-segment scale would (the RX3 shows a
# loud track at trim centre around +8 dB, 8 of 11 segments; rekordbox lights all 5 FLX4 LEDs on it), so each LED gets
# its own dB threshold and the value sent is the middle of that LED's band.
FLX4_METER = ((10, 127), (6, 110), (0, 93), (-9, 75), (-18, 50))   # (from dB, CC value), top LED first
def meter_value(db):
    if db is None: return 0
    for threshold, value in FLX4_METER:
        if db >= threshold: return value
    return 0
# The firmware's level is the peak since its own meter last read it (ui::Mixer::checkLedStat clears it after every
# read), so a read between two of those finds anything from the real peak down to silence. Hold the peak instead:
# rise at once, fall METER_FALL_DB_S dB per second, like a hardware meter.
METER_FALL_DB_S = float(os.environ.get('RX3_METER_FALL_DB_S', '30'))
meter_held = {1: (-99.0, 0.0), 2: (-99.0, 0.0)}
def meter_db(deck, now):
    db = firmware_leds.level_db(deck)
    db = -99.0 if db is None or db < -99 else float(db)
    held, at = meter_held[deck]
    held -= (now - at) * METER_FALL_DB_S
    if db > held: held = db
    meter_held[deck] = (held, now)
    return int(held) if held > -99 else None
led_sent = {}
def led_set(status, note, on):
    if led_sent.get((status, note)) != on: led_sent[(status, note)] = on; led(status, note, on)
previous_pad_layer = {1: None, 2: None}
# The controller's own "track loaded" animation (a wave along the pad mode buttons and pads, as rekordbox plays it):
# note 0x9F / deck - 1, 0x7F; 0x00 first so that loading another track plays it again (Mixxx's FLX4 and DDJ-400 scripts).
loads_seen = {1: None, 2: None}
def track_loaded_wave(d):
    n = firmware_leds.loads(d)
    if n is None: return
    if loads_seen[d] is not None and n != loads_seen[d]:
        midi_write(bytes([0x9F, d - 1, 0x00, 0x9F, d - 1, 0x7F]))
    loads_seen[d] = n
def led_loop():
    time.sleep(1.0)
    for d in (1, 2): show_pad_mode(d)
    # Start both decks in HOT CUE, matching the FLX4's pad layer, once the firmware's LEDs say what the RX3 is in.
    for i in range(150):
        if firmware_leds.read() and any(firmware_leds.lit(m, 1, steady=True) for m in (14, 15, 17)): break
        time.sleep(0.1)
    if firmware_leds.data:
        print('controller-bridge: button lights follow the firmware (%s)' % firmware_leds.PATH, flush=True)
        if not restored:
            for d in (1, 2): select_pad_mode(d, 0x1B)
    else: print('controller-bridge: no firmware LED table (old player shim?): only the pad mode buttons are lit', flush=True)
    if restored:                            # the controller came back mid-set: the firmware kept all of this
        print('controller-bridge: carrying on from the last bridge (pads %s, %s, crossfader %s)' % (
            ' / '.join('%02x' % pad_mode[d] for d in (1, 2)), CFX_NAMES[cfx_index], 'on' if xfader_on else 'THRU'), flush=True)
    else:
        xfader_set(False)                   # THRU, as the firmware starts, so the light matches
    if RMX_LEVEL_CC >= 0: rmx_arm()
    while True:
        time.sleep(0.03)
        if not firmware_leds.read(): continue
        now = time.time()
        led_set(0x96, 0x63, firmware_leds.lit(MASTER_CUE_LED, 1, now=now))
        led_set(0x96, 0x00, cfx_active())              # SMART CFX: held lit while a colour FX is on
        led_set(0x96, 0x01, xfader_on)                 # SMART FADER: lit while the crossfader is on a curve
        cfx_publish()
        loops, fx, decks = firmware_leds.shared_lights(now=now); led_set(0x94, 0x47, fx); led_set(0x95, 0x47, fx)
        for d in (1, 2):
            show_pad_mode(d)
            track_loaded_wave(d)
            vu = meter_value(meter_db(d, now))
            if led_sent.get(('vu', d)) != vu: led_sent[('vu', d)] = vu; midi_write(bytes([0xB0 + d - 1, 0x02, vu]))
            for led_id, n in DECK_LEDS.items(): led_set(0x90 + d - 1, n, decks[d][led_id])
            for n, on in zip(LOOP_LEDS, loops[d]): led_set(0x90 + d - 1, n, on)
            base = 0x40 if gate_cue_mode(d) else PAD_LAYER.get(pad_mode[d])
            uses_pad_banks = ctl_id in PAD_BANKS
            bank = PAD_BANKS[ctl_id].get(pad_mode[d]) if uses_pad_banks else None
            if bank is not None:
                base = bank[0]
            if base is None and not uses_pad_banks: continue
            if previous_pad_layer[d] != base:
                status = 0x97 + 2 * (d - 1)
                old_base = previous_pad_layer[d]
                if uses_pad_banks and old_base is not None:
                    for i in range(8):
                        led_set(status, old_base + i, False)
                for k in list(led_sent):
                    if k[0] == status:
                        del led_sent[k]
                previous_pad_layer[d] = base
            if base is None: continue
            pads_active = bank is None or pad_bank_active(firmware_leds, bank, d)
            for i in range(8):
                led_set(0x97 + 2 * (d - 1), base + i, pads_active and firmware_leds.lit(18 + i, d, now=now))
if not CTL.get('trial'):
    threading.Thread(target=led_loop, daemon=True).start()

# ---- Sound Color FX: the RX3 needs an effect selected before the per-channel COLOR knobs do anything ----
# Keys: 0x50a6 filter, 0x50a1 space, 0x50a2 dub echo, 0x50a3 sweep, 0x50a4 noise, 0x50a5 crush; pressing the active
# effect's key again switches it off. FILTER is switched on at start-up; SMART CFX switches the chosen effect off / on
# (cfx_toggle) and SHIFT + SMART CFX picks the next one.
CFX = [0x50a6, 0x50a1, 0x50a2, 0x50a3, 0x50a4, 0x50a5]
CFX_NAMES = ['FILTER', 'SPACE', 'DUB', 'SWEEP', 'NOISE', 'CRUSH']
# The presenter shows the chosen effect and whether it is on in the deck boxes (fb-present.c), from this file.
CFX_STATE = ROOT + '/tmp/rx3-cfx'
cfx_shown = [None]
def cfx_publish():
    st = '%s %d\n' % (CFX_NAMES[cfx_index], 1 if cfx_active() else 0)
    if st == cfx_shown[0]: return
    try:
        with open(CFX_STATE + '.new', 'w') as f: f.write(st)
        os.replace(CFX_STATE + '.new', CFX_STATE); cfx_shown[0] = st
    except OSError: pass
cfx_index = restored['cfx_index'] if restored else 0
def select_cfx():
    for ch in (1, 2):                       # effect type is per mixer channel; the key must carry the channel
        press(CFX[cfx_index], ch, True); time.sleep(0.05); press(CFX[cfx_index], ch, False)
if not restored: threading.Timer(2.0, select_cfx).start()   # a restarted bridge leaves the effect as it is
# The firmware's own CFX button lights (ids 41 Filter, 42 Sweep, 43 Dub Echo, 44 Noise, 45 Crush, 46 Space): 1 for the
# effects that can be picked, 2 (blinking) for the one that is on. None blinking = colour FX off.
def cfx_active():
    if not firmware_leds.data: return False
    for led_id in range(41, 47):
        e = firmware_leds.entry(led_id, 1)
        if e and e[0] and e[1] == 2: return True
    return False
# CROSS FADER CURVE: the RX3's panel switch is key 0x6018 with operation 5 and the switch position as its value
# (ui::XFaderInnards::onEv_FaderCurveSwitched): 0 THRU leaves both channels off the crossfader; 1, 2 and 3 pick a curve
# and assign CH1 to A and CH2 to B. The crossfader starts on THRU; SMART FADER switches between THRU and
# RX3_XFADER_CURVE (default 2), and its light is on while the crossfader works.
XFADER_CURVE = int(os.environ.get('RX3_XFADER_CURVE', '2'))
xfader_on = restored['xfader_on'] if restored else False
def xfader_set(on):
    global xfader_on
    xfader_on = on; value = XFADER_CURVE if on else 0; remember()
    send(K['xfcurve'], 5, 0, value, float(value))
    print('controller-bridge: crossfader %s' % ('curve %d' % value if on else 'THRU'), flush=True)
def cfx_toggle():
    # The active effect's key again switches it off; the chosen one's key switches it back on. Only the bridge picks
    # the effect, so cfx_index is the one on.
    select_cfx()
beatfx_index = restored['beatfx_index'] if restored else 0
FXCH_MASTER = int(os.environ.get('RX3_FXCH_MASTER', '5'))
FXCH_BOTH   = int(os.environ.get('RX3_FXCH_BOTH', str(FXCH_MASTER)))
fx_sel_last = {}

# The two trial controllers use these common Pioneer addresses for decks 1/2.
# Keep an allowlist so controls for other decks or vendor-specific modes do not
# fall through to FLX4 shortcuts that happen to share the same MIDI address.
TRIAL_DECK_NOTES = {0x0B, 0x0C, 0x3F, 0x10, 0x11, 0x58, 0x5C,
                    0x60, 0x54, 0x1B, 0x20, 0x6D}
TRIAL_MIXER_CC = {0x17, 0x18, 0x40, *MASTER_CC}

def trial_message(status, address, value):
    kind, channel = status & 0xF0, status & 0x0F
    if kind == 0xB0:
        if (channel in (0, 1) and address in (0x00, 0x20, *DECK_CC)
                or channel == 6 and address in TRIAL_MIXER_CC
                or ctl_id == 'grv6' and channel == 4 and address in (0x02, 0x22)):
            cc(status, address, value)
        return
    if kind not in (0x80, 0x90):
        return

    down = kind == 0x90 and value > 0
    if channel in (0, 1):
        deck = channel + 1
        if address in TRIAL_DECK_NOTES:
            note(status, address, value)
        elif address == 0x4D:
            # Dedicated reloop/exit; bypass the FLX4's four-beat shortcut.
            press(K['reloop'], deck, down)
        elif ctl_id == 'grv6' and address in (0x1A, 0x35, 0x40):
            press(K[{0x1A: 'mastertempo', 0x35: 'quantize', 0x40: 'slip'}[address]], deck, down)
    elif channel == 6:
        if address in (0x41, 0x46, 0x47):
            note(status, address, value)
        elif address == 0x65:
            press(K['back'], 0, down)
        elif address == 0x7A:
            press(K['browse'], 0, down)
    elif channel in (7, 9):
        layer = address & ~7
        if layer in (0x00, 0x20, 0x60):
            deck = 1 if channel == 7 else 2
            if down:
                select_pad_mode(deck, {0x00: 0x1B, 0x20: 0x20, 0x60: 0x6D}[layer])
            press(PAD[address & 7], deck, down)
    elif ctl_id == 'grv6' and channel == 4:
        if 0x20 <= address <= 0x2D and down:
            index = address - 0x20
            send(K['fxselect'], 5, 0, index, float(index))
        elif address in (0x47, 0x4A, 0x4B, 0x10, 0x11, 0x14):
            note(status, address, value)

buf = b''
with open(dev if dev != '-' else 0, 'rb', buffering=0) as f:
    while True:
        try: data = f.read(64)
        except OSError as e: print('controller-bridge: MIDI in failed:', e, file=sys.stderr, flush=True); sys.exit(3)
        if not data: time.sleep(.01); continue
        buf += data
        while buf:
            s = buf[0]
            if s < 0x80: buf = buf[1:]; continue          # skip stray data bytes
            if s >= 0xF0: buf = buf[1:]; continue          # ignore system messages
            if len(buf) < 3: break
            d1, d2 = buf[1], buf[2]; buf = buf[3:]
            kind = s & 0xF0
            if LOG: print('%s midi %02x %02x %02x' % (time.strftime('%H:%M:%S'), s, d1, d2), flush=True)
            if CTL.get('trial'): trial_message(s, d1, d2)
            elif kind in (0x80, 0x90): note(s, d1, d2)
            elif kind == 0xB0: cc(s, d1, d2)
