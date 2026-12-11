#ifndef PI_CONTROLS_H
#define PI_CONTROLS_H
/* Shared geometry and controls for the presenter (fb-present.c) and the touch bridge (touch-bridge.c).
   The complete 1280x800 firmware picture fills the panel (or, with RX3_FIT=fit, keeps its shape). The touch buttons
   standing in for RX3 hardware the controller lacks (SOURCE, BROWSE, TAG LIST, PLAYLIST, SEARCH, MENU, SHORTCUT,
   USB STOP, power, VINYL / SLIP / QUANTIZE) are drawn into the firmware picture itself, in places the firmware leaves
   empty (the in-frame UI below), or in a side column where the panel has spare width. Everything else lives on the
   DDJ-FLX4 or on the firmware's own touch UI. */
/* Override at build time: gcc -DRX3_ROOT_PATH='"/home/you/rx3-rootfs"' ... (install.sh does this). */
#ifndef RX3_ROOT_PATH
#define RX3_ROOT_PATH "/home/rx3/rx3-rootfs"
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define UI_STATE RX3_ROOT_PATH "/dev/rx3-ui-state"
#define UI_CONTROL RX3_ROOT_PATH "/dev/rx3-control"
#define FW_W 1280
#define FW_H 800
struct command {int key,operation,channel,value;float analog;int extra;};
/* Shared between the touch bridge (writes) and the presenter (draws), in the file UI_STATE. Either one sets it up
   when the magic does not match (a new or an older layout). pressed: bit per UI item (UI_*) under a finger;
   cursor_*: the mouse pointer (touch-bridge --mouse); hold_progress: 0-100 of the hold on EJECT or POWER OFF;
   ui_nav: the last of BROWSE, TAG LIST, PLAYLIST tapped (or -1). */
