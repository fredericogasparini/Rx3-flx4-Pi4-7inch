/* RX3 v1.19 control shim, preloaded into the player (rbp-pi): feeds the records written to the chroot's
   /dev/rx3-control FIFO (struct command, by controller-bridge.py, rx3-touch-bridge and rx3-control.py) into the
   firmware's own message-queued key entry, sets the mixer up, and publishes the panel LED table to /tmp/rx3-leds.
   Besides the firmware's key ids, a few keys are handled here:
     0xFFFC  leave cue standby on deck <channel> (before a jog or loop move on a paused deck)
     0xFFFE  start-up done: apply RX3_QUANTIZE to both decks
     0xFFFF  dump engine state to /tmp/rx3-query.txt */
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>
#include <string.h>
extern int close(int);
extern char *program_invocation_short_name;
extern int pthread_create(unsigned long*,const void*,void *(*)(void*),void*);
struct command {int key,operation,channel,value;float analog;int extra;};
/* RX3 v1.19: mirror Beat Jump's cue-standby exit without seeking.
   Only explicit FLX4 jog/loop commands request this transition. */
static void leave_cue_standby(int channel) {
 if(channel < 1 || channel > 2)return;
 void *engine=*(void **)0x011492d8;
 void *play_engine=*(void **)0x011497d0;
 if(!engine || !play_engine)return;
 int deck=channel-1;
 _Bool (*loaded)(void*,int)=(void*)0x4518c;
 _Bool (*playing)(void*,int)=(void*)0x45984;
 int (*set_to_back_cue)(void*,_Bool)=(void*)0x65618;
 if(!loaded(engine,deck) || playing(engine,deck))return;
 void **players=*(void ***)((char *)play_engine+12);
 void **end=*(void ***)((char *)play_engine+16);
 if(!players || end-players<=deck || !players[deck])return;
 char *player=players[deck];
 if(*(volatile unsigned char *)(player+0xed4) &&
    *(volatile int *)(player+0xed8)==0)
  set_to_back_cue(player,0);
}

/* State query (key 0xFFFF on the control FIFO): dump engine state via the firmware's own DjEngineIF getters to /tmp/rx3-query.txt. */
static char *putnum(char *p,long v){char t[16];int n=0;if(v<0){*p++='-';v=-v;}do{t[n++]='0'+v%10;v/=10;}while(v);while(n)*p++=t[--n];return p;}
static char *putf(char *p,float f){long m=(long)(f*1000+(f<0?-0.5f:0.5f));p=putnum(p,m/1000);*p++='.';long r=m<0?-m%1000:m%1000;*p++='0'+r/100;*p++='0'+(r/10)%10;*p++='0'+r%10;return p;}
static void query_state(void){
 int (*route)(void*,int)=(void*)0x50708,(*xfa)(void*,int)=(void*)0x4ccc4,(*cfxt)(void*,int)=(void*)0x4e37c,(*playing)(void*,int)=(void*)0x45984,(*realmix)(void*)=(void*)0x4e7f8;
 float (*fader)(void*,int)=(void*)0x4c744,(*trim)(void*,int)=(void*)0x4c51c,(*cfxc)(void*,int)=(void*)0x4e4e4,(*tempo)(void*,int)=(void*)0x45f24;
 void *eng=*(void **)0x011492d8;if(!eng)return;   /* DjEngineIF singleton (same one allinone_debug::mixeron uses) */
 char buf[1024],*p=buf;
 for(int i=0;i<2;i++){const char *l="input";while(*l)*p++=*l++;*p++='0'+i;const char *k=" route=";while(*k)*p++=*k++;p=putnum(p,route(eng,i));k=" xfassign=";while(*k)*p++=*k++;p=putnum(p,xfa(eng,i));k=" fader=";while(*k)*p++=*k++;p=putf(p,fader(eng,i));k=" trim=";while(*k)*p++=*k++;p=putf(p,trim(eng,i));k=" cfxtype=";while(*k)*p++=*k++;p=putnum(p,cfxt(eng,i));k=" cfxcolor=";while(*k)*p++=*k++;p=putf(p,cfxc(eng,i));*p++='\n';}
 for(int i=0;i<2;i++){const char *l="player";while(*l)*p++=*l++;*p++='0'+i;const char *k=" playing=";while(*k)*p++=*k++;p=putnum(p,playing(eng,i));k=" tempo=";while(*k)*p++=*k++;p=putf(p,tempo(eng,i));*p++='\n';}
 const char *k="realmixer=";while(*k)*p++=*k++;p=putnum(p,realmix(eng));*p++='\n';
 /* Loops: looping, loop in/out adjust mode, and the adjust time in ms (the length of the loop being adjusted). */
 {int (*looping)(void*,int)=(void*)0x482e4,(*outadj)(void*,int)=(void*)0x493c8,(*inadj)(void*,int)=(void*)0x49318;
  long (*adjtime)(void*,int)=(void*)0x49528;
  for(int i=0;i<2;i++){
   const char *l="loop";while(*l)*p++=*l++;*p++='0'+i;
   l=" looping=";while(*l)*p++=*l++;p=putnum(p,looping(eng,i)&255);
   l=" inadj=";while(*l)*p++=*l++;p=putnum(p,inadj(eng,i)&255);
   l=" outadj=";while(*l)*p++=*l++;p=putnum(p,outadj(eng,i)&255);
   l=" adjtime=";while(*l)*p++=*l++;p=putnum(p,adjtime(eng,i));*p++='\n';}}
 int fd=open("/tmp/rx3-query.txt",01|0100|01000,0644);if(fd>=0){write(fd,buf,p-buf);close(fd);}
}
/* ---- Panel LEDs ----
   On the real unit the firmware drives its button lights through panel microcontrollers on SPI; here nothing answers,
   so it never sends them. The state is still computed: every 20 ms ui::PanelComController::timerCallback (UiMain)
   rebuilds the uif::LedStat held at LedManager+48. Find that LedManager once (through the PanelComController, by its
   vtable) and publish the LEDs to /tmp/rx3-leds for the controller bridge.
   LedStat: +4 u16 used, +8 Led[44 bytes], +12 u16 ids, +14 u16 per-id slots (one per deck), +16 u16 index[id*slots+deck-1]
   (0 = unlit, else 1-based Led). Led: +16 state (1 lit, 2 blinking), +20 brightness (0 full, 1 dim), +28 blink period
   in ms, +40..42 RGB. Published per id and deck, 8 bytes: present, state, brightness, r, g, b, period lo, hi.
   After the table: the two mixer channels' levels as int32 (djengine::DjEngineIF::getInputChLevelMono, the value
   ui::Mixer::MonoLvMeter turns into the RX3's channel meter), for the controller's VU meters; then, per deck, a u32
   count of finished loads (put_loads), so the bridge can play the controller's "track loaded" pad animation. */
