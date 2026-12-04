#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fapp_designer.h"
int main(void){
 const char*s="# app-id: test\n#ui:card=Score|1\nlet count 3\n#ui:note=Note\n#ui:input=Name|name";
 const char*expect="# app-id: test\n#ui:input=Name|name\nlet count 3\n#ui:note=Note\n#ui:card=Score|1";
 char out[256];assert(fdesign_swap(s,(u32)strlen(s),out,sizeof out,0,2));
 assert(!strcmp(out,expect));char back[256];assert(fdesign_swap(out,(u32)strlen(out),back,sizeof back,2,0));assert(!strcmp(back,s));
 assert(!fdesign_swap(s,(u32)strlen(s),out,10,0,2));
 assert(!fdesign_swap(s,(u32)strlen(s),out,sizeof out,1,1));
 assert(!fdesign_swap(s,(u32)strlen(s),out,sizeof out,1,3));
 puts("PASS visual designer reorder preserves source bytes, commands and metadata");return 0;
}
