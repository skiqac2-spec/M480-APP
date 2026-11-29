#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "../src/jpeg.h"
#include "../src/avi.h"
int main(){int w=320,h=240; unsigned short*px=malloc(w*h*2); unsigned char*o=malloc(1<<20);
 FILE*f=fopen("/tmp/t.avi","wb"); AviW a; avi_open(&a,f,w/2*2/2*2/2,h/2,10,1,11025,1);
 short pcm[2756];
 for(int fr=0;fr<50;fr++){
  for(int y=0;y<h;y++)for(int x=0;x<w;x++){int r=(x+fr*4)&31,g=(y)&63,b=(fr)&31; px[y*w+x]=(r<<11)|(g<<5)|b;}
  if(fr%3==2) avi_video(&a,0,0); else {int n=jpeg_encode565(px,w,h,w,1,70,o,1<<20); avi_video(&a,o,n);}
  if(fr%2==1){for(int i=0;i<2205;i++)pcm[i]=(short)(8000*sin((fr*1102.5+i)*2*M_PI*440/11025)); avi_audio(&a,pcm,2205*2);} }
 printf("close %d\n",avi_close(&a)); fclose(f);}