extern int sscanf(const char*,const char*,...);
#define VT_PANELCOM (0x4cfb08+8)
#define VT_LEDMGR (0x4d5e60+8)
static struct {unsigned lo,hi,rwp;} regions[1024];static int nregions,scanned,hits;
static int readable(unsigned a,unsigned len){for(int i=0;i<nregions;i++)if(a>=regions[i].lo&&a+len<=regions[i].hi)return 1;return 0;}
static int plausible_mgr(unsigned m){
 if(m&3||!readable(m,128)||*(const unsigned*)m!=VT_LEDMGR)return 0;const unsigned char *st=(const unsigned char*)m+48;
 unsigned ids=*(const unsigned short*)(st+12),slots=*(const unsigned short*)(st+14),leds=*(const unsigned*)(st+8),idx=*(const unsigned*)(st+16);
 return ids>0&&ids<=256&&slots>=1&&slots<=4&&readable(leds,44)&&readable(idx,ids*slots*2);}
/* Readable mappings from /hostproc/self/maps; the PanelComController lives on the heap and holds its LedManager at +88. */
static const unsigned char *find_led_manager(void){
 static char buf[131072];int fd=open("/hostproc/self/maps",O_RDONLY);if(fd<0)return 0;   /* the chroot's /proc is the firmware's fake one; mount-rx3.sh mounts a real one here */
 int n=0,r;while(n<(int)sizeof(buf)-1&&(r=read(fd,buf+n,sizeof(buf)-1-n))>0)n+=r;close(fd);buf[n]=0;
 nregions=0;
 for(char *line=buf;*line&&nregions<1024;){unsigned lo,hi;char perm[5];
  if(sscanf(line,"%x-%x %4s",&lo,&hi,perm)==3&&perm[0]=='r'){regions[nregions].lo=lo;regions[nregions].hi=hi;regions[nregions].rwp=perm[1]=='w'&&perm[3]=='p';nregions++;}
  char *nl=strchr(line,'\n');if(!nl)break;line=nl+1;}
 scanned=hits=0;
 for(int i=0;i<nregions;i++){if(!regions[i].rwp||regions[i].hi-regions[i].lo>(256u<<20))continue;scanned++;
  for(const unsigned *w=(const unsigned*)regions[i].lo;w<(const unsigned*)regions[i].hi;w++)
   if(*w==VT_PANELCOM&&readable((unsigned)w,92)){unsigned m=w[22];hits++;if(plausible_mgr(m))return (const unsigned char*)m;}}
 return 0;
}
#define LED_IDS 64
static void snapshot_leds(const unsigned char *mgr,unsigned char *out){
 const unsigned char *st=mgr+48;unsigned ids=*(const unsigned short*)(st+12),slots=*(const unsigned short*)(st+14);
 const unsigned char *leds=*(const unsigned char*const*)(st+8);const unsigned short *idx=*(const unsigned short*const*)(st+16);
 for(unsigned id=0;id<LED_IDS;id++)for(unsigned d=0;d<2;d++){unsigned char *o=out+16+(id*2+d)*8;
  unsigned e=id<ids&&d<slots?idx[id*slots+d]:0;
  if(!e){for(int k=0;k<8;k++)o[k]=0;continue;}
  const unsigned char *L=leds+44*(e-1);unsigned per=*(const unsigned*)(L+28);
  o[0]=1;o[1]=L[16];o[2]=L[20];o[3]=L[40];o[4]=L[41];o[5]=L[42];o[6]=per&255;o[7]=(per>>8)&255;}
}
static void put_levels(unsigned char *o){
 long (*level)(void*,int)=(void*)0x50170;   /* DjEngineIF::getInputChLevelMono(EnMixerInput); uses the global engine */
 if(!*(void *volatile *)0x011493c0){for(int k=0;k<8;k++)o[k]=0;return;}
 for(int ch=0;ch<2;ch++){long v=level(0,ch);for(int k=0;k<4;k++)o[ch*4+k]=(unsigned long)v>>(8*k);}
}
/* Loads finished per deck: the deck turns "loaded and not loading" (DjEngineIF::isLoaded 0x4518c, isLoading 0x4523c).
   Loading another track over one goes through "loading", so it counts too. Only once the PlayEngine exists
   (0x011497d0): before that the getters would create it from this thread. */
