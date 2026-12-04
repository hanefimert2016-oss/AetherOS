#include <assert.h>
#include <stdio.h>
#include "media_view.h"
int main(void){
 fmedia_rect r;
 assert(fmedia_geometry(320,180,10,20,640,480,0,&r));
 assert(r.x==10&&r.y==80&&r.w==640&&r.h==360&&r.left==10&&r.bottom==440);
 assert(fmedia_geometry(512,512,0,0,320,200,2,&r));
 assert(r.w==1024&&r.h==1024&&r.left==0&&r.top==0&&r.right==320&&r.bottom==200);
 assert(fmedia_geometry(1,512,0,0,1,1,0,&r)&&r.w==1&&r.h==1);
 assert(!fmedia_geometry(0,1,0,0,100,100,0,&r));
 assert(!fmedia_geometry(1,1,0,0,100,100,3,&r));
 assert(fmedia_duration(4,2)==2000&&fmedia_duration(1,24)==42);
 assert(fmedia_frame(0,4,2,false)==0&&fmedia_frame(999,4,2,false)==1);
 assert(fmedia_frame(2000,4,2,false)==3&&fmedia_frame(9000,4,2,false)==3);
 assert(fmedia_frame(2000,4,2,true)==0&&fmedia_frame(2600,4,2,true)==1);
 assert(!fmedia_duration(1,0)&&!fmedia_duration(0,5));
 puts("PASS image fit/zoom/clipping and non-looping/looping video timeline");return 0;
}
