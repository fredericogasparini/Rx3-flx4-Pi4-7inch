/* rx3-touch-bridge: turn touchscreen (or mouse, or replayed) input into RX3 firmware touch reports and presses of
   the touch UI the presenter draws (pi-controls.h), using the same layout.
   usage: rx3-touch-bridge [--mouse] <event device> <touch fifo>
          rx3-touch-bridge --replay <touch fifo>   (evdev events on stdin, in firmware coordinates 1280x800) */
#include <linux/input.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <time.h>
#include "pi-controls.h"
#include "fb-frame.h"
struct __attribute__((packed)) report {uint8_t down,pad;uint16_t x,y;};
struct finger {int x,y,down,active,region,escalated,slot;long down_at;};
static int control;
static struct ui_state *state;
static long millis(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000+t.tv_nsec/1000000;}
#define SHORTCUT_HOLD_MS 500          /* like the firmware's MENU hold for UTILITY (measured ~0.5 s in the emulator) */
/* The firmware's picture (read only), for which screen is up: the shim's 32-bit snapshot of the last finished frame
   (fb-frame.h), which stays 32-bit when the firmware draws at 16 bpp; the live picture only with an old shim. */
static const unsigned char *source_fb=0;
static int open_source_fb(void){
 int fd=open(RX3_ROOT_PATH "/dev/fb0",O_RDONLY);
 if(fd<0)return 0;
 struct stat st;
 if(fstat(fd,&st)!=0||st.st_size<(off_t)FW_W*FW_H*4){close(fd);return 0;}
 off_t at=st.st_size>=(off_t)RX3_FB_FILE_BYTES?RX3_FB_SNAP:0;
 void *mapped=mmap(0,(size_t)FW_W*FW_H*4,PROT_READ,MAP_SHARED,fd,at);
 close(fd);
 if(mapped==MAP_FAILED)return 0;
 source_fb=(const unsigned char *)mapped;
 return 1;
}
static int request_poweroff(void){
 int fd=open(RX3_ROOT_PATH "/dev/rx3-priv",O_WRONLY|O_NONBLOCK);
 if(fd<0){perror("open shutdown helper");return 0;}
 const char *msg="poweroff\n";
 int ok=(write(fd,msg,strlen(msg))==(ssize_t)strlen(msg));
 if(!ok)perror("write shutdown helper");
 close(fd);return ok;
}

/* RX3 key ids (keycodes.txt) sent from here besides those in pi-controls.h. */
#define K_MENU 0x206             /* tap: SOURCE screen only; held ~2 s: UTILITY from any screen (the firmware times it) */
#define K_SHORTCUT 0x210
#define K_ROTARY 0x420c          /* browse knob: op 4 = turn, press = select */
#define K_BACK 0x420d
/* One record to the control shim's FIFO (control-shim.c). op: 0 press, 2 release, 4 / 5 analog or switch value. */
static void command(int key,int op,int ch,int value,float a){struct command c={key,op,ch,value,a,0};if(write(control,&c,sizeof(c))!=sizeof(c))perror("control");}
/* Top-bar buttons send their key as a tap on release, so a hold can mean something else: BROWSE held 0.5 s opens the
   SHORTCUT settings screen (LCD/jog brightness, vinyl speed adjust, waveform colour, quantize, headphone mono/split,
   fader curve ...) instead of the plain browse tap. */
static void shortcut_open(void){command(K_SHORTCUT,0,0,0,0);command(K_SHORTCUT,2,0,0,0);}
/* USB STOP (0x8002, channel = slot) is a plain press/release: the firmware times the hold itself (ejects ~1.9 s after
   the press, an earlier release cancels). Never send its code 1 "long-pressed" event without a press. */