static void put_loads(unsigned char *o){
 static unsigned count[2];static char ready_before[2];
 if(*(void *volatile *)0x011497d0){
  int (*loaded)(void*,int)=(void*)0x4518c,(*loading)(void*,int)=(void*)0x4523c;void *eng=*(void**)0x011492d8;
  for(int ch=0;ch<2;ch++){char ready=loaded(eng,ch)&&!loading(eng,ch);if(ready&&!ready_before[ch])count[ch]++;ready_before[ch]=ready;}
 }
 for(int ch=0;ch<2;ch++)for(int k=0;k<4;k++)o[ch*4+k]=count[ch]>>(8*k);
}
/* The firmware's audio thread writes its outputs continuously. Once (2026-10-02) it was found spinning in a SIGSEGV
   loop in playengine::BeatSync::checkPrecision (null+0x24), its handler returning to the faulting instruction, and
   all audio stopped for good; the trigger is unknown. Say so in the player log when the writes stop, and write
   "stopped" / "ok" to /tmp/rx3-audio for the presenter's status badge. */
extern long long rx3_last_audio_write;extern long long rx3_now_us(void);
static void watch_audio(void){
 static int stalled;long long last=rx3_last_audio_write;if(!last)return;
 int now_stalled=rx3_now_us()-last>3000000;
 if(now_stalled&&!stalled){const char m[]="RX3 audio: the firmware's audio thread has stopped writing for 3 s (crash loop?); restart the player\n";write(2,m,sizeof(m)-1);}
 if(!now_stalled&&stalled){const char m[]="RX3 audio: the firmware's audio thread is writing again\n";write(2,m,sizeof(m)-1);}
 if(now_stalled!=stalled){int fd=open("/tmp/rx3-audio",O_WRONLY|O_CREAT|O_TRUNC,0644);
  if(fd>=0){if(now_stalled)write(fd,"stopped\n",8);else write(fd,"ok\n",3);close(fd);}}
 stalled=now_stalled;
}
static void put_dec(char *m,int *k,unsigned v,int hex){char d[12];int q=0;do{d[q++]="0123456789abcdef"[v%(hex?16:10)];v/=hex?16:10;}while(v);while(q)m[(*k)++]=d[--q];}
static void *led_thread(void *unused){
 const unsigned char *mgr=0;int tries;
 for(tries=0;!mgr;tries++){sleep(2);mgr=find_led_manager();if(tries==30&&!mgr){char m[96];int k=0;const char *t="RX3 LEDs: LedManager not found (maps ";while(*t)m[k++]=*t++;
   unsigned v[3]={nregions,scanned,hits};for(int j=0;j<3;j++){char d[12];int q=0;unsigned x=v[j];do{d[q++]='0'+x%10;x/=10;}while(x);while(q)m[k++]=d[--q];m[k++]=j<2?'/':')';}
   m[k++]='\n';write(2,m,k);return 0;}}
 {/* Which LedManager, after how many scans: a wrong pick (a stale copy on the heap) would show as a table that never
     changes, so the address and the counts are worth having in the log. */
  char m[160];int k=0;const char *t="RX3 LEDs: publishing the panel LEDs to /tmp/rx3-leds (LedManager 0x";while(*t)m[k++]=*t++;
  put_dec(m,&k,(unsigned)(uintptr_t)mgr,1);t=", scan ";while(*t)m[k++]=*t++;put_dec(m,&k,tries,0);
  t=", maps ";while(*t)m[k++]=*t++;put_dec(m,&k,nregions,0);m[k++]='/';put_dec(m,&k,scanned,0);m[k++]='/';put_dec(m,&k,hits,0);
  m[k++]=')';m[k++]='\n';write(2,m,k);}
 int fd=open("/tmp/rx3-leds",O_WRONLY|O_CREAT|O_TRUNC,0644);if(fd<0)return 0;
 static unsigned char a[16+LED_IDS*2*8+16],b[sizeof(a)],last[sizeof(a)];unsigned seq=0;
 a[0]='R';a[1]='X';a[2]='L';a[3]='1';a[8]=LED_IDS;
 for(;;){
  usleep(20000);watch_audio();
  /* The firmware clears and refills the table every 20 ms; publish only a state seen twice in a row. */
  snapshot_leds(mgr,a+0);usleep(1500);for(int k=0;k<16;k++)b[k]=a[k];snapshot_leds(mgr,b);
  if(memcmp(a+16,b+16,LED_IDS*2*8))continue;
  put_levels(a+16+LED_IDS*2*8);put_loads(a+16+LED_IDS*2*8+8);
  if(!memcmp(a+16,last+16,sizeof(a)-16))continue;
  seq++;a[4]=seq;a[5]=seq>>8;a[6]=seq>>16;a[7]=seq>>24;pwrite(fd,a,sizeof(a),0);for(unsigned k=0;k<sizeof(a);k++)last[k]=a[k];
 }
 return 0;
}
static void *setup_thread(void *unused){
 /* The crossfader is left as the firmware starts it: THRU, as with the CROSS FADER CURVE panel switch on THRU. The
    controller bridge sends that switch (key 0x6018), which sets the curve and assigns CH1=A, CH2=B. */
 while(!*(void *volatile *)0x011493c0)sleep(1);
 /* Player-to-mixer routing normally follows the INPUT SELECT panel switches; without them both mixer inputs end up fed by
    player 1. Route player 1 -> CH1 and player 2 -> CH2 (djengine::DjEngineIF::setRoute(EnPlayerChannel,EnMixerInput)). */
 sleep(5);
 void (*route)(void*,int,int)=(void*)0x50598;
 route(0,0,0);route(0,1,1);
 const char routed[]="RX3 mixer routing: player1->CH1, player2->CH2\n";write(2,routed,sizeof(routed)-1);
 const char *(*keyname)(void*)=(void*)0x37cde4;
 int names=open("/tmp/rx3-keycodes.txt",O_WRONLY|O_CREAT|O_TRUNC,0644);
 if(names>=0){
  uint32_t key[16]={0};const char *last=0;
  for(unsigned i=0;i<0x9000;i++){
   key[2]=i;const char *name=keyname(key);
   if(name&&name!=last){char hex[6];for(int j=0;j<4;j++)hex[j]="0123456789abcdef"[(i>>(12-j*4))&15];hex[4]=' ';hex[5]=0;write(names,hex,5);write(names,name,strlen(name));write(names,"\n",1);last=name;}
  }
  close(names);
 }
 return 0;
}
/* Start-up quantize (rx3-start.sh sends key 0xFFFE once the sticks are attached, since a stick's MY SETTINGS can set
   it per deck): RX3_QUANTIZE=on|off sets both decks; anything else leaves them alone. UiSetQuantizeOnOff(deck index,
   on) hands the change to the UI thread as a message, so calling it from here is safe. */
