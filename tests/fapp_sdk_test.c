#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fapp_sdk.h"
static char output[80];static void capture(const char*s){snprintf(output,sizeof output,"%s",s);}
static int run(fsdk_state*s,const char*line){return fsdk_exec(s,line,(u32)strlen(line),capture);}
static int syntax(const char*line){fsdk_plan p;return fsdk_parse(line,(u32)strlen(line),&p);}
int main(void){
 fsdk_state a={0},b={0};assert(run(&a,"let total 0")==1);assert(run(&a,"repeat 5 add total 3")==1);assert(run(&a,"when @total gt 10 mul total 2")==1);assert(run(&a,"when @total lt 10 let total 0")==1);assert(run(&a,"show @total")==1&&!strcmp(output,"30"));assert(run(&b,"show @total")==-1);assert(run(&a,"div total 4")==1);assert(run(&a,"mod total 3")==1);assert(run(&a,"sub total 9")==1);assert(run(&a,"show @total")==1&&!strcmp(output,"-8"));
 assert(run(&a,"let max 2147483646")==1);assert(run(&a,"repeat 2 add max 1")==-1);assert(run(&a,"show @max")==1&&!strcmp(output,"2147483646"));assert(run(&a,"div max 0")==-1);assert(run(&a,"let min -2147483648")==1);assert(run(&a,"div min -1")==-1);assert(run(&a,"show @min")==1&&!strcmp(output,"-2147483648"));
 const char*bad[]={"let x 2147483648","let x -2147483649","let x 9999999999999999999999","let _x 0","let aaaaaaaaaaaaaaaaa 0","let x @","let x 1;reboot","repeat 65 add x 1","repeat 0 add x 1","repeat 2 reboot","repeat 2 repeat 2 add x 1","repeat 2 show 1","when 1 eq 1 update install","when 1 nope 1 show 1","when 1 eq 1 when 1 eq 1 show 1","show 1 extra","vars extra","let x +1","let x 1\t","let x 1&"};
 for(u32 i=0;i<sizeof bad/sizeof bad[0];i++)assert(syntax(bad[i])==-1);assert(syntax("echo ordinary")==0);assert(run(&a,"resetvars")==1);
 for(u32 i=0;i<FSDK_VARS;i++){char cmd[32];snprintf(cmd,sizeof cmd,"let v%u %u",i,i);assert(run(&a,cmd)==1);}assert(run(&a,"let overflow 0")==-1);assert(run(&a,"show @v31")==1&&!strcmp(output,"31"));assert(run(&a,"resetvars")==1);assert(run(&a,"show @v31")==-1);
 assert(run(&a,"let x -9")==1&&run(&a,"abs x")==1&&run(&a,"neg x")==1&&run(&a,"max x 2")==1&&run(&a,"min x 1")==1);
 assert(run(&a,"repeat 64 inc x")==1&&run(&a,"clamp x 0 10")==1&&run(&a,"dec x")==1);
 assert(run(&a,"show @x")==1&&!strcmp(output,"9"));
 assert(run(&a,"let y 30")==1&&run(&a,"swap x y")==1&&run(&a,"show @x")==1&&!strcmp(output,"30"));
 assert(run(&a,"when @y eq 9 clamp x 0 15")==1&&run(&a,"show @x")==1&&!strcmp(output,"15"));
 assert(run(&a,"clamp x 20 10")==-1&&run(&a,"show @x")==1&&!strcmp(output,"15"));
 assert(run(&a,"let lowest -2147483648")==1&&run(&a,"abs lowest")==-1&&run(&a,"neg lowest")==-1);
 assert(run(&a,"let highest 2147483647")==1&&run(&a,"inc highest")==-1);
 assert(run(&a,"when @x eq 15 unsetvar y")==1&&run(&a,"show @y")==-1);
 assert(run(&a,"swap x y")==-1&&run(&a,"show @x")==1&&!strcmp(output,"15"));
 assert(syntax("repeat 2 unsetvar x")==-1&&syntax("clamp x 0")==-1&&syntax("swap x @y")==-1&&syntax("abs x 1")==-1&&syntax("when 1 eq 1 inc x;reboot")==-1);
 assert(fsdk_text_define(&a,"name")&&!fsdk_text_define(&a,"name"));
 assert(fsdk_text_edit(&a,"name",'A')&&fsdk_text_edit(&a,"name",';')&&fsdk_text_edit(&a,"name",'B'));
 assert(run(&a,"showtext name")==1&&!strcmp(output,"A;B"));
 assert(run(&b,"showtext name")==-1);
 assert(run(&a,"textlen name length")==1&&run(&a,"show @length")==1&&!strcmp(output,"3"));
 assert(fsdk_text_edit(&a,"name",8)&&run(&a,"showtext name")==1&&!strcmp(output,"A;"));
 assert(run(&a,"cleartext name")==1&&!strcmp(fsdk_text_get(&a,"name"),""));
 for(u32 i=0;i<FSDK_TEXT_BYTES;i++)assert(fsdk_text_edit(&a,"name",'x'));
 assert(!fsdk_text_edit(&a,"name",'y')&&!fsdk_text_edit(&a,"name",10));
 assert(run(&a,"resetvars")==1&&fsdk_text_get(&a,"name")&&!fsdk_text_get(&a,"name")[0]);
 assert(syntax("repeat 2 showtext name")==-1&&syntax("showtext name extra")==-1);
 puts("PASS CodeDium SDK 1.4: text data isolation and bounded input; 32 variables, 64 repeats, numeric bounds, clamp, swap, unary operations and deletion");return 0;
}
