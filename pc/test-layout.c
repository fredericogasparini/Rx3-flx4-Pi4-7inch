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
 /* In-frame UI geometry (firmware pixels): the top bar (five screens and the MENU gear) sits in the same place on
    every screen, right of the SEARCH screen's search field (ends x ~775) and left of INFO (from x ~1185), in the
    header (browse screens: to y ~50; deck: waveform ticks from y ~55); buttons in order, not overlapping, taller
    than the old 36 px; hits find each item. */
 {int x,y,w,h,px=-1;
  static const int scr[]={SCR_DECK,SCR_BROWSE,SCR_SEARCH,SCR_SOURCE,SCR_UTILITY,SCR_SHORTCUT};
  for(unsigned s=0;s<sizeof scr/sizeof scr[0];s++){px=-1;
   for(int k=0;k<UI_BAR_N;k++){int x0,y0,w0,h0;CHECK(ui_bar_rect(scr[s],k,&x,&y,&w,&h));ui_bar_rect(SCR_DECK,k,&x0,&y0,&w0,&h0);
    CHECK(x==x0&&y==y0&&w==w0&&h==h0);                                                      /* same on every screen */
    CHECK(x>=780&&x+w<=1182&&y>=0&&y+h<=50&&h>36&&w>=44&&x>px);px=x+w;
    CHECK(ui_item_at(scr[s],0,1,x+w/2,y+h/2)==ui_bar_item[k]&&ui_item_at(scr[s],0,1,x,y)==ui_bar_item[k]&&ui_item_at(scr[s],0,1,x+w-1,y+h-1)==ui_bar_item[k]);
    CHECK(ui_item_at(scr[s],0,0,x+w/2,y+h/2)==-1);}}                                        /* side column: not in the picture */
  CHECK(ui_bar_item[UI_BAR_N-1]==UI_MENU);for(int k=0;k<UI_NAV;k++)CHECK(ui_bar_item[k]==k);
  CHECK(ui_item_at(SCR_SEARCH,0,1,775,25)==-1&&ui_item_at(SCR_SEARCH,0,1,500,25)==-1);       /* the search field stays free */
  CHECK(ui_item_at(SCR_BROWSE,0,1,1200,25)==-1&&ui_item_at(SCR_DECK,0,1,900,UI_BAR_Y+UI_BAR_H)==-1);
  printf("top bar: x %d..%d y %d..%d, %dx%d px per button\n",UI_BAR_LEFT,UI_BAR_RIGHT,UI_BAR_Y,UI_BAR_Y+UI_BAR_H,UI_BAR_W,UI_BAR_H);
  CHECK(!ui_bar_rect(SCR_OTHER,0,&x,&y,&w,&h)&&ui_item_at(SCR_OTHER,0,1,UI_BAR_LEFT+5,20)==-1&&!ui_bar_rect(SCR_DECK,UI_BAR_N,&x,&y,&w,&h));
  /* The status strip: the bottom rows of the picture, full width, under everything the UI draws. */
  CHECK(UI_STRIP_Y+UI_STRIP_H==FW_H&&UI_STRIP_H>=8&&UI_STRIP_H<=16&&UI_STRIP_Y>DB_Y+DB_H);
  ui_eject_rect(&x,&y,&w,&h);CHECK(ui_item_at(SCR_SOURCE,1,1,x+5,y+5)==UI_EJECT&&ui_item_at(SCR_SOURCE,0,1,x+5,y+5)==-1&&ui_item_at(SCR_DECK,1,1,x+5,y+5)==-1);
  ui_power_rect(&x,&y,&w,&h);CHECK(ui_item_at(SCR_UTILITY,0,1,x+5,y+5)==UI_POWER&&ui_item_at(SCR_DECK,0,1,x+5,y+5)==-1);
  {int nx,ny,nw,nh;ui_bar_rect(SCR_UTILITY,0,&nx,&ny,&nw,&nh);CHECK(x+w<=nx&&x>=300);}            /* POWER OFF left of the bar */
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

 /* Deck buttons VINYL / SLIP / Q: right end of each title bar (y 584-633, deck 1 ends at 628), in order, inside it. */
 {int x,y,w,h,d=0,px=0;
  for(int dk=1;dk<=2;dk++)for(int i=0;i<DB_N;i++){deck_button_rect(dk,i,&x,&y,&w,&h);
   CHECK(y>=584&&y+h<=634&&x>=106+640*(dk-1)&&x+w<=629+640*(dk-1));if(i)CHECK(x>px);px=x+w;
   CHECK(deck_button_at(x,y,&d)==i&&d==dk&&deck_button_at(x+w-1,y+h-1,&d)==i&&d==dk);}
  deck_button_rect(1,DB_Q,&x,&y,&w,&h);CHECK(x+w==DB_RIGHT);
  CHECK(deck_button_at(300,600,&d)<0&&deck_button_at(600,583,&d)<0&&deck_button_at(600,700,&d)<0);}

 /* Detectors on a synthetic firmware frame (BGRX bytes). */
 {unsigned char *fb=calloc((size_t)FW_W*FW_H,4);
  #define PX(x,y,r,g,b) do{unsigned char*p=fb+((size_t)(y)*FW_W+(x))*4;p[0]=b;p[1]=g;p[2]=r;}while(0)
  CHECK(!rx3_deck_screen_visible(fb));
  for(int i=0;i<75;i++){PX(36+i%44,648+i/44,230,230,230);PX(676+i%44,648+i/44,230,230,230);}  /* "TRACK" labels, 75 lit px each */
  CHECK(rx3_deck_screen_visible(fb));
  for(int i=0;i<204-75;i++)PX(36+i%44,650+i/44,230,230,230);                                  /* library: 204/0 */
  CHECK(!rx3_deck_screen_visible(fb));
  CHECK(!rx3_deck_screen_visible(0));
  /* The deck buttons only go on a drawn title bar. */
  memset(fb,0,(size_t)FW_W*FW_H*4);CHECK(!deck_bar_here(fb,1)&&!deck_bar_here(0,1));
  for(int y=584;y<634;y++)for(int x=106;x<629;x++)PX(x,y,33,32,33);
  CHECK(deck_bar_here(fb,1)&&!deck_bar_here(fb,2));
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
