#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fapp_ui.h"
static i32 add(fui_spec*s,const char*l){return fui_parse(s,l,(u32)strlen(l));}
int main(void){
 fui_spec u={0};fsdk_state state={0};i32 v=0;
 assert(add(&u,"#ui:title=Old")==0);
 assert(add(&u,"#ui:theme=midnight")==1&&u.theme==2);
 assert(add(&u,"#ui:theme=light")==-1&&u.theme==2);
 assert(add(&u,"#ui:accent=teal")==1&&u.accent==2);
 assert(add(&u,"#ui:layout=stack")==1&&u.layout==2);
 assert(add(&u,"#ui:badge=LOCAL")==1);
 assert(add(&u,"#ui:card=Score|@score")==1);
 assert(add(&u,"#ui:progress=Goal|@score|100")==1);
 assert(add(&u,"#ui:note=Data stays local")==1);
 assert(!fui_value(&state,&u.widgets[0],&v));
 assert(fsdk_exec(&state,"let score 25",12,0)==1);
 assert(fui_value(&state,&u.widgets[0],&v)&&v==25);
 assert(fsdk_exec(&state,"add score 25",12,0)==1);
 assert(fui_value(&state,&u.widgets[1],&v)&&v==50&&fui_percent(v,u.widgets[1].maximum)==50);
 assert(fui_percent(-1,100)==0&&fui_percent(2147483647,2147483647)==100);
 const char*bad[]={"#ui:card=x|@Bad","#ui:card=x|1|2","#ui:card=|1","#ui:progress=x|@x|0","#ui:progress=x|1|-2","#ui:progress=x|1|@max","#ui:progress=x|1|10|2","#ui:note=<unsafe>","#ui:accent=custom","#ui:card=x|1;reboot"};
 for(u32 i=0;i<sizeof bad/sizeof bad[0];i++)assert(add(&u,bad[i])==-1);
 for(u32 i=u.count;i<FUI_WIDGETS;i++)assert(add(&u,"#ui:card=Value|-2147483648")==1);
 assert(add(&u,"#ui:note=Overflow")==-1);
 fui_layout a=fui_grid(800,300,false),b=fui_grid(380,120,false),c=fui_grid(800,300,true);
 assert(a.cols==2&&a.rows==3&&a.per_page==6&&a.cell_w==394);
 assert(b.cols==1&&b.per_page==1&&b.cell_h==108&&c.cols==1);
 fui_spec extra={0};fsdk_state input={0};
 assert(add(&extra,"#ui:input=Name|name")==1);
 assert(add(&extra,"#ui:input=Duplicate|name")==-1);
 assert(add(&extra,"#ui:draw=rect|10|10|80|40|teal")==1&&!fui_complete(&extra));
 assert(add(&extra,"#ui:canvas=Diagram")==1&&fui_complete(&extra));
 assert(add(&extra,"#ui:draw=line|0|0|100|100|blue")==1);
 assert(add(&extra,"#ui:draw=rect|90|90|20|20|rose")==-1);
 assert(add(&extra,"#ui:draw=line|-1|0|100|100|blue")==-1);
 assert(fui_bind(&extra,&input));
 assert(fsdk_text_edit(&input.fields[0],'A')&&fsdk_text_edit(&input.fields[0],';')&&fsdk_text_edit(&input.fields[0],8));
 assert(fsdk_exec(&input,"textlen length name",19,0)==1);
 assert(fsdk_value(&input,(fsdk_word){"@length",7},&v)&&v==1);
 assert(fsdk_exec(&input,"textclear name",14,0)==1&&input.fields[0].length==0);
 for(u32 i=0;i<64;i++)assert(fsdk_text_edit(&input.fields[0],'x'));
 assert(!fsdk_text_edit(&input.fields[0],'y'));
 assert(fsdk_exec(&input,"textlen length name",19,0)==1&&fsdk_value(&input,(fsdk_word){"@length",7},&v)&&v==64);
 assert(fsdk_exec(&input,"textclear missing",17,0)==-1);
 puts("PASS UI input isolation, bounded text, canvas coordinates and previous layout");return 0;
}
