/* The CHORD machine (2.7): every chord in every voicing has its notes and no others below the first overtone; and the
 * reverb's page: the wash comes when the pre-delay says, nothing runs away at the ends of its knobs.
 * Build: cc -O2 -std=gnu99 -I../app chord_test.c ../app/pl_engine.c ../app/pl_data.c -lm -o /tmp/ct */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "pl_app.h"
void plat_midi_rt(uint8_t st) { (void)st; }
void plat_midi_msg(uint32_t m) { (void)m; }
#define SR0 44100
static float kit[ENG_NBANK][ENG_NCH][ENG_NSND][ENG_NPARAM];
static float L[SR0*8],R[SR0*8];
static void render(int n){int o;for(o=0;o<n;o+=256)eng_render(L+o,R+o,n-o<256?n-o:256);}
static double goe(const float*x,int n,double f){double w=2*M_PI*f/SR0,a=0,b=0;int i;for(i=0;i<n;i++){double h=.5-.5*cos(2*M_PI*i/n);a+=h*x[i]*cos(w*i);b+=h*x[i]*sin(w*i);}return sqrt(a*a+b*b)/n*4;}
int main(void){int c,v,j,bad=0;
 eng_init(SR0);eng_set_kit_source(kit,sizeof(float)*ENG_NPARAM,0);eng_set_master(1);
 eng_set_mix(1,0,0,0);
 float p[18]={3,130.81f,0,8,4,0,0,0,9000,.7f,0,0,4,0,0,0,0,1};
 double hi=0,lo=9,pkall=0;
 for(c=0;c<ENG_NCHORD;c++)for(v=0;v<ENG_NVOICING;v++){int8_t no[6];int n=eng_chord(c/20.f,v/6.f,no);
  p[5]=c/20.f;p[6]=v/6.f;memcpy(kit[0][3][0],p,sizeof p);
  render(4410);eng_trigger(3,0,eng_now()+8,1,0,1,1,1,0,0,0,0,0,0);render(4410);memset(L,0,sizeof L);render(SR0*3/2);
  double pk=0;int i;for(i=0;i<SR0;i++)if(fabs(L[i])>pk)pk=fabs(L[i]);
  if(pk>hi)hi=pk;if(pk<lo)lo=pk;
  int lowest=99;for(j=0;j<n;j++)if(no[j]<lowest)lowest=no[j];
  for(j=0;j<n;j++){double a=goe(L,SR0,130.81*pow(2,no[j]/12.)); if(a<.004){bad++;printf("chord %d v %d note %d weak %.3f\n",c,v,no[j],a);}}
  /* semitones between, below the first overtone: silent */
  for(j=lowest+1;j<lowest+12;j++){int k,in=0;for(k=0;k<n;k++)if(no[k]==j)in=1;if(!in){double a=goe(L,SR0,130.81*pow(2,j/12.));if(a>.02){bad++;printf("chord %d v %d extra %d %.3f\n",c,v,j,a);}}}
 }
 printf("%d chords x %d voicings, %d wrong, peak %.2f..%.2f\n",ENG_NCHORD,ENG_NVOICING,bad,lo,hi);
 {/* cost */ int m;double t[5];for(m=0;m<5;m++){p[4]=m;p[5]=.75f;p[6]=.5;for(c=0;c<4;c++)memcpy(kit[0][c][0],p,sizeof p);
  for(c=0;c<4;c++)eng_trigger(c,0,eng_now()+8,1,0,1,1,1,0,0,0,0,0,0);clock_t a=clock();for(j=0;j<8;j++)render(SR0*4);t[m]=(double)(clock()-a)/CLOCKS_PER_SEC;}
  printf("cost dual %.2f pulse %.2f tone %.2f bits %.2f chord %.2f\n",t[0],t[1],t[2],t[3],t[4]);}
 {/* reverb: onset, tail, loudness */ static const float D[18]={0,1000,0,.01f,0,.1f,0,0,3000,.7f,0,0,.01f,.5f,0,0,0,1};int s,q;
  for(s=-1;s<=1;s+=2)for(q=0;q<9;q++){static const float PR[9]={1,.6f,.3f,0,1,1,1,1,0},CU[9]={0,0,0,0,-2.5f,2.5f,0,0,-2.5f},TO[9]={0,0,0,0,0,0,-1,1,1};int i;double pk=0,e1=0,e2=0;int on=-1;
   memcpy(kit[0][3][0],D,sizeof D);eng_set_mix(1,0,0,0);render(SR0*8);render(SR0*8);eng_set_mix(1,0,0,s*.8f);eng_set_verb(PR[q],CU[q],TO[q]);render(SR0*2);
   eng_trigger(3,0,eng_now()+8,1,0,1,1,1,0,0,0,0,0,0);render(SR0*8);
   for(i=0;i<SR0*8;i++){double a=fabs(L[i]);if(!isfinite(a)){printf("NaN\n");return 1;}if(i>900&&a>pk)pk=a;if(i>900&&on<0&&a>.003)on=i;if(i>SR0/5&&i<SR0)e1+=a*a;if(i>SR0*4&&i<SR0*5)e2+=a*a;}
   printf("%s pre %.1f cut %+.1f tone %+.0f: wash from %3d ms, peak %.3f, 0.2-1 s %.4f, 4-5 s %.5f\n",s<0?"SPACE":"ROOM ",PR[q],CU[q],TO[q],on*1000/SR0,pk,sqrt(e1/SR0),sqrt(e2/SR0));
   {int w=on*1000/SR0,ms=(int)((s<0?94:47)*PR[q]); if(ms<21)ms=21; if(w>ms+3||w<ms-4||pk>1){bad++;printf("  <- %d ms expected\n",ms);}}}}
 printf("%d problems\n",bad); return bad!=0;}
