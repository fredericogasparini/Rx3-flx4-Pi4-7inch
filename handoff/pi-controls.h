/* RX3_TOP_BUTTONS_V3: trial, reversible */
/* RX3_TOP_BUTTONS_V1: trial, reversible */
#ifndef PI_CONTROLS_H
#define PI_CONTROLS_H
/* Shared geometry and controls for the presenter (fb-present.c) and the touch bridge (touch-bridge.c).
   7-inch layout: the complete 1280x800 firmware picture fills the area below
   six top-row buttons on the original 800x480 Raspberry Pi display.
   Everything else (deck faders, master/headphone levels, crossfader, cue buttons, browse/load/play keys)
   lives on the DDJ-FLX4 or on the firmware's own touch UI. */
/* Override at build time: gcc -DRX3_ROOT_PATH='"/home/you/rx3-rootfs"' ... (install.sh does this). */
#ifndef RX3_ROOT_PATH
#define RX3_ROOT_PATH "/home/rx3/rx3-rootfs"
#endif
#define UI_STATE RX3_ROOT_PATH "/dev/rx3-ui-state"
#define UI_CONTROL RX3_ROOT_PATH "/dev/rx3-control"
#define FW_W 1280
#define FW_H 800
struct command {int key,operation,channel,value;float analog;int extra;};
/* level[] and headphone_cue are unused since the on-screen mixer went; kept so the state file layout is unchanged. */
struct ui_state {unsigned magic;float level[6];unsigned pressed;unsigned headphone_cue;int cursor_x,cursor_y,cursor_visible;unsigned shutdown_show,shutdown_progress;};
struct button {const char *label,*sub;int key,channel;unsigned color;};
#define NBUTTONS 6
static const struct button buttons[NBUTTONS]={
 {"SOURCE",0,0x201,0,0x08699c},
 {"BROWSE",0,0x202,0,0x08699c},
 {"USB1",0,0x8002,1,0x7a2f2f},
 {"USB2",0,0x8002,2,0x7a2f2f},
 {"SEARCH",0,-1,0,0x08699c},
 {"POWER",0,-2,0,0x08699c}
};
/* RX3 top-row v3: full-width display with independent horizontal/vertical
   scaling. Keep the entire 1280x800 firmware frame visible without cropping.
   7-inch aspect ratio differs from firmware so FIT-to-area stretches modestly. */
struct layout {int W,H,rot,LW,LH,col,cx,cy,cw,ch;double s,sx,sy;struct {int x,y,w,h;} btn[NBUTTONS],status;};
static struct layout make_layout(int W,int H,int rot){
 struct layout L;L.W=W;L.H=H;L.rot=rot;
 int sideways=rot==90||rot==270;L.LW=sideways?H:W;L.LH=sideways?W:H;
 L.col=L.LW/10;
 /* Shorter, more hardware-like button rail. */
 int top=L.LH/12;if(top<42)top=42;if(top>70)top=70;
 int margin=L.LW/68;if(margin<6)margin=6;
 int gap=L.LW/120;if(gap<4)gap=4;
 int bw=(L.LW-2*margin-5*gap)/NBUTTONS;
 int bh=top*68/100;if(bh<25)bh=25;
 for(int i=0;i<NBUTTONS;i++){
  L.btn[i].x=margin+i*(bw+gap);L.btn[i].y=(top-bh)/2;
  L.btn[i].w=bw;L.btn[i].h=bh;
 }
 /* Fill available viewport, preserving all edges and all screen content. */
 int xmargin=L.LW/120;if(xmargin<3)xmargin=3;
 int bottom=L.LH/140;if(bottom<3)bottom=3;
 L.cx=xmargin;L.cy=top;
 L.cw=L.LW-2*xmargin;L.ch=L.LH-top-bottom;
 /* RX3_FIT=fit keeps the firmware's 16:10 shape: the largest picture that fits the same area, centred, with
    the spare width left as plain side columns (1024x600: 874x546 at 75,50). Unset or "stretch": the above. */
 {const char*e=getenv("RX3_FIT");
  if(e&&!strcmp(e,"fit")){double s=(double)L.cw/FW_W;if((double)L.ch/FW_H<s)s=(double)L.ch/FW_H;
   int w=(int)(FW_W*s+0.5),h=(int)(FW_H*s+0.5);if(w>L.cw)w=L.cw;if(h>L.ch)h=L.ch;
   L.cx=(L.LW-w)/2;L.cy=top+(L.ch-h)/2;L.cw=w;L.ch=h;}
  else if(e&&*e&&strcmp(e,"stretch"))fprintf(stderr,"RX3_FIT=%s ignored: use fit or stretch\n",e);}
 L.sx=(double)L.cw/FW_W;L.sy=(double)L.ch/FW_H;
 L.s=L.sx; /* only for existing diagnostics; sampling uses sx / sy */
 L.status.x=0;L.status.y=L.LH+10;L.status.w=0;L.status.h=0;
 return L;
}
/* Panel pixel -> logical pixel (rotation only; the canvas covers the whole panel). */
static inline void panel_to_logical(const struct layout*L,int px,int py,int*lx,int*ly){
 switch(L->rot){case 90:*lx=py;*ly=L->LH-1-px;break;case 180:*lx=L->LW-1-px;*ly=L->LH-1-py;break;case 270:*lx=L->LW-1-py;*ly=px;break;default:*lx=px;*ly=py;}}
