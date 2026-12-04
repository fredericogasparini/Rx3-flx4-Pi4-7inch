/* test-layout.c -- PC-only checks for handoff/pi-controls.h (layout, touch mapping).
   gcc -O2 -Wall -Wno-misleading-indentation -Wno-unused-function -o /tmp/test-layout pc/test-layout.c -lm && /tmp/test-layout */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../handoff/pi-controls.h"

static int fails;
#define CHECK(c) do{if(!(c)){fprintf(stderr,"%s:%d: FAIL %s\n",__FILE__,__LINE__,#c);fails++;}}while(0)

static struct layout lay(int W,int H,const char *fit){
 if(fit)setenv("RX3_FIT",fit,1);else unsetenv("RX3_FIT");
 return make_layout(W,H,0);
}
static void common(const struct layout *L){
 CHECK(L->cx>=0&&L->cy>=0&&L->cx+L->cw<=L->LW&&L->cy+L->ch<=L->LH);
 for(int i=0;i<NBUTTONS;i++)CHECK(L->btn[i].y+L->btn[i].h<=L->cy);
 CHECK(fabs(L->sx-(double)L->cw/FW_W)<1e-9&&fabs(L->sy-(double)L->ch/FW_H)<1e-9);
}
int main(void){
 /* Her layout stays exactly as it was when RX3_FIT is unset or "stretch". */
 struct layout a=lay(800,480,0);common(&a);
 CHECK(a.cw==788&&a.ch==435&&a.cx==6&&a.cy==42);
 struct layout b=lay(1024,600,"stretch");common(&b);
 CHECK(b.cw==1008&&b.ch==546&&b.cx==8&&b.cy==50);
 /* fit: firmware aspect 1280:800, centred, same height as stretch. */
 struct layout c=lay(1024,600,"fit");common(&c);
 CHECK(c.ch==546&&c.cy==50);
 CHECK(abs(c.cw*800-c.ch*1280)<=1280/2);              /* within half a pixel of 16:10 */
 CHECK(abs((c.LW-c.cx-c.cw)-c.cx)<=1);                 /* centred */
 printf("1024x600 fit: firmware %dx%d at %d,%d, side columns %d / %d px\n",c.cw,c.ch,c.cx,c.cy,c.cx,c.LW-c.cx-c.cw);
 struct layout d=lay(800,480,"fit");common(&d);
 CHECK(abs(d.cw*800-d.ch*1280)<=1280/2);
 struct layout e=lay(1024,600,"bogus");CHECK(e.cw==b.cw&&e.cx==b.cx); /* unknown value: stretch */

 /* power_rect follows the picture on both axes (it used the horizontal scale for y). */
 {int x,y,w,h;power_rect(&b,&x,&y,&w,&h);
  CHECK(abs(y-(b.cy+(int)(RX3_POWER_Y*b.sy)))<=1&&abs(h-(int)(RX3_POWER_H*b.sy))<=1);
  CHECK(abs(x-(b.cx+(int)(RX3_POWER_X*b.sx)))<=1);}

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

 if(fails){fprintf(stderr,"%d check(s) failed\n",fails);return 1;}
 puts("test-layout: ok");return 0;
}
