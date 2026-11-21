#include <stdio.h>
#include <math.h>
#include "../../app/pl_engine.h"
#define N (44100*4)
static float L[N],R[N];
int main(void){ int i; eng_init(44100); eng_set_mix(1,0,0,0.6f);
  for(i=0;i<4096;i+=128) eng_render(L+i,R+i,128);   /* let the amount glide in */
  eng_trigger(1,1,eng_now()+10,0.8f,0,1,1,1,0,0,0,1,0);   /* clap */
  for(i=0;i<N;i+=128) eng_render(L+i,R+i,128);
  /* energy per 100 ms and L/R correlation of the tail */
  for(int b=0;b<30;b++){ double e=0,lr=0,ll=0,rr=0; for(i=b*4410;i<(b+1)*4410;i++){e+=L[i]*L[i]+R[i]*R[i]; lr+=L[i]*R[i]; ll+=L[i]*L[i]; rr+=R[i]*R[i];}
    if(b%2==0) printf("%4d ms  %6.1f dB  corr %+.2f\n", b*100, 10*log10(e+1e-12), lr/sqrt(ll*rr+1e-20)); }
  return 0;}
