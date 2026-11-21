#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#define NO_FASTMATH
#include "/home/claude/src_playloop/src/main.c"
#undef SR
#include "../../app/pl_engine.h"
#define SEC 60
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
int main(int argc,char**argv){
  int mode=atoi(argv[1]); int i,k; static int16_t l[256],r[256]; static float fl[256],fr[256];
  double t0,t1; uint32_t T=0, step=5512;
  int fxm = argc>2 ? atoi(argv[2]) : 0;
  if(mode==1){ eng_init(44100); eng_set_mix(1,0.5f,0.3f,0.5f); eng_set_fx(fxm); eng_set_capture(1);}
  else { mxComp=0.5f; mxDrive=0.3f; mxVerb=0.5f; fxMask=fxm; capOn=1; }
  t0=now();
  for(i=0;i<SEC*44100/256;i++){
    /* a busy groove: all four channels every 16th */
    while((int32_t)(T - (uint32_t)(i*256+2048))<0){
      for(k=0;k<4;k++){
        if(mode==1) eng_trigger(k,(T/step)%4,T,0.7f,0,1,1,1,(k-1.5f)*0.3f,0,0,(T/step+1)%4,0.3f);
        else { Event e={0}; e.time=T; e.ch=k; e.snd=(T/step)%4; e.vol=0.7f; e.decMul=1; e.modAmt=1; e.modRate=1; e.pan=(k-1.5f)*0.3f; e.mTo=(T/step+1)%4; e.mAmt=0.3f; pushEvent(&e);}
      }
      T+=step;
    }
    if(mode==1){ eng_render(fl,fr,128); eng_render(fl+128,fr+128,128);}
    else { while (qRead != qWrite && nPend < PEND) { pend[nPend++] = queue[qRead]; qRead = (qRead + 1) & (QSIZE - 1);}
      int d=0; while(d<256){ int n=256-d; if(n>BLK)n=BLK; renderBlock(l+d, r+d, n); d+=n; } }
  }
  t1=now();
  printf("%s fx=%d: %.3f s for %d s audio -> %.2f%% of real time\n", mode?"new ":"orig", fxm, t1-t0, SEC, (t1-t0)/SEC*100);
  return 0;}
