/* scale-kernel.h -- resampling kernels for the presenter's RX3_FILTER=area / area-sharp (host side).
   Pure: no I/O, no globals; pc/test-layout.c tests it.

   area        each output pixel is the exact average of the firmware pixels it covers (a box filter at the
               output's size): every source pixel counts, so thin lines are kept and text is not pre-blurred.
   area-sharp  area, then a light unsharp step folded into the same taps: kernel = (1+2a)*A[k] - a*A[k-1] -
               a*A[k+1], where A[k] is output pixel k's area kernel. Being one kernel per axis, an output row still
               depends only on a few source rows, so the presenter keeps redrawing changed rows only.

   Weights are fixed point, SK_ONE = 1 << SK_BITS, and each pixel's taps sum to exactly SK_ONE. */
#ifndef RX3_SCALE_KERNEL_H
#define RX3_SCALE_KERNEL_H
#include <math.h>
#define SK_BITS 10
#define SK_ONE (1<<SK_BITS)
#define SK_MAXTAPS 8
#ifndef SK_SHARP_A
#define SK_SHARP_A 0.15
#endif
struct sk_tap {int start,n;int w[SK_MAXTAPS];};
/* Area weights of output pixel k (of out) over src source pixels, as doubles in acc[] indexed from base. */
static void sk_area_add(double *acc,int base,int k,int out,int src,double gain){
 if(k<0)k=0;if(k>out-1)k=out-1;                   /* replicate at the edges */
 double s=(double)src/out,x0=k*s,x1=(k+1)*s;
 for(int x=(int)x0;x<x1&&x<src;x++){double w=fmin(x+1,x1)-fmax(x,x0);if(w>0)acc[x-base]+=gain*w/s;}
}
/* Fill taps[0..out-1]; sharp = 0 for area, 1 for area-sharp. Returns 0, or -1 if a kernel needs more than
   SK_MAXTAPS taps (scales below ~0.5). */
static int sk_build(struct sk_tap *taps,int out,int src,int sharp){
 double s=(double)src/out,a=sharp?SK_SHARP_A:0;
 for(int k=0;k<out;k++){
  int lo=(int)floor((k-(sharp?1:0))*s),hi=(int)ceil((k+1+(sharp?1:0))*s);
  if(lo<0)lo=0;if(hi>src)hi=src;
  double acc[64]={0};if(hi-lo>64)return -1;
  sk_area_add(acc,lo,k,out,src,1+2*a);
  if(sharp){sk_area_add(acc,lo,k-1,out,src,-a);sk_area_add(acc,lo,k+1,out,src,-a);}
  int first=-1,last=-1;for(int i=0;i<hi-lo;i++)if(fabs(acc[i])>1e-9){if(first<0)first=i;last=i;}
  if(first<0){first=last=0;acc[0]=1;}
  int n=last-first+1;if(n>SK_MAXTAPS)return -1;
  struct sk_tap *t=&taps[k];t->start=lo+first;t->n=n;int sum=0,big=0;
  for(int i=0;i<n;i++){t->w[i]=(int)lround(acc[first+i]*SK_ONE);sum+=t->w[i];if(t->w[i]>t->w[big])big=i;}
  t->w[big]+=SK_ONE-sum;                           /* exact unity gain: flat areas stay exactly flat */
 }
 return 0;
}
#endif
