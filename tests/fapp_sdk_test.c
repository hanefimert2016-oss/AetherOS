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
 const char*bad[]={"let x 2147483648","let x -2147483649","let x 9999999999999999999999","let _x 0","let aaaaaaaaaaaaaaaaa 0","let x @","let x 1;reboot","repeat 33 add x 1","repeat 0 add x 1","repeat 2 reboot","repeat 2 repeat 2 add x 1","repeat 2 show 1","when 1 eq 1 update install","when 1 nope 1 show 1","when 1 eq 1 when 1 eq 1 show 1","show 1 extra","vars extra","let x +1","let x 1\t","let x 1&"};
 for(u32 i=0;i<sizeof bad/sizeof bad[0];i++)assert(syntax(bad[i])==-1);assert(syntax("echo ordinary")==0);assert(run(&a,"resetvars")==1);
 for(u32 i=0;i<FSDK_VARS;i++){char cmd[32];snprintf(cmd,sizeof cmd,"let v%u %u",i,i);assert(run(&a,cmd)==1);}assert(run(&a,"let overflow 0")==-1);assert(run(&a,"show @v15")==1&&!strcmp(output,"15"));assert(run(&a,"resetvars")==1);assert(run(&a,"show @v15")==-1);
 puts("PASS CodeDium SDK integer arithmetic, variable isolation, bounded repeat, conditions, overflow, atomic failure, quotas and injection rejection");return 0;
}
