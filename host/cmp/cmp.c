#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#define NO_FASTMATH
#include "/home/claude/src_playloop/src/main.c"
#undef SR
#include "../../app/pl_engine.h"
#define N (44100*8)
static int16_t ol[N], or_[N];
static float nl[N], nr[N];
static void evs(int mode){ /* every factory sound, 0.5 s apart; mode 1 also a roll at 4 s */
  int c,s,k;
  for(c=0;c<4;c++) for(s=0;s<4;s++){
    uint32_t t=(uint32_t)((c*4+s)*44100/4);
    if(mode==0){ Event e={0}; e.time=t; e.ch=c; e.snd=s; e.vol=0.8f; e.pitch=0; e.decMul=1; e.modAmt=1; e.modRate=1; e.pan=0; e.xfm=0; e.tone=0; e.mTo=s; e.mAmt=0; pushEvent(&e);}
    else eng_trigger(c,s,t,0.8f,0,1,1,1,0,0,0,s,0);
  }
}
static void wav(const char*fn,int16_t*l,int16_t*r){FILE*f=fopen(fn,"wb");int32_t v;int16_t s;int i;
 fwrite("RIFF",1,4,f);v=36+N*4;fwrite(&v,4,1,f);fwrite("WAVEfmt ",1,8,f);v=16;fwrite(&v,4,1,f);s=1;fwrite(&s,2,1,f);s=2;fwrite(&s,2,1,f);v=44100;fwrite(&v,4,1,f);v=44100*4;fwrite(&v,4,1,f);s=4;fwrite(&s,2,1,f);s=16;fwrite(&s,2,1,f);fwrite("data",1,4,f);v=N*4;fwrite(&v,4,1,f);
 for(i=0;i<N;i++){fwrite(&l[i],2,1,f);fwrite(&r[i],2,1,f);}fclose(f);}
int main(int argc,char**argv){
  int i, fx = argc>1 ? atoi(argv[1]) : 0;
  /* original */
  evs(0); fxMask = fx; mxVerb = (fx==-1)?0.6f:0; if(fx==-1) fxMask=0;
  for(i=0;i<N;i+=256){ while (qRead != qWrite && nPend < PEND) { pend[nPend++] = queue[qRead]; qRead = (qRead + 1) & (QSIZE - 1);} 
     int d=0; while(d<256){ int n=256-d; if(n>BLK)n=BLK; renderBlock(ol+i+d, or_+i+d, n); d+=n; } }
  /* new */
  eng_init(44100); evs(1); eng_set_fx(fx<0?0:fx); eng_set_mix(1,0,0,(fx==-1)?0.6f:0);
  for(i=0;i<N;i+=128) eng_render(nl+i,nr+i,128);
  static int16_t a[N],b[N]; for(i=0;i<N;i++){a[i]=(int16_t)(nl[i]*32000);b[i]=(int16_t)(nr[i]*32000);}
  char fn[64]; sprintf(fn,"orig_%d.wav",fx); wav(fn,ol,or_); sprintf(fn,"new_%d.wav",fx); wav(fn,a,b);
  return 0;}
