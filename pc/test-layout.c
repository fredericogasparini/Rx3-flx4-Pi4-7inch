/* test-layout.c -- PC-only checks for handoff/pi-controls.h (layout, touch mapping).
   gcc -O2 -Wall -Wno-misleading-indentation -Wno-unused-function -o /tmp/test-layout pc/test-layout.c -lm && /tmp/test-layout */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../handoff/pi-controls.h"
#include "../handoff/scale-kernel.h"

static int fails;
#define CHECK(c) do{if(!(c)){fprintf(stderr,"%s:%d: FAIL %s\n",__FILE__,__LINE__,#c);fails++;}}while(0)

static struct layout lay(int W,int H,const char *fit){
 if(fit)setenv("RX3_FIT",fit,1);else unsetenv("RX3_FIT");
 return make_layout(W,H,0);
}
static void common(const struct layout *L){
 CHECK(L->cx>=0&&L->cy>=0&&L->cx+L->cw<=L->LW&&L->cy+L->ch<=L->LH);
 CHECK(fabs(L->sx-(double)L->cw/FW_W)<1e-9&&fabs(L->sy-(double)L->ch/FW_H)<1e-9);
}
int main(void){
 /* The picture fills the panel (the buttons are inside it now): stretch = whole panel, fit = 16:10 centred. */
 struct layout a=lay(800,480,0);common(&a);
 CHECK(a.cw==800&&a.ch==480&&a.cx==0&&a.cy==0);
 struct layout b=lay(1024,600,"stretch");common(&b);
 CHECK(b.cw==1024&&b.ch==600&&b.cx==0&&b.cy==0);
 struct layout c=lay(1024,600,"fit");common(&c);
 CHECK(c.cw==960&&c.ch==600&&c.cx==0&&c.cy==0&&c.nx==960&&c.nw==64);       /* picture left, 64 px column right */
 CHECK(a.nw==0&&b.nw==0);
 printf("1024x600 fit: firmware %dx%d at %d,%d, button column %d px\n",c.cw,c.ch,c.cx,c.cy,c.nw);
 struct layout d=lay(800,480,"fit");common(&d);
 CHECK(abs(d.cw*800-d.ch*1280)<=1280/2&&d.nw==0&&d.cx==16);                 /* 32 spare px: centred, no column */
 struct layout e=lay(1024,600,"bogus");CHECK(e.cw==b.cw&&e.cx==b.cx); /* unknown value: stretch */

 /* Side column: seven buttons inside the column, evenly spaced, not overlapping, each hit at its centre. */
 {int x=0,y=0,w=0,h=0,py=-1;
  for(int k=0;k<UI_COL_N;k++){CHECK(ui_col_rect(&c,k,&x,&y,&w,&h));CHECK(x>=c.nx&&x+w<=c.LW&&y>py&&y+h<=c.LH&&w>=40&&h>=40);py=y+h;
   CHECK(ui_col_at(&c,x+w/2,y+h/2)==ui_col_item[k]);}
  printf("button column: %dx%d px buttons\n",w,h);
  CHECK(ui_col_at(&c,100,100)==-1&&!ui_col_rect(&b,0,&x,&y,&w,&h)&&ui_col_at(&b,1000,30)==-1);
  CHECK(ui_nav_active(SCR_UTILITY,-1)==UI_MENU&&ui_nav_active(SCR_SHORTCUT,-1)==UI_SHORTCUT);}
 /* In-frame UI geometry (firmware pixels): the top bar stays in the header strip that the deck screen (REMAIN box to
    x 640, recording timer from 1075) and the browse screens (timer from ~965) leave empty; the SEARCH column under
    the SEARCH tab (ends y 120) and above the keyboard (starts y 518); nothing overlaps; hits find each item. */
 {int x,y,w,h,px=-1;
  for(int i=0;i<UI_NAV;i++){CHECK(ui_nav_rect(SCR_DECK,i,&x,&y,&w,&h));CHECK(x>=650&&x+w<=960&&y>=0&&y+h<=48&&x>px);px=x+w;
   CHECK(ui_item_at(SCR_BROWSE,0,1,x+w/2,y+h/2)==i);}
  printf("top bar: x %d..%d, %d px per button\n",UI_BAR_RIGHT-UI_NAV*UI_BAR_W-(UI_NAV-1)*UI_BAR_GAP,UI_BAR_RIGHT,UI_BAR_W);
  px=-1;for(int i=0;i<UI_NAV;i++){CHECK(ui_nav_rect(SCR_SEARCH,i,&x,&y,&w,&h));CHECK(x>=0&&x+w<=100&&y>=120&&y+h<=518&&y>px);px=y+h;
   CHECK(ui_item_at(SCR_SEARCH,0,1,x+w/2,y+h/2)==i);}
  CHECK(!ui_nav_rect(SCR_OTHER,0,&x,&y,&w,&h)&&ui_item_at(SCR_OTHER,0,1,700,20)==-1);
  ui_eject_rect(&x,&y,&w,&h);CHECK(ui_item_at(SCR_SOURCE,1,1,x+5,y+5)==UI_EJECT&&ui_item_at(SCR_SOURCE,0,1,x+5,y+5)==-1&&ui_item_at(SCR_DECK,1,1,x+5,y+5)==-1);
  ui_power_rect(&x,&y,&w,&h);CHECK(ui_item_at(SCR_UTILITY,0,1,x+5,y+5)==UI_POWER&&ui_item_at(SCR_DECK,0,1,x+5,y+5)==-1);
  {int nx,ny,nw,nh;ui_nav_rect(SCR_UTILITY,UI_NAV-1,&nx,&ny,&nw,&nh);CHECK(nx+nw<=x);}           /* POWER OFF right of the bar */
  CHECK(ui_nav_active(SCR_SOURCE,-1)==UI_SOURCE&&ui_nav_active(SCR_SEARCH,UI_PLAYLIST)==UI_SEARCH&&ui_nav_active(SCR_DECK,UI_BROWSE)==-1);
  CHECK(ui_nav_active(SCR_BROWSE,-1)==UI_BROWSE&&ui_nav_active(SCR_BROWSE,UI_PLAYLIST)==UI_PLAYLIST&&ui_nav_active(SCR_BROWSE,UI_SOURCE)==UI_BROWSE);
  CHECK(rx3_screen(0)==SCR_OTHER&&ui_source_row(0)==-1&&ui_row_slot(-1)==0);}

 /* Touch -> panel: no calibration is the old formula; swap/invert act on panel axes. */
 struct touch_cal none={0,0,0},sw={1,0,0},ix={0,1,0},iy={0,0,1};
 int px,py;
 touch_to_panel(&c,&none,0,0,0,4095,0,4095,&px,&py);CHECK(px==0&&py==0);
 touch_to_panel(&c,&none,4095,4095,0,4095,0,4095,&px,&py);CHECK(px==1023&&py==599);
 touch_to_panel(&c,&none,2048,1024,0,4095,0,4095,&px,&py);CHECK(px==2048*1024/4096&&py==1024*600/4096);
 touch_to_panel(&c,&none,-5,5000,0,4095,0,4095,&px,&py);CHECK(px==0&&py==599);   /* clamped */
 touch_to_panel(&c,&sw,4095,0,0,4095,0,4095,&px,&py);CHECK(px==0&&py==599);      /* raw X drives panel Y */
 touch_to_panel(&c,&ix,0,0,0,4095,0,4095,&px,&py);CHECK(px==1023&&py==0);
 touch_to_panel(&c,&iy,0,0,0,4095,0,4095,&px,&py);CHECK(px==0&&py==599);
 setenv("RX3_TOUCH_SWAP_XY","1",1);setenv("RX3_TOUCH_INVERT_Y","yes",1);unsetenv("RX3_TOUCH_INVERT_X");
 struct touch_cal fe=touch_cal_from_env();CHECK(fe.swap==1&&fe.invx==0&&fe.invy==1);
 setenv("RX3_TOUCH_SWAP_XY","0",1);fe=touch_cal_from_env();CHECK(fe.swap==0);

 /* A touch at the picture's corners reaches the firmware's corners (fit leaves dead side columns). */
 {int fx,fy;
  CHECK(logical_to_firmware(&c,c.cx,c.cy,&fx,&fy)==1&&fx==0&&fy==0);
  CHECK(logical_to_firmware(&c,c.cx+c.cw-1,c.cy+c.ch-1,&fx,&fy)==1&&fx>=1278&&fy>=798);
  CHECK(logical_to_firmware(&c,c.cx-1,c.cy+10,&fx,&fy)==0);}

 /* Deck QUANTIZE slot (under SINGLE): x 12-103, y 728-787 on deck 1, +640 on deck 2. */
 CHECK(deck_quantize_at(12,728)==1&&deck_quantize_at(103,787)==1&&deck_quantize_at(652,760)==2);
 CHECK(deck_quantize_at(11,760)==0&&deck_quantize_at(104,760)==0&&deck_quantize_at(50,727)==0&&deck_quantize_at(50,788)==0);
 CHECK(deck_quantize_at(400,760)==0);
 {int x,y,w,h;deck_quantize_rect(2,&x,&y,&w,&h);CHECK(x==652&&y==728&&w==92&&h==60);}

 /* Detectors on a synthetic firmware frame (BGRX bytes). */
 {unsigned char *fb=calloc((size_t)FW_W*FW_H,4);
  #define PX(x,y,r,g,b) do{unsigned char*p=fb+((size_t)(y)*FW_W+(x))*4;p[0]=b;p[1]=g;p[2]=r;}while(0)
  CHECK(!rx3_deck_screen_visible(fb));
  for(int i=0;i<75;i++){PX(36+i%44,648+i/44,230,230,230);PX(676+i%44,648+i/44,230,230,230);}  /* "TRACK" labels, 75 lit px each */
  CHECK(rx3_deck_screen_visible(fb));
  for(int i=0;i<204-75;i++)PX(36+i%44,650+i/44,230,230,230);                                  /* library: 204/0 */
  CHECK(!rx3_deck_screen_visible(fb));
  memset(fb,0,(size_t)FW_W*FW_H*4);
  CHECK(rx3_deck_quantize_on(fb,1)==0&&rx3_deck_quantize_on(fb,2)==0);
  for(int i=0;i<70;i++)PX(20+i%40,740+i/40,255,69,24);                                       /* deck 1 indicator lit */
  CHECK(rx3_deck_quantize_on(fb,1)==1&&rx3_deck_quantize_on(fb,2)==0);
  for(int i=0;i<10;i++)PX(660+i,740,255,69,24);                                                /* a few stray pixels: still off */
  CHECK(rx3_deck_quantize_on(fb,2)==0);
  CHECK(rx3_deck_quantize_on(0,1)==0&&!rx3_deck_screen_visible(0));
  /* The placeholder may only go on an empty slot: an empty deck shows quantize dimmed (grey), not red-orange. */
  memset(fb,0,(size_t)FW_W*FW_H*4);
  CHECK(rx3_deck_quantize_slot_empty(fb,1)&&rx3_deck_quantize_slot_empty(fb,2));
  for(int i=0;i<60;i++)PX(660+i%40,740+i/40,99,99,99);                                         /* grey "QUANTIZE" */
  CHECK(rx3_deck_quantize_slot_empty(fb,1)&&!rx3_deck_quantize_slot_empty(fb,2)&&!rx3_deck_quantize_on(fb,2));
  for(int i=0;i<70;i++)PX(20+i%40,740+i/40,255,69,24);
  CHECK(!rx3_deck_quantize_slot_empty(fb,1));
  PX(30,780,20,20,20);PX(31,780,20,20,20);memset(fb,0,(size_t)FW_W*FW_H*4);PX(30,780,30,30,30);
  CHECK(rx3_deck_quantize_slot_empty(fb,1));                                                     /* a dark stray pixel is still empty */
  free(fb);}

 /* Scale kernels: every pixel's taps sum to exactly SK_ONE (flat areas stay flat), area alone has no negative
    tap, taps stay inside the source, and the scales in use (1024x600 fit/stretch, her 800x480) all build. */
 {static struct sk_tap t[2000];const int cases[][2]={{874,1280},{546,800},{1008,1280},{788,1280},{435,800},{1920,1280}};
  for(unsigned c=0;c<sizeof cases/sizeof cases[0];c++)for(int sharp=0;sharp<2;sharp++){
   int out=cases[c][0],src=cases[c][1];CHECK(sk_build(t,out,src,sharp)==0);
   for(int k=0;k<out;k++){int sum=0,neg=0;for(int i=0;i<t[k].n;i++){sum+=t[k].w[i];neg|=t[k].w[i]<0;}
    if(sum!=SK_ONE||t[k].start<0||t[k].start+t[k].n>src||(!sharp&&neg)){CHECK(0);fprintf(stderr,"  case %d->%d sharp %d k %d\n",src,out,sharp,k);break;}}}
  CHECK(sk_build(t,300,1280,1)==-1);                                   /* too small a scale: caller falls back */
  /* No firmware column is dropped: every 1-px line reaches some output pixel at >= 1/3 strength (bilinear's two
     taps skip some columns entirely at this scale). */
  sk_build(t,874,1280,0);static int best[1280];
  for(int k=0;k<874;k++)for(int i=0;i<t[k].n;i++)if(t[k].w[i]>best[t[k].start+i])best[t[k].start+i]=t[k].w[i];
  int worst=SK_ONE;for(int x=0;x<1280;x++)if(best[x]<worst)worst=best[x];
  CHECK(worst>=SK_ONE/3);}

 if(fails){fprintf(stderr,"%d check(s) failed\n",fails);return 1;}
 puts("test-layout: ok");return 0;
}
