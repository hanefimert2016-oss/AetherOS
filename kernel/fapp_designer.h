#ifndef FAPP_DESIGNER_H
#define FAPP_DESIGNER_H
#include "fapp_ui.h"
typedef struct {u32 start,end;} fdesign_span;
/* Only widget declarations move; other source bytes, manifest, commands
 * and drawing primitives are not reordered. Handles EOF without newline. */
static inline u32 fdesign_scan(const char*s,u32 n,fdesign_span*out,u32 cap){
 u32 count=0;
 for(u32 a=0;a<n;){u32 b=a;while(b<n&&s[b]!='\n')b++;
  const char*p=s+a;u32 len=b-a;
  if(fui_prefix(p,len,"#ui:card=",9)||fui_prefix(p,len,"#ui:progress=",13)||fui_prefix(p,len,"#ui:note=",9)||fui_prefix(p,len,"#ui:input=",10)||fui_prefix(p,len,"#ui:canvas=",11)){
   if(count>=cap)return count;out[count++]=(fdesign_span){a,b};
  }
  a=b<n?b+1:b;
 }return count;
}
static inline bool fdesign_swap(const char*s,u32 n,char*d,u32 capacity,u32 first,u32 last){
 if(!s||!d||s==d||n>=capacity||first==last)return false;
 fdesign_span p[FUI_WIDGETS];u32 count=fdesign_scan(s,n,p,FUI_WIDGETS);
 if(first>=count||last>=count)return false;
 if(first>last){u32 z=first;first=last;last=z;}
 fdesign_span a=p[first],b=p[last];u32 dest=0;
 const fdesign_span parts[]={{0,a.start},b,{a.end,b.start},a,{b.end,n}};
 for(u32 j=0;j<5;j++)for(u32 i=parts[j].start;i<parts[j].end;i++)d[dest++]=s[i];
 d[dest]=0;return dest==n;
}
#endif
