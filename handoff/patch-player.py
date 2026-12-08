from pathlib import Path
import struct
b=Path(__file__).parent;p=bytearray((b/'pi-runtime/rbp').read_bytes())
def patch(a,v):p[a-0x8000:a-0x8000+len(v)]=v
def words(a,*v):patch(a,struct.pack('<'+'I'*len(v),*v))
def branch(a,b,link=False):return (0xeb000000 if link else 0xea000000)|(((b-a-8)//4)&0xffffff)
words(0x10284,0xe320f000)
patch(0x4234c,(b/'pi-clock.bin').read_bytes())
words(0x42318,branch(0x42318,0x4234c))
words(0x42330,0xe92d4010,branch(0x42334,0x4234c,True),0xe300314d,0xe0810390,0xe8bd8010)
patch(0x443454,b'debug\0')
# The firmware's drawing depth (DS_HW_Core_Layer_Create: movw/movt r3 = the DirectFB layer format). Stock asks for
# DSPF_RGB16 (0x00200801), kept by default; RX3_FW_BPP=32 asks for DSPF_RGB32 (0x00400c03). build-rootfs.sh writes the
# same depth to /etc/directfbrc, and fbshim.c reads this word back, so the three always agree.
import os
if os.environ.get('RX3_FW_BPP', '16') == '16': words(0x1a3ab8,0xe3003801); words(0x1a3ac0,0xe3403020)
else: words(0x1a3ab8,0xe3003c03); words(0x1a3ac0,0xe3403040)
# Original GPIO interrupts do not exist on the Pi; retain emulated initial states.
words(0x28ac8,0xe12fff1e)
# Select the existing audio profile; PCM devices are redirected by fbshim.
words(0x3c6654,0xe3a00001)
# The image lookup's bound (NS_GetImageInfo: movw r3,#0x15cc, the last stock image id) raised to 0x16a5, so the RMX's
# private images (rmx/core/rx3_screen.c: the tabs and the lettering, appended after the stock table) are found. Ids
# past the stock table are never asked for unless librx3_rmx.so has installed the longer table.
stock=struct.pack('<I',0xe30135cc)
assert p[0x1d192c-0x8000:0x1d192c-0x7ffc]==stock,'unexpected bytes at 0x1d192c: not firmware 1.19'
words(0x1d192c,0xe30136a5)
(b/'rbp-pi').write_bytes(p)