extern char *getenv(const char*);
static void apply_quantize(void){
 const char *q=getenv("RX3_QUANTIZE");if(!q)return;
 int on=!strcmp(q,"on");if(!on&&strcmp(q,"off"))return;
 void (*set)(int,int)=(void*)0xfe184;set(0,on);set(1,on);
 const char m1[]="RX3 quantize: both decks on\n",m0[]="RX3 quantize: both decks off\n";
 if(on)write(2,m1,sizeof(m1)-1);else write(2,m0,sizeof(m0)-1);
}
static void *control_thread(void *unused){
 sleep(3);
 int fd=open("/dev/rx3-control",O_RDWR);
 if(fd<0)return 0;
 void *manager=0;
 while(!manager){void *root=*(void *volatile *)0x026867c0;if(root)manager=*(void **)((char*)root+0x64);if(!manager)sleep(1);}
 /* The two physical panel CPUs normally release this startup input gate. */
 ((void (*)(void*,int))0x37c8d8)(manager,3);
 void (*sendkey)(void*,int,int,int,long,float,long)=(void*)0x37ad64;
 for(int ch=1;ch<=2;ch++){
  const int keys[]={0x5019,0x501a,0x501b,0x501c,0x509d,0x501e};
  for(int i=0;i<6;i++)sendkey(manager,keys[i],4,ch,0,i==5?1.f:.5f,0);
 }
 sendkey(manager,0x6017,4,0,0,.5f,0);
 sendkey(manager,0x4403,4,0,0,.6f,0);
 sendkey(manager,0x4406,4,0,0,.5f,0);
 sendkey(manager,0x4405,4,0,0,0.f,0);
 sendkey(manager,0x5020,0,1,0,0.f,0);
 sendkey(manager,0x5020,2,1,0,0.f,0);
 /* Mixer setup and the key-name dump wait for the engine and take several seconds; do them on their own thread so
    the screen accepts SOURCE/BROWSE/touch as soon as it is drawn. Presses made before then queue in the FIFO. */
 unsigned long setup;pthread_create(&setup,0,setup_thread,0);
 unsigned long leds;pthread_create(&leds,0,led_thread,0);
 const char ready[]="RX3 control adapter ready\n";write(2,ready,sizeof(ready)-1);
 struct command c;unsigned have=0;
 for(;;){int n=read(fd,(char*)&c+have,sizeof(c)-have);if(n<=0){sleep(1);continue;}have+=n;if(have<sizeof(c))continue;have=0;
  if(c.key==0xFFFC){leave_cue_standby(c.channel);continue;}
  if(c.key==0xFFFF){query_state();continue;}
  if(c.key==0xFFFE){apply_quantize();continue;}
  if(c.key<0||c.key>65535||c.operation<0||c.operation>15||c.channel<0||c.channel>2)continue;
  sendkey(manager,c.key,c.operation,c.channel,c.value,c.analog,c.extra);
 }
 return 0;
}
/* ---- Search without accents (the idea and the hook point are Tratosca/rx3-toolkit's search-latin module) ----
   The firmware's SEARCH compares the query with each title after passing both through shape(dst, src, n) at
   0x1644fc (callers IsMatchSearchTarget and IsMatchSearchTargetNarrowDown): it copies at most n UTF-16 units up to a
   NUL, turns a-z into A-Z and returns how many it copied. Only ASCII, so "é" never matches "E", and the on-screen
   keyboard has no accents: a title with one could only be found by the letters around it. shape_folded() does the
   same and also folds the Latin-1 letters (U+00C0..U+00FF) and Ÿ to their plain capital, one unit for one, so
   typing NINO finds NIÑO and CAFE finds Café. Installed at start-up as a jump at the function's entry, only when
   its first two instructions are the expected ones. RX3_SEARCH_LATIN=0 leaves the firmware's own. */