#define K_USB_STOP 0x8002
#define R_UI 100                 /* finger region of in-frame item i: R_UI + i */
#define R_DECKBTN -100           /* deck button: R_DECKBTN - ((deck-1)*DB_N + button) */
static void deck_button_up(int region){int k=R_DECKBTN-region;command(db_key[k%DB_N],2,k/DB_N+1,0,0);}
int main(int argc,char**argv){
 if(argc<3)return 2;
 int replay=!strcmp(argv[1],"--replay"),mouse=!strcmp(argv[1],"--mouse");if(mouse){if(argc<4)return 2;argv++;}
 int in=replay?0:open(argv[1],O_RDONLY),out=open(argv[2],O_RDWR|O_NONBLOCK);control=open(UI_CONTROL,O_RDWR|O_NONBLOCK);
 if(in<0||out<0||control<0){perror("open");return 1;}
 int sf=open(UI_STATE,O_RDWR|O_CREAT,0600);if(sf<0||ftruncate(sf,sizeof(struct ui_state)))return 1;
 state=mmap(0,sizeof(*state),PROT_READ|PROT_WRITE,MAP_SHARED,sf,0);if(state==MAP_FAILED)return 1;
 if(state->magic!=UI_STATE_MAGIC)*state=(struct ui_state){UI_STATE_MAGIC,0,0,0,0,0,-1};
 state->hold_progress=0;state->pressed=0;state->ui_nav=-1;   /* no finger is down at start */
 int W=1280,H=720;{int fb=open(fb_device(),O_RDONLY);if(fb>=0){struct fb_var_screeninfo v;if(!ioctl(fb,FBIOGET_VSCREENINFO,&v)){W=v.xres;H=v.yres;}close(fb);}}
 struct layout L=make_layout(W,H,rotation_for(W,H));
 struct input_absinfo ax={.maximum=W-1},ay={.maximum=H-1};struct finger fingers[10]={0};
 int single_touch=0;
 if(!replay&&!mouse&&(ioctl(in,EVIOCGABS(ABS_MT_POSITION_X),&ax)||ioctl(in,EVIOCGABS(ABS_MT_POSITION_Y),&ay))){
  if(ioctl(in,EVIOCGABS(ABS_X),&ax)||ioctl(in,EVIOCGABS(ABS_Y),&ay)){perror("touch ranges");return 1;}
  single_touch=1;
 }
 struct touch_cal cal=touch_cal_from_env();
 fprintf(stderr,"touch bridge: %s%s, panel %dx%d rotate %d, logical %dx%d, firmware %dx%d at %d,%d, touch %d..%d x %d..%d%s%s%s\n",
  mouse?"mouse":replay?"replay (firmware coordinates)":"touchscreen",single_touch?" (single touch)":"",W,H,L.rot,L.LW,L.LH,L.cw,L.ch,L.cx,L.cy,ax.minimum,ax.maximum,ay.minimum,ay.maximum,
  cal.swap?", swap xy":"",cal.invx?", invert x":"",cal.invy?", invert y":"");
 if(mouse){fingers[0].x=L.LW/2;fingers[0].y=L.LH/2;state->cursor_x=fingers[0].x;state->cursor_y=fingers[0].y;state->cursor_visible=1;fprintf(stderr,"mouse mode: left=touch, wheel=browse, right=back, middle=enter\n");}
 if(!open_source_fb())fprintf(stderr,"touch bridge: cannot read the firmware picture; in-frame buttons off\n");
 int slot=0,source=-1,ux=0,uy=0,release=0;struct input_event e;struct pollfd p={in,POLLIN,0};
 for(;;){
  int ready=poll(&p,1,10);if(ready<0)return 1;
  if(ready){if(read(in,&e,sizeof(e))!=sizeof(e))break;
   if(mouse){struct finger*f=&fingers[0];
    if(e.type==EV_REL){if(e.code==REL_X)f->x+=e.value;if(e.code==REL_Y)f->y+=e.value;if(f->x<0)f->x=0;if(f->x>L.LW-1)f->x=L.LW-1;if(f->y<0)f->y=0;if(f->y>L.LH-1)f->y=L.LH-1;
     if(e.code==REL_WHEEL&&e.value)command(K_ROTARY,4,0,e.value>0?-1:1,0);}
    if(e.type==EV_KEY){if(e.code==BTN_LEFT)f->down=e.value;if(e.code==BTN_RIGHT&&e.value<2)command(K_BACK,e.value?0:2,0,0,0);if(e.code==BTN_MIDDLE&&e.value<2)command(K_ROTARY,e.value?0:2,0,0,0);}
    state->cursor_x=f->x;state->cursor_y=f->y;}
   else if(single_touch){
    if(e.type==EV_ABS && e.code==ABS_X)fingers[0].x=e.value;
    if(e.type==EV_ABS && e.code==ABS_Y)fingers[0].y=e.value;
    if(e.type==EV_KEY && (e.code==BTN_TOUCH||e.code==BTN_LEFT))fingers[0].down=e.value!=0;  /* some USB panels send BTN_LEFT */
   }
   else if(e.type==EV_ABS){if(e.code==ABS_MT_SLOT)slot=e.value;if(slot>=0&&slot<10){struct finger*f=&fingers[slot];if(e.code==ABS_MT_POSITION_X)f->x=e.value;if(e.code==ABS_MT_POSITION_Y)f->y=e.value;if(e.code==ABS_MT_TRACKING_ID)f->down=e.value>=0;}}
   if(e.type!=EV_SYN||e.code!=SYN_REPORT)continue;
  }
  for(int i=0;i<10;i++){
   struct finger*f=&fingers[i];int lx,ly,fwx,fwy;
   if(replay){fwx=f->x;fwy=f->y;lx=L.cx+(int)(fwx*L.sx);ly=L.cy+(int)(fwy*L.sy);}
   else{if(mouse){lx=f->x;ly=f->y;}else{int px,py;touch_to_panel(&L,&cal,f->x,f->y,ax.minimum,ax.maximum,ay.minimum,ay.maximum,&px,&py);panel_to_logical(&L,px,py,&lx,&ly);}
    fwx=(int)((lx-L.cx)/L.sx);fwy=(int)((ly-L.cy)/L.sy);}
   if(fwx<0)fwx=0;if(fwx>FW_W-1)fwx=FW_W-1;if(fwy<0)fwy=0;if(fwy>FW_H-1)fwy=FW_H-1;
   int in_picture=lx>=L.cx&&lx<L.cx+L.cw&&ly>=L.cy&&ly<L.cy+L.ch;
   if(f->down&&!f->active){f->active=1;f->escalated=0;f->down_at=millis();
    /* The in-frame UI first (only what the presenter shows on this screen), then the deck buttons (VINYL / SLIP /
       Q), then the firmware's own touch screen. */
    int scr=rx3_screen(source_fb),slot=scr==SCR_SOURCE?ui_row_slot(ui_source_row(source_fb)):0;
    int item=ui_col_at(&L,lx,ly),db,dd=0;
    if(item<0&&in_picture)item=ui_item_at(scr,slot,!L.nw,fwx,fwy);
    if(item>=0){f->region=R_UI+item;state->pressed|=1u<<item;
     if(item==UI_MENU)command(K_MENU,0,0,0,0);   /* held like the hardware key */
     if(item==UI_EJECT){f->slot=slot;state->hold_progress=0;command(K_USB_STOP,0,slot,0,0);fprintf(stderr,"EJECT USB%d: held\n",slot);}
     if(item==UI_POWER)state->hold_progress=0;
    }else if(in_picture&&scr==SCR_DECK&&(db=deck_button_at(fwx,fwy,&dd))>=0&&deck_bar_here(source_fb,dd)){
     /* VINYL / SLIP / Q: the deck's own key, held while the finger is down; the touch is not forwarded. */
     f->region=R_DECKBTN-((dd-1)*DB_N+db);
     command(db_key[db],0,dd,0,0);
     fprintf(stderr,"deck %d %s\n",dd,db_label[db]);
    }else if(in_picture&&source<0){source=i;f->region=0;}
    else f->region=-1;
    fprintf(stderr,"touch begin slot=%d logical=%d,%d firmware=%d,%d screen=%d region=%d\n",i,lx,ly,fwx,fwy,scr,f->region);
   }
   if(f->active&&f->down&&f->region==0){ux=fwx;uy=fwy;}
   if(f->active&&f->down&&!f->escalated){long held=millis()-f->down_at;
    if(f->region==R_UI+UI_BROWSE&&held>=SHORTCUT_HOLD_MS){f->escalated=1;state->pressed&=~(1u<<UI_BROWSE);shortcut_open();fprintf(stderr,"BROWSE held: SHORTCUT\n");}
    if(f->region==R_UI+UI_EJECT){unsigned pct=(unsigned)(held*100/UI_EJECT_HOLD_MS);state->hold_progress=pct>100?100:pct/5*5;
     if(held>=UI_EJECT_HOLD_MS+200){f->escalated=1;command(K_USB_STOP,2,f->slot,0,0);fprintf(stderr,"EJECT USB%d: done\n",f->slot);}}
    if(f->region==R_UI+UI_POWER){unsigned pct=(unsigned)(held*100/UI_POWER_HOLD_MS);state->hold_progress=pct>100?100:pct/5*5;
     if(held>=UI_POWER_HOLD_MS){f->escalated=1;
      if(request_poweroff())fprintf(stderr,"RX3 POWER OFF: 3-second hold, requested system shutdown\n");
      else state->hold_progress=0;}}
   }
   if(f->active&&!f->down){
    if(f->region>=R_UI){int item=f->region-R_UI;state->pressed&=~(1u<<item);
     if(item<UI_NAV&&!f->escalated){command(ui_nav_key[item],0,0,0,0);command(ui_nav_key[item],2,0,0,0);
      /* Only the browse buttons are remembered: SOURCE (tapped again: back to the screen before) and SEARCH are told
         by the screen itself, and the browse screen they lead back to keeps its own button lit. */
      if(item==UI_BROWSE||item==UI_TAGLIST||item==UI_PLAYLIST)state->ui_nav=item;}
     if(item==UI_MENU)command(K_MENU,2,0,0,0);
     if(item==UI_SHORTCUT)shortcut_open();
     if(item==UI_EJECT&&!f->escalated){command(K_USB_STOP,2,f->slot,0,0);fprintf(stderr,"EJECT USB%d: released early, cancelled\n",f->slot);}
     if(item==UI_EJECT||item==UI_POWER)state->hold_progress=0;}
    if(f->region<=R_DECKBTN)deck_button_up(f->region);
    if(source==i){source=-1;release=10;}f->active=0;
   }
  }
  /* The firmware's own touch panel (a TSC2007, upside down in x): one report per pass while a finger is on the
     picture, then a few "up" reports so a release is never missed. */
  if(source>=0||release){struct report r={source>=0,0,37+(FW_W-ux)*3976/FW_W,72+uy*3856/FW_H};if(write(out,&r,sizeof(r))!=sizeof(r))perror("touch report");if(source<0)release--;}
 }
 for(int i=0;i<10;i++)if(fingers[i].active){struct finger *f=&fingers[i];   /* let go of anything still held */
  if(f->region<=R_DECKBTN)deck_button_up(f->region);
  if(f->region==R_UI+UI_EJECT)command(K_USB_STOP,2,f->slot,0,0);
  if(f->region==R_UI+UI_MENU)command(K_MENU,2,0,0,0);}
 state->pressed=0;state->hold_progress=0;
 return 0;
}