/* Touch calibration for panels whose touch axes do not match the picture (common on HDMI panels with USB touch):
   RX3_TOUCH_SWAP_XY=1 makes the touch X axis drive the panel's vertical axis; RX3_TOUCH_INVERT_X / _Y=1 then
   mirror the panel axes. Values other than empty or "0" count as on. */
struct touch_cal {int swap,invx,invy;};
static int env_on(const char*n){const char*e=getenv(n);return e&&*e&&strcmp(e,"0");}
static struct touch_cal touch_cal_from_env(void){struct touch_cal c={env_on("RX3_TOUCH_SWAP_XY"),env_on("RX3_TOUCH_INVERT_X"),env_on("RX3_TOUCH_INVERT_Y")};return c;}
/* Raw touch coordinates (device ranges xmin..xmax, ymin..ymax) -> panel pixel. */
static void touch_to_panel(const struct layout*L,const struct touch_cal*c,int x,int y,int xmin,int xmax,int ymin,int ymax,int*px,int*py){
 long rx=(long)x-xmin,rw=(long)xmax-xmin+1,ry=(long)y-ymin,rh=(long)ymax-ymin+1;
 if(rw<1)rw=1;if(rh<1)rh=1;if(rx<0)rx=0;if(rx>rw-1)rx=rw-1;if(ry<0)ry=0;if(ry>rh-1)ry=rh-1;
 if(c&&c->swap){long t=rx;rx=ry;ry=t;t=rw;rw=rh;rh=t;}
 if(c&&c->invx)rx=rw-1-rx;if(c&&c->invy)ry=rh-1-ry;
 *px=(int)(rx*L->W/rw);*py=(int)(ry*L->H/rh);}
/* Logical pixel -> firmware pixel (clamped); returns 1 when the point is on the firmware picture. */
static int logical_to_firmware(const struct layout*L,int lx,int ly,int*fwx,int*fwy){
 int x=(int)((lx-L->cx)/L->sx),y=(int)((ly-L->cy)/L->sy);
 if(x<0)x=0;if(x>FW_W-1)x=FW_W-1;if(y<0)y=0;if(y>FW_H-1)y=FW_H-1;*fwx=x;*fwy=y;
 return lx>=L->cx&&lx<L->cx+L->cw&&ly>=L->cy&&ly<L->cy+L->ch;}
static int button_at(const struct layout*L,int lx,int ly){
 for(int i=0;i<NBUTTONS;i++)if(lx>=L->btn[i].x&&lx<L->btn[i].x+L->btn[i].w&&ly>=L->btn[i].y&&ly<L->btn[i].y+L->btn[i].h)return i;return -1;}
/* SOURCE-screen shutdown test overlay. Firmware coordinates keep its location
   consistent with every existing panel size and rotation. */
#define RX3_POWER_X 805
#define RX3_POWER_Y 608
#define RX3_POWER_W 365
#define RX3_POWER_H 59
#define RX3_POWER_HOLD_MS 3000
/* v3: SOURCE page fingerprint obtained from *read-only numeric* measurements
   on the real Pi 4 (firmware 1.19, native 1280 x 800 BGRX framebuffer).
   SOURCE stays constant while idle. Navigating with FLX4 changes the title
   and removes the MY SETTINGS caption. Check BOTH regions independently.
   On any unexpected screen or missing framebuffer, fail closed (no button).
   Detection is entirely host-side; no Pioneer firmware code is changed. */
