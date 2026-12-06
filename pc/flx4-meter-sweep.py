#!/usr/bin/env python3
"""flx4-meter-sweep.py -- find the CC values that light each of the DDJ-FLX4's channel meter LEDs (PC or Pi).

Stop the player first (the controller bridge holds the MIDI port). The script raises the deck 1 meter (CC 0x02 on
MIDI channel 1) from 30 to 127, one step every 0.4 s. Press Enter each time one more LED lights; the values are
printed at the end.

    python3 pc/flx4-meter-sweep.py [/dev/snd/midiCxD0]
"""
import glob, os, sys, threading, time

def find_port():
    for path in sorted(glob.glob('/dev/snd/midiC*D0')):
        card = path.split('midiC')[1].split('D')[0]
        try: name = open('/proc/asound/card%s/id' % card).read()
        except OSError: continue
        if 'FLX4' in name.upper(): return path
    sys.exit('no DDJ-FLX4 found: pass its /dev/snd/midiCxD0')

port = sys.argv[1] if len(sys.argv) > 1 else find_port()
fd = os.open(port, os.O_WRONLY)
value = [0]; marks = []
def listen():
    for _ in sys.stdin: marks.append(value[0]); print('   LED %d at about %d' % (len(marks), value[0]), flush=True)
threading.Thread(target=listen, daemon=True).start()
print('Watch the DECK 1 level meter and press Enter each time one more LED lights.', flush=True)
for v in range(30, 128):
    value[0] = v; os.write(fd, bytes([0xB0, 0x02, v])); print('\r%3d ' % v, end='', flush=True); time.sleep(0.4)
time.sleep(1); os.write(fd, bytes([0xB0, 0x02, 0]))
print('\nLEDs lit at (press reaction included, ~1-2 values late):', marks)