static const char latin1_fold[65]=          /* U+00C0..U+00FF; '.' = leave as it is (the multiply and divide signs) */
 "AAAAAAACEEEEIIIIDNOOOOO.OUUUUYTS"
 "AAAAAAACEEEEIIIIDNOOOOO.OUUUUYTY";
static int shape_folded(uint16_t *dst,const uint16_t *src,unsigned n){
 if(!dst||!src)return 0;
 unsigned i;for(i=0;i<n;i++){unsigned c=src[i];if(!c)break;
  if(c>='a'&&c<='z')c-=32;else if(c>=0xc0&&c<=0xff&&latin1_fold[c-0xc0]!='.')c=(unsigned char)latin1_fold[c-0xc0];else if(c==0x178)c='Y';
  dst[i]=(uint16_t)c;}
 return (int)i;}
extern int mprotect(void*,unsigned long,int);
static void install_search_fold(void){
 const char *e=getenv("RX3_SEARCH_LATIN");if(e&&*e=='0')return;
 volatile unsigned *f=(volatile unsigned*)0x1644fc;
 if(f[0]!=0xe24dd018u||f[1]!=0xe58d000cu){const char m[]="RX3 search: shape() is not the expected v1.19 code; accents stay as they are\n";write(2,m,sizeof(m)-1);return;}
 void *page=(void*)0x164000;
 if(mprotect(page,0x1000,7)){const char m[]="RX3 search: cannot write the player's code; accents stay as they are\n";write(2,m,sizeof(m)-1);return;}
 f[1]=(unsigned)(uintptr_t)shape_folded;f[0]=0xe51ff004u;   /* ldr pc, [pc, #-4]: jump to the address that follows */
 mprotect(page,0x1000,5);
 register long r0 asm("r0")=0x1644fc;register long r1 asm("r1")=0x164504;register long r2 asm("r2")=0;register long r7 asm("r7")=0xf0002;
 asm volatile("svc 0":"+r"(r0):"r"(r1),"r"(r2),"r"(r7):"memory");   /* cacheflush */
 const char m[]="RX3 search: accents are ignored (NINO finds NIÑO)\n";write(2,m,sizeof(m)-1);
}
/* ---- Tempo fader in whole BPM ----
   The fader reaches the engine only through DjEngineIF::setTempoSlider(channel, s) at 0x45e6c (one caller,
   PlayerInnards::onKey_TempoSlider), s from -1 to +1. Tempo::setSliderPosition turns s into the tempo in 0.01 %
   steps as trunc(s * A * C * 100) * B, with {A, B, C} from Tempo::STEP_TBL_ at 0x41c8b0 for the deck's range:
   ±6 % {6, 2, 0.5} = 0.02 % steps, ±10 % {10, 5, 0.2} and ±16 % {16, 5, 0.2} = 0.05 %, WIDE {100, 50, 0.02} = 0.5 %.
   The screen shows (BPM x 100 + 5) / 10, i.e. rounded to 0.1 BPM. set_tempo_whole() takes the BPM the fader asks
   for, rounds it to a whole BPM inside the range, and passes the s of the firmware step nearest to it: at 124 BPM a
   step is 0.025 BPM (±6 %) or 0.06 BPM (±10/16 %), so the screen reads 125.0, 126.0...; in WIDE a step is 0.6 BPM, so
   it is the nearest one. The track's own BPM comes from DjEngineIF::getPlayerBpm(ch, false) at 0x4aca0, in 0.01 BPM
   (true gives the playing BPM; -1 = no beat grid: then the fader works as before). It then calls PlayEngine::setTempoSlider (0x5dd70) on the engine at 0x011497d0, which
   is what the replaced function does once the engine exists. RX3_TEMPO_WHOLE_BPM=0 keeps the firmware's steps. */