static int rx3_source_screen_visible(const unsigned char *fb){
 if(!fb)return 0;
 int head=0,settings=0;
 for(int y=30;y<88;y+=2)for(int x=12;x<188;x+=2){
  const unsigned char *p=fb+((size_t)y*FW_W+x)*4;
  head+=(p[0]>140&&p[1]>140&&p[2]>110);
 }
 for(int y=510;y<620;y+=4)for(int x=745;x<1255;x+=4){
  const unsigned char *p=fb+((size_t)y*FW_W+x)*4;
  settings+=(p[0]>140&&p[1]>140&&p[2]>110);
 }
 /* Measured SOURCE 105 / 112; hardware BROWSE 187 / 0.
    Use tolerance for slight rendering differences, never a match solely
    on the title or an arbitrary "learned" screen. */
 return head>=70&&head<=150&&settings>=70&&settings<=175;
}
/* Deck screen: the same two stable label regions controller-bridge.py's deck_showing() reads ("TRACK" in each
   deck's bottom panel; measured on firmware 1.19: deck 75/75 lit pixels, library 204/0). */
static int rx3_deck_screen_visible(const unsigned char *fb){
 static const int r[2][4]={{36,648,80,661},{676,648,720,661}};
 if(!fb)return 0;
 for(int k=0;k<2;k++){int lit=0;
  for(int y=r[k][1];y<r[k][3];y++)for(int x=r[k][0];x<r[k][2];x++){const unsigned char *p=fb+((size_t)y*FW_W+x)*4;lit+=p[0]>170&&p[1]>170&&p[2]>170;}
  if(lit<75-18||lit>75+18)return 0;}
 return 1;
}
/* Deck QUANTIZE (after wilfredilagan/full-touch-ui-xdj-rx3, MIT): the firmware draws "QUANTIZE" and the beat value
   in red-orange (255,69,24) in the slot under SINGLE only while it is on, but never binds a touch to it. A tap there
   on the deck screen sends the deck's own key (0x410b, DeckQuantize) on its channel, as SHIFT + headphone CUE does
   on the FLX4. Slot in firmware pixels: x 12-103, y 728-787 for deck 1, 640 px right for deck 2. */
#define K_DECK_QUANTIZE 0x410b
static void deck_quantize_rect(int deck,int*x,int*y,int*w,int*h){*x=12+640*(deck-1);*y=728;*w=92;*h=60;}
static int deck_quantize_at(int fwx,int fwy){
 for(int d=1;d<=2;d++){int x,y,w,h;deck_quantize_rect(d,&x,&y,&w,&h);if(fwx>=x&&fwx<x+w&&fwy>=y&&fwy<y+h)return d;}
 return 0;}
static int rx3_deck_quantize_on(const unsigned char *fb,int deck){
 if(!fb)return 0;int x0,y0,w,h,n=0;deck_quantize_rect(deck,&x0,&y0,&w,&h);
 for(int y=y0;y<y0+h;y++)for(int x=x0;x<x0+w;x++){const unsigned char *p=fb+((size_t)y*FW_W+x)*4;n+=p[2]>200&&p[1]>30&&p[1]<110&&p[0]<70;}
 return n>=30;   /* measured lit: ~170 px of (255,69,24)/(239,65,16) */
}
/* Nothing drawn in the slot at all: quantize off. (On a deck without a track the firmware draws it grey, which
   rx3_deck_quantize_on() does not count as on, so the placeholder must test for an empty slot, not for "not lit".) */
static int rx3_deck_quantize_slot_empty(const unsigned char *fb,int deck){
 if(!fb)return 0;int x0,y0,w,h,n=0;deck_quantize_rect(deck,&x0,&y0,&w,&h);
 for(int y=y0;y<y0+h;y++)for(int x=x0;x<x0+w;x++){const unsigned char *p=fb+((size_t)y*FW_W+x)*4;n+=p[0]>48||p[1]>48||p[2]>48;}
 return n<10;
}
static void power_rect(const struct layout *L,int *x,int *y,int *w,int *h){
 *x=L->cx+(int)(RX3_POWER_X*L->sx);*y=L->cy+(int)(RX3_POWER_Y*L->sy);
 *w=(int)(RX3_POWER_W*L->sx);*h=(int)(RX3_POWER_H*L->sy);
}
static int power_at(const struct layout *L,int lx,int ly){
 int x,y,w,h;power_rect(L,&x,&y,&w,&h);
 return lx>=x&&lx<x+w&&ly>=y&&ly<y+h;
}
/* RX3_ROTATE picks the rotation (0/90/180/270, clockwise); otherwise portrait panels get 90, landscape 0. */
static int rotation_for(int W,int H){const char*e=getenv("RX3_ROTATE");
 if(e&&*e){int r=atoi(e);if(r==0||r==90||r==180||r==270)return r;fprintf(stderr,"RX3_ROTATE=%s ignored: use 0, 90, 180 or 270\n",e);}
 return H>W?90:0;}
/* RX3_FB names the framebuffer to draw on (rx3-env.sh picks the DSI panel when one exists). */
static const char *fb_device(void){const char*e=getenv("RX3_FB");return e&&*e?e:"/dev/fb0";}
#endif
