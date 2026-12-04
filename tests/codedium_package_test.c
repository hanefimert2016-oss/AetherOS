/* Unit-test production FAPP/1 builder, without libc linked into FalconOS. */
#include "falcon.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
i32 k_strlen(const char *p){return (i32)strlen(p);}
i32 k_strcmp(const char*a,const char*b){return strcmp(a,b);}
i32 k_strncmp(const char*a,const char*b,i32 n){return strncmp(a,b,(size_t)n);}
void k_memset(void*d,u8 v,u32 n){memset(d,v,n);}
static void must(int cond,int code){
    if(!cond){fprintf(stderr,"CodeDium package error %d\n",code);exit(code);}
}
static char package[FAPP_MAX_BYTES+2u];
static u32 result;
int main(void){
    const char *src="# app-id: our-first-app\n# app-name: Our First App\n"
                    "# app-version: 1.10.0\n"
                    "# app-summary: Published from FalconOS\n"
                    "clear\necho It works\nuname\n";
    must(codedium_build_pkg(src,(u32)strlen(src),package,sizeof package,&result),1);
    must(strstr(package,"FAPP/1\nid=our-first-app\nname=Our First App\n"
                        "version=1.10.0\nsummary=Published from FalconOS\n\n")!=NULL,2);
    must(result==strlen(package),3);
    must(!codedium_build_pkg("# app-id: aa\nuname\n",20,package,sizeof package,&result),4);
    const char *unsafe="# app-id: our-first-app\n# app-name: Our First App\n"
                    "# app-version: 1.0.0\n# app-summary: Sample test package\n"
                    "echo foo; reboot\n";
    must(!codedium_build_pkg(unsafe,(u32)strlen(unsafe),package,sizeof package,&result),5);
    const char *badver="# app-id: our-first-app\n# app-name: Our First App\n"
                    "# app-version: 01.0.0\n# app-summary: Sample test package\n"
                    "echo hi\n";
    must(!codedium_build_pkg(badver,(u32)strlen(badver),package,sizeof package,&result),6);
    const char *extended="# app-id: sdk-demo\n# app-name: SDK Demo\n# app-version: 1.1.0\n# app-summary: Integer SDK example\nlet total 0\nrepeat 32 add total 1\nwhen @total ge 32 show @total\nbatteryinfo\n";
    must(codedium_build_pkg(extended,(u32)strlen(extended),package,sizeof package,&result),7);
    char gui[FAPP_MAX_BYTES+1u];strcpy(gui,extended);
    for(int i=0;i<12;i++){char line[80];snprintf(line,sizeof line,"#ui:button=Action %d|add total 1\n",i+1);strcat(gui,line);}
    must(codedium_build_pkg(gui,(u32)strlen(gui),package,sizeof package,&result),8);
    strcat(gui,"#ui:button=Thirteenth|show @total\n");
    must(!codedium_build_pkg(gui,(u32)strlen(gui),package,sizeof package,&result),9);
    strcpy(gui,extended);strcat(gui,"repeat 65 add total 1\n");
    must(!codedium_build_pkg(gui,(u32)strlen(gui),package,sizeof package,&result),10);
    strcpy(gui,extended);strcat(gui,"when 1 eq 1 update install\n");
    must(!codedium_build_pkg(gui,(u32)strlen(gui),package,sizeof package,&result),11);
    strcpy(gui,extended);while(strlen(gui)<7900)strcat(gui,"# 1234567890123456789012345678901234567890\n");
    must(codedium_build_pkg(gui,(u32)strlen(gui),package,sizeof package,&result)&&result>4095&&result<=FAPP_MAX_BYTES,12);
    while(strlen(gui)<8170)strcat(gui,"# x\n");
    must(!codedium_build_pkg(gui,(u32)strlen(gui),package,sizeof package,&result),13);
    strcpy(gui,extended);strcat(gui,"repeat 64 inc total\nclamp total 0 100\nabs total\nwhen @total eq 96 unsetvar total\n");
    must(codedium_build_pkg(gui,(u32)strlen(gui),package,sizeof package,&result),14);
    strcpy(gui,extended);strcat(gui,"repeat 2 unsetvar total\n");
    must(!codedium_build_pkg(gui,(u32)strlen(gui),package,sizeof package,&result),15);
    strcpy(gui,extended);strcat(gui,"#ui:theme=midnight\n#ui:accent=teal\n#ui:layout=grid\n#ui:badge=LOCAL\n#ui:card=Total|@total\n#ui:progress=Goal|@total|100\n#ui:note=Local only\n#ui:button=Add|inc total\n");
    must(codedium_build_pkg(gui,(u32)strlen(gui),package,sizeof package,&result),16);
    strcat(gui,"#ui:theme=light\n");must(!codedium_build_pkg(gui,(u32)strlen(gui),package,sizeof package,&result),17);
    strcpy(gui,extended);strcat(gui,"#ui:progress=Goal|@total|0\n");must(!codedium_build_pkg(gui,(u32)strlen(gui),package,sizeof package,&result),18);
    strcpy(gui,extended);for(int i=0;i<9;i++)strcat(gui,"#ui:card=Total|@total\n");must(!codedium_build_pkg(gui,(u32)strlen(gui),package,sizeof package,&result),19);
    puts("PASS CodeDium SDK 1.3 GUI directives, metadata, 12 actions and package boundary");
    return 0;
}