struct tempo_step{int a,b;double c;};
static int round_int(double x){return x>=0?(int)(x+.5):-(int)(-x+.5);}
/* The fader position s for the whole BPM nearest to the one s asks for, base = the track's BPM. */
static float whole_bpm_slider(float s,double base,const struct tempo_step *st){
 double q=st->a*st->c*100,step=st->b/10000.0;   /* q: fader units per firmware step, step: one step as a fraction */
 int kmax=(int)(q+1e-6),k=(int)(s*q);
 int n=round_int(base*(1+k*step));
 double hi=base*(1+kmax*step),lo=base*(1-kmax*step);
 if(n>hi)n=(int)hi;
 if(n<lo){n=(int)lo;if(n<lo)n++;}
 k=round_int((n/base-1)/step);
 if(k>kmax)k=kmax;
 if(k<-kmax)k=-kmax;
 return k==kmax?1.f:k==-kmax?-1.f:k?(float)((k+(k>0?.5:-.5))/q):0.f;   /* mid-step, so trunc() lands on k */
}
static int set_tempo_whole(void *engine_if,int ch,float s){
 char *pe=*(char**)0x011497d0;if(!pe)return 0;   /* PlayEngine: created at start-up, long before a fader move */
 char **players=*(char***)(pe+12),**end=*(char***)(pe+16);
 if((ch==0||ch==1)&&ch<end-players&&players[ch]){
  int orig=((int(*)(void*,int,int))0x4aca0)(engine_if,ch,0);   /* DjEngineIF::getPlayerBpm(ch, false) */
  char *t=*(char**)(players[ch]+0xe94);           /* Player -> Tempo */
  int r=*(int*)(t+8);                             /* range, raised to the range limit as setSliderPosition does */
  if(t[36]&&!t[37]&&r<*(int*)(t+40))r=*(int*)(t+40);
  if(orig>0&&orig<100000&&r>=0&&r<4)s=whole_bpm_slider(s,orig/100.0,(const struct tempo_step*)0x41c8b0+r);
 }
 return ((int(*)(void*,int,float))0x5dd70)(pe,ch,s);
}
static void install_tempo_whole(void){
 const char *e=getenv("RX3_TEMPO_WHOLE_BPM");if(e&&*e=='0')return;
 volatile unsigned *f=(volatile unsigned*)0x45e6c;
 if(f[0]!=0xe92d41f0u||f[1]!=0xe1a05001u){const char m[]="RX3 tempo: setTempoSlider is not the expected v1.19 code; the fader keeps its fine steps\n";write(2,m,sizeof(m)-1);return;}
 void *page=(void*)0x45000;
 if(mprotect(page,0x1000,7)){const char m[]="RX3 tempo: cannot write the player's code; the fader keeps its fine steps\n";write(2,m,sizeof(m)-1);return;}
 f[1]=(unsigned)(uintptr_t)set_tempo_whole;f[0]=0xe51ff004u;   /* ldr pc, [pc, #-4] */
 mprotect(page,0x1000,5);
 register long r0 asm("r0")=0x45e6c;register long r1 asm("r1")=0x45e74;register long r2 asm("r2")=0;register long r7 asm("r7")=0xf0002;
 asm volatile("svc 0":"+r"(r0):"r"(r1),"r"(r2),"r"(r7):"memory");   /* cacheflush */
 const char m[]="RX3 tempo: the tempo fader moves in whole BPM\n";write(2,m,sizeof(m)-1);
}
/* Deck title scrolling (after wilfredilagan/full-touch-ui-xdj-rx3, MIT; rbp 1.19 and 1.20 differ in 3 bytes, so its
   addresses hold here). The firmware draws each deck's title with a text object (deck 1 id 0x997, deck 2 0x9f0;
   vtable 0x4c804c; words 6 / 7 = x1|y1<<16, x2|y2<<16 relative to the deck info window at x 10 / 650; word 13 = the
   UTF-16 text) and cuts long titles off. Here, while the deck is playing, a long title slides left until its end
   sits just before the presenter's VINYL button, pauses, and slides back: this thread moves the object's x1 and asks
   the firmware to redraw the title's group (id + 2: background, text, note icon), so the firmware draws the text in
   its own font. x2 is moved left to clip before VINYL. The text then runs under the note icon (x 106-144 of the
   title row): rx3_title_frame(), at the end of every frame, puts back a copy of that strip taken while the title was
   at rest, and the DECK box group is redrawn over text that slid that far. Only while the deck plays, so a paused
   screen keeps the shim's idle pacing (a moving title changes more than BUSY_ROWS rows). RX3_TITLE_SCROLL=0 turns it
   off. Every object is checked (vtable, id, rect) before it is touched; anything unexpected stops the scroll. */
