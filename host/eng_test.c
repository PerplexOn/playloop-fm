#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../app/pl_engine.h"
static void wav(const char *fn, const float *l, const float *r, int n, int sr){
  FILE *f=fopen(fn,"wb"); int i; int32_t v; int16_t s;
  fwrite("RIFF",1,4,f); v=36+n*4; fwrite(&v,4,1,f); fwrite("WAVEfmt ",1,8,f);
  v=16; fwrite(&v,4,1,f); s=1; fwrite(&s,2,1,f); s=2; fwrite(&s,2,1,f); v=sr; fwrite(&v,4,1,f);
  v=sr*4; fwrite(&v,4,1,f); s=4; fwrite(&s,2,1,f); s=16; fwrite(&s,2,1,f);
  fwrite("data",1,4,f); v=n*4; fwrite(&v,4,1,f);
  for(i=0;i<n;i++){ s=(int16_t)(l[i]*32000); fwrite(&s,2,1,f); s=(int16_t)(r[i]*32000); fwrite(&s,2,1,f);} fclose(f);}
int main(int argc,char**argv){
  int sr=44100, n=(sr*8/128)*128, i, c, s; float *L=calloc(n,4),*R=calloc(n,4);
  eng_init(sr);
  /* every factory sound once, 0.5 s apart */
  for(c=0;c<4;c++) for(s=0;s<4;s++) eng_trigger(c,s,(uint32_t)((c*4+s)*sr/4), 0.8f,0,1,1,1,0,0,0,s,0);
  for(i=0;i<n;i+=128) eng_render(L+i,R+i,128);
  wav("kit.wav",L,R,n,sr);
  float pk=0; for(i=0;i<n;i++){ if(L[i]>pk)pk=L[i]; if(-L[i]>pk)pk=-L[i]; }
  printf("peak %.3f\n",pk);
  return 0;}
