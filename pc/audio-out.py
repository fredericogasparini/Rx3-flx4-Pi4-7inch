#!/usr/bin/env python3
"""audio-out.py -- play the emulated player's sound on the DDJ-FLX4 plugged into the PC (PC only).

    python3 pc/audio-out.py MASTER_FIFO CUE_FIFO [ALSA_DEVICE]

pcaudio.c copies every block the firmware writes to master and to the headphones into two FIFOs, as S24_LE stereo at
44.1 kHz. This joins them into one 4-channel stream, master on outputs 1/2 and headphones on 3/4 (the same split as
handoff/asound.conf on the Pi), and hands it to aplay on the FLX4 (default plughw:CARD=DDJFLX4,DEV=0).

The master FIFO sets the pace: the cue side is read without waiting and padded with silence when it is behind, so
the headphones never stall the master. Latency is kept low: a 20 ms aplay buffer (PC_AUDIO_MS), and anything more
than half of that queued in a FIFO is dropped. Under qemu the player may not keep up in real time, so
expect underruns ("underrun!!!" in run/audio.log) and clicks; it is for checking the mix, not for playing a set.
"""
import fcntl
import os
import select
import struct
import termios
import subprocess
import sys

FRAME = 8                      # S24_LE stereo: two 4-byte samples
CHUNK = 128 * FRAME            # frames read from the master per round
# The card buffer in ms (PC_AUDIO_MS, default 20): lower is less delay, higher survives a slow moment of the emulator.
BUFFER_MS = max(5, int(os.environ.get('PC_AUDIO_MS', '20')))
LAG_MAX = 44100 * BUFFER_MS // 2000 * FRAME   # more than half a buffer queued in a FIFO (or the cue buffer): drop it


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
    while play.poll() is None:
        select.select([master], [], [])
        if not m_rest:
            drop_backlog(master, LAG_MAX)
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
        excess = len(c_buf) - LAG_MAX
        if excess > 0:
            del c_buf[:excess + -excess % FRAME]
        take = min(n, len(c_buf) // FRAME * FRAME)
        c = bytes(c_buf[:take]) + bytes(n - take)
        del c_buf[:take]
        try:
            play.stdin.write(interleave(m, c))
        except BrokenPipeError:
            break
    sys.exit('audio-out: aplay stopped (is the FLX4 plugged in, or held by another program?)')


if __name__ == '__main__':
    main()