#define TS_VFT 0x004c804cu
#define TS_X1 135                      /* the firmware's x1 / x2 (relative to the window) */
#define TS_X2 599
#define TS_X2_NEW 450                  /* abs 460 / 1100: VINYL starts at 464 / 1104 (pi-controls.h DB_*) */
#define TS_ENDPAD 4                    /* the text's end stops this far before x2 */
#define TS_ROW_Y 585                   /* title row, y 585-633 */
#define TS_ROW_H 49
#define TS_PATCH_X 96                  /* relative: the note icon strip, abs x 106-144 */
#define TS_PATCH_W 39
#define TS_STEP 2                      /* px per tick */
#define TS_TICK_MS 40
#define TS_PAUSE_MS 2000
#define UI_BROWSE_MODE (*(volatile int *)0x0326f8b8)   /* uiBrowse: 1 deck screen, 2 countdown panel, 5 INFO */
#define WS_BROWSER_VFT 0x004c8290u
static void *(*const ts_get_mgr)(void)=(void*)0x001d0a30;          /* Get_NS_ComponentManager */
static uint32_t *(*const ts_active)(void*)=(void*)0x001cc510;      /* NS_ComponentManager_GetActiveWinscape */
static uint32_t *(*const ts_get_obj)(void*,int)=(void*)0x0018dae8; /* ui_com_draw_GetObjectByID */
static void (*const ts_refresh_obj)(void*,int)=(void*)0x0018e1a0;  /* ui_com_draw_RefreshObject */
static int (*const ts_str_width)(int,const uint16_t*,int)=(void*)0x0018e640;   /* ui_com_draw_GetStrWidthHelper */
static int (*const ts_is_playing)(void*,int)=(void*)0x00045984;    /* DjEngineIF::isPlaying (uses the global engine) */
static const int ts_id[2]={0x997,0x9f0},ts_win_x[2]={10,650},ts_deckbox[2]={0x9af,0xa08};
enum {TS_IDLE,TS_LEFT,TS_PAUSE_END,TS_RIGHT};
static struct {volatile int offset,state,width,need_measure,patch_ok;const uint16_t *volatile str;volatile long long t;uint32_t hash;
 unsigned char patch[TS_PATCH_W*TS_ROW_H*4];} ts[2];
static volatile int ts_on;
static long long ts_ms(void){return rx3_now_us()/1000;}
static int ts_deck_screen(void){int m=UI_BROWSE_MODE;return m==1||m==2||m==5;}
static uint32_t *ts_object(int d){
 void *mgr=ts_get_mgr();uint32_t *ws=mgr?ts_active(mgr):0;
 if(!ws||ws[0]!=WS_BROWSER_VFT)return 0;
 uint32_t *o=ts_get_obj(0,ts_id[d]);
 return o&&o[0]==TS_VFT&&(o[1]>>16)==(uint32_t)ts_id[d]?o:0;
}
static void ts_set_x1(uint32_t *o,int x1){o[6]=(o[6]&0xffff0000u)|((uint32_t)x1&0xffff);}
static void ts_refresh(int d){
 uint32_t *g=ts_get_obj(0,ts_id[d]+2);ts_refresh_obj(0,g&&(g[1]&0xffff)==14?ts_id[d]+2:ts_id[d]);
 if(ts[d].offset>TS_X1-TS_PATCH_X-4){uint32_t *b=ts_get_obj(0,ts_deckbox[d]);if(b&&(b[1]&0xffff)==14)ts_refresh_obj(0,ts_deckbox[d]);}
}
static int ts_playing(int d){return *(void *volatile *)0x011497d0&&ts_is_playing(0,d);}
static void *title_thread(void *unused){
 while(!UI_BROWSE_MODE)usleep(200000);
 long long mode_t=ts_ms();int last=-1;
 for(;;){
  usleep(TS_TICK_MS*1000);
  int mode=UI_BROWSE_MODE;long long now=ts_ms();if(mode!=last){last=mode;mode_t=now;}
  int ok=ts_deck_screen()&&now-mode_t>800;   /* not while screens switch */
  for(int d=0;d<2;d++){
   uint32_t *o=ts_object(d);
   if(!ok||!o){   /* off the deck screen: the title back at rest, measured again when it returns */
    if(o&&ts[d].offset){ts_set_x1(o,TS_X1);if(ts_deck_screen())ts_refresh(d);}
    ts[d].offset=0;ts[d].state=TS_IDLE;ts[d].t=now;ts[d].hash=0;continue;}
   int x1=(int16_t)(o[6]&0xffff),x2=o[7]&0xffff;
   if(x1!=TS_X1-ts[d].offset||(x2!=TS_X2&&x2!=TS_X2_NEW)){   /* not what we left there: stop */
    if(ts[d].offset||ts[d].state!=TS_IDLE){char m[96];int k=0;const char *t="RX3 title: unexpected title rect x1 ";while(*t)m[k++]=*t++;
     put_dec(m,&k,(unsigned)(x1&0xffff),0);m[k++]=' ';put_dec(m,&k,(unsigned)x2,0);t=", scroll stopped\n";while(*t)m[k++]=*t++;write(2,m,k);}
    ts[d].offset=0;ts[d].state=TS_IDLE;if(x1!=TS_X1)continue;}
   if(x2!=TS_X2_NEW){o[7]=(o[7]&0xffff0000u)|TS_X2_NEW;ts_refresh(d);}   /* clip before VINYL */
   uint32_t h=2166136261u;const uint16_t *w=(const uint16_t*)(uintptr_t)o[13];
   for(int i=0;w&&i<256&&w[i];i++)h=(h^w[i])*16777619u;
   if(h!=ts[d].hash){   /* a new title: back at rest, measured by the next frame (rx3_title_frame) */
    ts[d].hash=h;if(ts[d].offset){ts[d].offset=0;ts_set_x1(o,TS_X1);ts_refresh(d);}
    ts[d].state=TS_IDLE;ts[d].t=now;ts[d].width=0;ts[d].patch_ok=0;ts[d].str=w;ts[d].need_measure=w&&w[0];continue;}
   int prev=ts[d].offset,stop=ts[d].width-(TS_X2_NEW-TS_X1)+TS_ENDPAD,playing=ts_playing(d);
   switch(ts[d].state){
    case TS_IDLE:
     if(ts[d].need_measure&&now-ts[d].t>400&&(now/TS_TICK_MS)%12==0)ts_refresh(d);   /* a frame for the measure */
     if(playing&&stop>0&&ts[d].patch_ok&&!ts[d].need_measure&&now-ts[d].t>TS_PAUSE_MS)ts[d].state=TS_LEFT;
     break;
    case TS_LEFT:
     if(!playing){ts[d].state=TS_RIGHT;break;}
     ts[d].offset+=TS_STEP;if(ts[d].offset>=stop){ts[d].offset=stop;ts[d].state=TS_PAUSE_END;ts[d].t=now;}
     break;
    case TS_PAUSE_END:
     if(!playing||now-ts[d].t>TS_PAUSE_MS)ts[d].state=TS_RIGHT;
     break;
    case TS_RIGHT:
     ts[d].offset-=TS_STEP;if(ts[d].offset<=0){ts[d].offset=0;ts[d].state=TS_IDLE;ts[d].t=now;}
     break;
   }
   if(ts[d].offset!=prev){ts_set_x1(o,TS_X1-ts[d].offset);ts_refresh(d);}
  }
 }
 return 0;
}
/* Called by fbshim.c at the end of every frame, in the firmware's drawing thread, on the picture it just drew (bpp 16
   or 32): measures a new title with the firmware's own text measure (font 0, as its title scroll timer uses), keeps
   the note icon strip while the title is at rest, and puts it back over the text while the title is moved. */
