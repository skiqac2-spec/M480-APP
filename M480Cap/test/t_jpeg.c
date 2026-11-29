#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../src/jpeg.h"
int main(int c,char**v){int w=atoi(v[1]),h=atoi(v[2]),half=atoi(v[3]),q=atoi(v[4]);
 FILE*f=fopen(v[5],"rb");unsigned short*px=malloc(w*h*2);fread(px,2,w*h,f);fclose(f);
 unsigned char*o=malloc(4<<20);int n=0;clock_t t=clock();for(int i=0;i<20;i++)n=jpeg_encode565(px,w,h,w,half,q,o,4<<20);
 fprintf(stderr,"%d bytes, %.2f ms/frame\n",n,(clock()-t)*1000.0/CLOCKS_PER_SEC/20);
 f=fopen(v[6],"wb");fwrite(o,1,n,f);fclose(f);}
