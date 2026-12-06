#!/usr/bin/env python3
"""audio-out.py -- play the emulated player's sound on the DDJ-FLX4 plugged into the PC (PC only).

    python3 pc/audio-out.py MASTER_FIFO CUE_FIFO [ALSA_DEVICE]

pcaudio.c copies every block the firmware writes to master and to the headphones into two FIFOs, as S24_LE stereo at
44.1 kHz. This joins them into one 4-channel stream, master on outputs 1/2 and headphones on 3/4 (the same split as
handoff/asound.conf on the Pi), and hands it to aplay on the FLX4 (default plughw:CARD=DDJFLX4,DEV=0).

The master FIFO sets the pace: the cue side is read without waiting and padded with silence when it is behind, so
the headphones never stall the master; they play 3 to 9 ms behind it, so a late cue block does not leave a gap.
Latency is kept low: a 20 ms aplay buffer (PC_AUDIO_MS); a backlog of more than three buffers (clock drift) is
dropped. Once a minute, if anything was dropped or the headphones had a gap, a line in run/audio.log says so.
Under qemu the player may not keep up in real time, so expect underruns ("underrun!!!" in run/audio.log) and clicks; it is for checking the mix, not for playing a set.
"""
import fcntl
import os
import select
import struct
import termios
import time
import subprocess
import sys

FRAME = 8                      # S24_LE stereo: two 4-byte samples
CHUNK = 128 * FRAME            # frames read from the master per round
# The card buffer in ms (PC_AUDIO_MS, default 20): lower is less delay, higher survives a slow moment of the emulator.
BUFFER_MS = max(5, int(os.environ.get('PC_AUDIO_MS', '20')))
# More than three buffers queued in the master FIFO or the cue buffer: drop the excess. That only happens when the
# player's clock drifts ahead of the card's or at start-up; dropping on every short burst of the emulator was heard
# as clicks.
LAG_MAX = 44100 * BUFFER_MS * 3 // 1000 * FRAME
# The cue is written right after the master, but under qemu it can arrive a block late. It is played this far behind
# the master (about 3 ms) so a late block is still there in time, instead of a gap of silence (a click).
CUE_PRE = 128 * FRAME
CUE_MAX = 384 * FRAME          # more than this waiting (about 9 ms): trim back to CUE_PRE so it stays with the master


def interleave(m, c):
    """Two stereo blocks of the same length -> one 4-channel block (master L R, cue L R per frame)."""
    out = bytearray(len(m) * 2)
    for i in range(FRAME):
        out[i::FRAME * 2] = m[i::FRAME]
        out[FRAME + i::FRAME * 2] = c[i::FRAME]
    return out


def queued(fd):
    """Bytes waiting in a FIFO."""
    return struct.unpack('i', fcntl.ioctl(fd, termios.FIONREAD, b'\0\0\0\0'))[0]


def drop_backlog(fd, keep):
    """Throw away what a FIFO holds beyond `keep` bytes, whole frames only: audio that queued up while the player ran
    ahead of the card (or before aplay started) would otherwise stay as delay for the rest of the run."""
    excess = queued(fd) - keep
    excess -= excess % FRAME
    while excess > 0:
        excess -= len(os.read(fd, min(excess, 65536)))


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    master_path, cue_path = sys.argv[1], sys.argv[2]
    device = sys.argv[3] if len(sys.argv) > 3 else 'plughw:CARD=DDJFLX4,DEV=0'
    # Read-write opens never block waiting for the other end and never see end-of-file when the player restarts.
    master = os.open(master_path, os.O_RDWR)
    cue = os.open(cue_path, os.O_RDWR | os.O_NONBLOCK)
    play = subprocess.Popen(['aplay', '-D', device, '-t', 'raw', '-f', 'S24_LE', '-c', '4', '-r', '44100',
                             '--buffer-time=%d' % (BUFFER_MS * 1000),
                             '--period-time=%d' % (BUFFER_MS * 250)], stdin=subprocess.PIPE, bufsize=0)
    print('audio-out: master + headphones -> %s outputs 1/2 + 3/4' % device, flush=True)
    m_rest = b''
    c_buf = bytearray()
    c_primed = False
    drops = gaps = trims = 0
    t_report = time.monotonic() + 60
    while play.poll() is None:
        now = time.monotonic()
        if now >= t_report:
            if drops or gaps or trims:
                print('audio-out: last minute: %d master backlog drops, %d headphone gaps, %d headphone trims'
                      % (drops, gaps, trims), flush=True)
            drops = gaps = trims = 0
            t_report = now + 60
        select.select([master], [], [])
        if not m_rest and queued(master) > LAG_MAX:
            drop_backlog(master, LAG_MAX // 3)
            drops += 1
        data = m_rest + os.read(master, CHUNK)
        n = len(data) // FRAME * FRAME
        m, m_rest = data[:n], data[n:]
        if not n:
            continue
        try:
            while True:
                got = os.read(cue, 65536)
                if not got:
                    break
                c_buf += got
        except BlockingIOError:
            pass
        # Whatever still waits in the master FIFO is audio the cue has already been read for: keep that much more
        # cue, or the headphones run ahead of the master (heard as an echo when both are on).
        behind = queued(master) + len(m_rest)
        if len(c_buf) - n - behind > CUE_MAX:
            cut = len(c_buf) - n - behind - CUE_PRE
            del c_buf[:cut - cut % FRAME]
            trims += 1
        if not c_primed and len(c_buf) >= CUE_PRE + n:
            c_primed = True
        if c_primed and len(c_buf) >= n:
            c = bytes(c_buf[:n])
            del c_buf[:n]
        else:
            if c_primed:
                gaps += 1
            c_primed = False
            c = bytes(n)
        try:
            play.stdin.write(interleave(m, c))
        except BrokenPipeError:
            break
    sys.exit('audio-out: aplay stopped (is the FLX4 plugged in, or held by another program?)')


if __name__ == '__main__':
    main()
