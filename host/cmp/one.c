#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#define NO_FASTMATH
#include "/home/claude/src_playloop/src/main.c"
#undef SR
#include "../../app/pl_engine.h"
#define N (44100*2)
static int16_t ol[N], or_[N]; static float nl[N], nr[N];
int main(int argc,char**argv){
  int c=atoi(argv[1]), s=atoi(argv[2]), i; double eo=0,en=0;
  Event e={0}; e.time=100; e.ch=c; e.snd=s; e.vol=0.8f; e.decMul=1; e.modAmt=1; e.modRate=1; e.mTo=s; pushEvent(&e);
  for(i=0;i<N;i+=256){ while (qRead != qWrite && nPend < PEND) { pend[nPend++] = queue[qRead]; qRead = (qRead + 1) & (QSIZE - 1);}
     int d=0; while(d<256){ int n=256-d; if(n>BLK)n=BLK; renderBlock(ol+i+d, or_+i+d, n); d+=n; } }
  eng_init(44100); eng_trigger(c,s,100,0.8f,0,1,1,1,0,0,0,s,0);
  for(i=0;i<N;i+=128) eng_render(nl+i,nr+i,128);
  for(i=0;i<N;i++){ double a=ol[i]/32768.0, b=nl[i]; eo+=a*a; en+=b*b; }
  printf("ch %d snd %d energy orig %.4f new %.4f  diff %.2f dB\n",c,s,eo,en,10*log10(en/eo));
  return 0;}