void rx3_title_frame(unsigned char *fb,int bpp){
 if(!ts_on||!ts_deck_screen())return;
 int B=bpp/8;long long now=ts_ms();
 for(int d=0;d<2;d++){
  unsigned char *row0=fb+((size_t)TS_ROW_Y*1280+ts_win_x[d]+TS_PATCH_X)*B;
  if(ts[d].state==TS_IDLE&&ts[d].offset==0){
   if(now-ts[d].t<300)continue;   /* the title drawn at rest by now */
   if(ts[d].need_measure){
    int w=ts[d].str?ts_str_width(0,ts[d].str,0):0;
    ts[d].width=w>50&&w<4000?w:0;   /* 0 or absurd: leave this title as the firmware draws it */
    ts[d].need_measure=0;
    char m[80];int k=0;const char *t="RX3 title: deck ";while(*t)m[k++]=*t++;m[k++]='1'+d;t=" title width ";while(*t)m[k++]=*t++;
    put_dec(m,&k,(unsigned)w,0);t=ts[d].width>TS_X2_NEW-TS_X1-TS_ENDPAD?" px: scrolls while playing\n":" px: fits or unknown\n";while(*t)m[k++]=*t++;
    write(2,m,k);}
   for(int y=0;y<TS_ROW_H;y++)memcpy(ts[d].patch+y*TS_PATCH_W*B,row0+(size_t)y*1280*B,TS_PATCH_W*B);
   ts[d].patch_ok=1;
  }
  else if(ts[d].patch_ok)for(int y=0;y<TS_ROW_H;y++)memcpy(row0+(size_t)y*1280*B,ts[d].patch+y*TS_PATCH_W*B,TS_PATCH_W*B);
 }
}
static void start_title_scroll(void){
 const char *e=getenv("RX3_TITLE_SCROLL");if(e&&*e=='0')return;
 static const struct {unsigned addr,word;} guard[]={{0x18dae8,0xe2503000},{0x18e1a0,0xe92d4070},{0x18e640,0xe92d41f0},
  {0x1d0a30,0xe92d4010},{0x1cc510,0xe5900020},{0x45984,0xe92d40f8},{0x4c804c,0x00279fd0}};
 for(unsigned i=0;i<sizeof guard/sizeof *guard;i++)if(*(const unsigned*)(uintptr_t)guard[i].addr!=guard[i].word){
  const char m[]="RX3 title: not the player this was written for; titles do not scroll\n";write(2,m,sizeof(m)-1);return;}
 ts_on=1;unsigned long t;pthread_create(&t,0,title_thread,0);
 const char m[]="RX3 title: long deck titles scroll while the deck plays\n";write(2,m,sizeof(m)-1);
}
__attribute__((constructor))static void start_control(void){
 if(!program_invocation_short_name||strcmp(program_invocation_short_name,"rbp-pi"))return;
 install_search_fold();
 install_tempo_whole();
 start_title_scroll();
 unsigned long thread;pthread_create(&thread,0,control_thread,0);
}