#define UI_STATE_MAGIC 0x52583333
struct ui_state {unsigned magic,pressed;int cursor_x,cursor_y,cursor_visible;unsigned hold_progress;int ui_nav;};
struct layout {int W,H,rot,LW,LH,cx,cy,cw,ch,nx,nw;double s,sx,sy;};   /* nx,nw: the side button column (nw 0: none) */
static struct layout make_layout(int W,int H,int rot){
 struct layout L;L.W=W;L.H=H;L.rot=rot;
 int sideways=rot==90||rot==270;L.LW=sideways?H:W;L.LH=sideways?W:H;
 L.cx=0;L.cy=0;L.cw=L.LW;L.ch=L.LH;L.nx=L.nw=0;
 /* RX3_FIT=fit keeps the firmware's 16:10 shape: the largest picture that fits, centred, with the spare width (or
    height) left black. Unset or "stretch": the whole panel. */
 {const char*e=getenv("RX3_FIT");
  if(e&&!strcmp(e,"fit")){double s=(double)L.cw/FW_W;if((double)L.ch/FW_H<s)s=(double)L.ch/FW_H;
   int w=(int)(FW_W*s+0.5),h=(int)(FW_H*s+0.5);if(w>L.cw)w=L.cw;if(h>L.ch)h=L.ch;
   L.cx=(L.LW-w)/2;L.cy=(L.LH-h)/2;L.cw=w;L.ch=h;
   /* Spare width of 48 px or more (1024x600: 64): the picture moves to the left edge and the spare width on the
      right becomes the button column, drawn at the panel's own resolution (see "Side column" below). */
   if(L.LW-w>=48){L.cx=0;L.nx=w;L.nw=L.LW-w;}}
  else if(e&&*e&&strcmp(e,"stretch"))fprintf(stderr,"RX3_FIT=%s ignored: use fit or stretch\n",e);}
 L.sx=(double)L.cw/FW_W;L.sy=(double)L.ch/FW_H;
 L.s=L.sx; /* for the start-up log line; sampling uses sx / sy */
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
/* ---- In-frame touch UI (after wilfredilagan/full-touch-ui-xdj-rx3, MIT) ----
   The presenter draws these into its copy of the firmware frame before scaling (so they scale with the picture, in
   the RX3's own flat style), and the touch bridge takes the touches on them instead of passing them to the firmware.
   Geometry in firmware pixels. Which screen is up comes from the frame's own pixels (measured on firmware 1.19):
   - top bar: SOURCE, BROWSE, TAG LIST, PLAYLIST, SEARCH and the MENU gear (as in the side column: held, UTILITY) as icons, in the same place
     on every screen: the right of the header, from just right of the SEARCH screen's search field (ends at x ~775)
     to just left of INFO (x ~1185), over the result count, the AND filter and the recording timers, which the
     buttons cover; the button of the screen that is up has the RX3's selection blue.
   - EJECT: SOURCE screen, under MY SETTINGS MENU, for the highlighted stick; held 2 s like the RX3's USB STOP.
   - POWER OFF: UTILITY screen header; held 3 s, then the Pi shuts down cleanly.
   - VINYL / SLIP / Q: each deck's title bar on the deck screen (below).
   With a side column (layout nw > 0) the top-bar buttons live there instead of in the header. */
enum {SCR_OTHER,SCR_DECK,SCR_BROWSE,SCR_SEARCH,SCR_SOURCE,SCR_UTILITY,SCR_SHORTCUT};
enum {UI_SOURCE,UI_BROWSE,UI_TAGLIST,UI_PLAYLIST,UI_SEARCH,UI_NAV,UI_EJECT=UI_NAV,UI_POWER,UI_MENU,UI_SHORTCUT,UI_ITEMS};
static const int ui_nav_key[UI_NAV]={0x201,0x202,0x203,0x204,0x205};
#define UI_BAR_N 6
static const int ui_bar_item[UI_BAR_N]={UI_SOURCE,UI_BROWSE,UI_TAGLIST,UI_PLAYLIST,UI_SEARCH,UI_MENU};
#define UI_BAR_W 62
#define UI_BAR_H 44
#define UI_BAR_GAP 4
#define UI_BAR_LEFT 784           /* the SEARCH screen's search field ends at ~775 */
#define UI_BAR_RIGHT (UI_BAR_LEFT+UI_BAR_N*UI_BAR_W+(UI_BAR_N-1)*UI_BAR_GAP)   /* 1176; INFO starts at ~1185 */
#define UI_BAR_Y 4                /* to y 48: the browse screens' header ends at ~50, the deck waveform's ticks at ~55 */
/* Status strip (no side column): the bottom rows of the picture, full width, only while something is wrong. */
#define UI_STRIP_H 12
#define UI_STRIP_Y (FW_H-UI_STRIP_H)
#define UI_EJECT_HOLD_MS 2000
#define UI_POWER_HOLD_MS 3000
static const unsigned char *ui_px(const unsigned char *fb,int x,int y){return fb+((size_t)y*FW_W+x)*4;}
static int ui_grey(const unsigned char *p,int v,int tol){return abs(p[0]-v)<=tol&&abs(p[1]-v)<=tol&&abs(p[2]-v)<=tol;}
static int ui_count(const unsigned char *fb,int x0,int y0,int x1,int y1,int white){
 int n=0;for(int y=y0;y<y1;y+=2)for(int x=x0;x<x1;x+=2){const unsigned char *p=ui_px(fb,x,y);
  n+=white?(p[0]>170&&p[1]>170&&p[2]>170):(p[0]<8&&p[1]<8&&p[2]<8);}
 return n;}
/* Deck buttons VINYL / SLIP / Q (after wilfredilagan/full-touch-ui-xdj-rx3, MIT, which has VINYL / SLIP / MT): at
   the right end of each deck's title bar on the deck screen (bar y 584-633, deck 1 x 106-628, deck 2 640 px right).
   A tap holds the deck's own key (JOG MODE, SLIP, QUANTIZE) while the finger is down; the presenter lights a button
   from the firmware's LED for it (ids 3 Vinyl, 11 Slip, 12 Quantize in /tmp/rx3-leds). */
enum {DB_VINYL,DB_SLIP,DB_Q,DB_N};
static const int db_key[DB_N]={0x4104,0x4110,0x410b};
static const int db_led[DB_N]={3,11,12};
static const char *const db_label[DB_N]={"VINYL","SLIP","Q"};
static const int db_w[DB_N]={60,50,40};
#define DB_Y 588
#define DB_H 42
#define DB_GAP 4
#define DB_RIGHT 622
static void deck_button_rect(int deck,int i,int *x,int *y,int *w,int *h){
 int r=DB_RIGHT+640*(deck-1);for(int k=DB_N-1;k>i;k--)r-=db_w[k]+DB_GAP;
 *x=r-db_w[i];*y=DB_Y;*w=db_w[i];*h=DB_H;}
/* The button (DB_*) at a firmware point, and its deck; -1 for none. */
static int deck_button_at(int fx,int fy,int *deck){
 for(int d=1;d<=2;d++)for(int i=0;i<DB_N;i++){int x,y,w,h;deck_button_rect(d,i,&x,&y,&w,&h);
  if(fx>=x&&fx<x+w&&fy>=y&&fy<y+h){*deck=d;return i;}}
 return -1;}
/* The firmware drew deck d's title bar (grey 33 at its top edge, left of the buttons). */
static int deck_bar_here(const unsigned char *fb,int d){
 int x,y,w,h;deck_button_rect(d,DB_VINYL,&x,&y,&w,&h);return fb&&ui_grey(ui_px(fb,x-8,586),33,4)&&ui_grey(ui_px(fb,x+w,629),33,4);}
/* Header at (945,25): the browse screens paint it (24,24,24), the others leave it black. (Not further left: the
   SEARCH screen's result count is centred near x 810 and grows with its digits, and a "3" there read as no header.
   945 sits in the gap between the AND filter icon and the recording timer, x 919..970.) Then: a black search field
   (140..700 x 10..42) makes it SEARCH; the deck (and INFO) screen has its TRACK labels; SOURCE, UTILITY and SHORTCUT
   differ in the header pixel at (50,25) (255 / 148 / 148) and in the size of their white title (measured 119 / 87 /
   147 lit samples; the deck's REMAIN label gives 86, hence the deck test first). */
static int rx3_screen(const unsigned char *fb){
 if(!fb)return SCR_OTHER;
 const unsigned char *h=ui_px(fb,945,25);
 if(ui_grey(h,24,3))return ui_count(fb,140,10,700,42,0)>3000?SCR_SEARCH:SCR_BROWSE;
 if(rx3_deck_screen_visible(fb))return SCR_DECK;
 if(!ui_grey(h,0,6))return SCR_OTHER;
 const unsigned char *t=ui_px(fb,50,25);int title=ui_count(fb,0,8,300,44,1);
 if(ui_grey(t,255,6)&&title>=105&&title<=135)return SCR_SOURCE;
 if(ui_grey(t,149,8)){if(title>=75&&title<=100)return SCR_UTILITY;if(title>=136&&title<=165)return SCR_SHORTCUT;}
 return SCR_OTHER;
}
/* Top-bar button k (its item is ui_bar_item[k]) on a screen; 0 where the bar is not shown. */
static int ui_bar_rect(int screen,int k,int *x,int *y,int *w,int *h){
 if(k<0||k>=UI_BAR_N||screen==SCR_OTHER)return 0;
 *w=UI_BAR_W;*h=UI_BAR_H;*y=UI_BAR_Y;*x=UI_BAR_LEFT+k*(UI_BAR_W+UI_BAR_GAP);return 1;
}
/* The button lit as "this screen is up": the screen's own, or, on the browse screens (where BROWSE, TAG LIST and
   PLAYLIST all land), the last of those three tapped. */
static int ui_nav_active(int screen,int last){
 if(screen==SCR_SOURCE)return UI_SOURCE;
 if(screen==SCR_SEARCH)return UI_SEARCH;
 if(screen==SCR_BROWSE)return last==UI_TAGLIST||last==UI_PLAYLIST?last:UI_BROWSE;
 if(screen==SCR_UTILITY)return UI_MENU;
 if(screen==SCR_SHORTCUT)return UI_SHORTCUT;
 return -1;
}
/* SOURCE screen: device rows of 92 px from y 100; the highlighted one is the selection blue (0,125,231). Returns the
   row (0, 1) or -1. The stick in a row is the row-th present one of usb1, usb2 (present: a label file from
   usb-attach.sh), the order the firmware lists them in. */
static int ui_source_row(const unsigned char *fb){
 if(!fb)return -1;
 for(int r=0;r<2;r++){const unsigned char *p=ui_px(fb,300,145+92*r);if(p[2]<20&&p[1]>100&&p[1]<150&&p[0]>200)return r;}
 return -1;
}
/* USB slot (1, 2) shown in a SOURCE row, from which of <chroot>/tmp/rx3-labels/usb1, usb2 exist; 0 for none. */
static int ui_row_slot(int row){
 if(row<0)return 0;int n=0;
 for(int s=1;s<=2;s++){char p[160];snprintf(p,sizeof p,RX3_ROOT_PATH "/tmp/rx3-labels/usb%d",s);FILE *f=fopen(p,"r");
  if(!f)continue;fclose(f);if(n++==row)return s;}
 return 0;
}
static void ui_eject_rect(int *x,int *y,int *w,int *h){*x=756;*y=604;*w=504;*h=60;}
/* POWER OFF: UTILITY header, left of the top bar. */
static void ui_power_rect(int *x,int *y,int *w,int *h){*w=230;*x=UI_BAR_LEFT-8-*w;*y=UI_BAR_Y;*h=UI_BAR_H;}
/* The in-frame item at a firmware point on a screen (UI_*), or -1. eject_slot: the stick EJECT acts on (0 = none);
   bar: 0 when the side column carries the top-bar buttons instead. */
static int ui_item_at(int screen,int eject_slot,int bar,int fx,int fy){
 int x,y,w,h;
 if(bar)for(int k=0;k<UI_BAR_N;k++)if(ui_bar_rect(screen,k,&x,&y,&w,&h)&&fx>=x&&fx<x+w&&fy>=y&&fy<y+h)return ui_bar_item[k];
 if(screen==SCR_SOURCE&&eject_slot){ui_eject_rect(&x,&y,&w,&h);if(fx>=x&&fx<x+w&&fy>=y&&fy<y+h)return UI_EJECT;}
 if(screen==SCR_UTILITY){ui_power_rect(&x,&y,&w,&h);if(fx>=x&&fx<x+w&&fy>=y&&fy<y+h)return UI_POWER;}
 return -1;
}
/* ---- Side column: where the panel has spare width (layout nw > 0), the buttons stand in a column right of the
   picture, drawn by the presenter at the panel's resolution: the top bar's five plus MENU (held: UTILITY, the
   firmware times it) and SHORTCUT. Same style and selection blue as the in-frame UI. Logical pixels. Under them, a
   shorter slot for the status badge (fb-present.c), empty while all is well; it is always reserved so the buttons
   never move. */
#define UI_COL_N 7
static const int ui_col_item[UI_COL_N]={UI_SOURCE,UI_BROWSE,UI_TAGLIST,UI_PLAYLIST,UI_SEARCH,UI_MENU,UI_SHORTCUT};
/* Button width and height, status slot height and the gap: even spacing, top and bottom included. */
static void ui_col_metrics(const struct layout *L,int *bw,int *bh,int *sh,int *gap){
 *bw=L->nw-14;if(*bw>56)*bw=56;*bh=L->LH*62/600;if(*bh>*bw*5/4+8)*bh=*bw*5/4+8;
 *sh=*bh*2/3;*gap=(L->LH-UI_COL_N**bh-*sh)/(UI_COL_N+2);}
static int ui_col_rect(const struct layout *L,int k,int *x,int *y,int *w,int *h){
 if(!L->nw||k<0||k>=UI_COL_N)return 0;
 int bw,bh,sh,gap;ui_col_metrics(L,&bw,&bh,&sh,&gap);
 *w=bw;*h=bh;*x=L->nx+(L->nw-bw)/2;*y=gap+k*(bh+gap);return 1;}
/* The status badge's slot, under the last button. */
static int ui_col_status_rect(const struct layout *L,int *x,int *y,int *w,int *h){
 if(!L->nw)return 0;
 int bw,bh,sh,gap;ui_col_metrics(L,&bw,&bh,&sh,&gap);
 *w=bw;*h=sh;*x=L->nx+(L->nw-bw)/2;*y=gap+UI_COL_N*(bh+gap);return 1;}
static int ui_col_at(const struct layout *L,int lx,int ly){
 int x,y,w,h;for(int k=0;k<UI_COL_N;k++)if(ui_col_rect(L,k,&x,&y,&w,&h)&&lx>=x&&lx<x+w&&ly>=y&&ly<y+h)return ui_col_item[k];
 return -1;}
/* RX3_ROTATE picks the rotation (0/90/180/270, clockwise); otherwise portrait panels get 90, landscape 0. */
static int rotation_for(int W,int H){const char*e=getenv("RX3_ROTATE");
 if(e&&*e){int r=atoi(e);if(r==0||r==90||r==180||r==270)return r;fprintf(stderr,"RX3_ROTATE=%s ignored: use 0, 90, 180 or 270\n",e);}
 return H>W?90:0;}
/* RX3_FB names the framebuffer to draw on (rx3-env.sh picks the DSI panel when one exists). */
static const char *fb_device(void){const char*e=getenv("RX3_FB");return e&&*e?e:"/dev/fb0";}
#endif
