#include "falco_miniweb.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "falco_live_css_assets.h"
void k_memset(void*d,u8 v,u32 n){memset(d,v,n);}
i32 k_strlen(const char*s){return strlen(s);}
static fmw_page_t page;
static fmw_box_t boxes[FMW_NODES];
static char html[FMW_HTML_LIMIT];
static i32 load(void*ctx,const char*ref,bool script,char*out,u32 cap){
    (void)ctx;if(script)return -1;
    for(unsigned i=0;i<sizeof urls/sizeof urls[0];i++)if(!strcmp(ref,urls[i])){
        FILE*f=fopen(files[i],"rb");if(!f)return -1;
        size_t n=fread(out,1,cap,f);int extra=fgetc(f);fclose(f);
        return extra==EOF?(i32)n:-1;
    }
    return -1;
}
int main(int argc,char**argv){
    if(argc!=2)return 2;
    FILE*f=fopen(argv[1],"rb");if(!f)return 2;
    size_t n=fread(html,1,sizeof html-1,f);int extra=fgetc(f);fclose(f);
    if(!n||extra!=EOF||!falco_miniweb_parse_viewport(&page,html,load,0,1150))return 3;
    if(fmw_layout_viewport(&page,1150,530,boxes)<=0||page.limits_hit||page.resources_failed||!page.css_rules)return 4;
    int header=-1,hero=-1;
    for(unsigned i=0;i<page.count;i++){
        if(header<0&&!strcmp(page.nodes[i].tag,"header")&&boxes[i].valid)header=(int)i;
        if(hero<0&&!strcmp(page.nodes[i].tag,"h1")&&boxes[i].valid)hero=(int)i;
    }
    if(header<0||hero<0)return 5;
    printf("GitHub public static layout: nodes=%u rules=%u header_h=%d hero_w=%d hero_y=%d hero_font=%u\n",page.count,page.css_rules,boxes[header].h,boxes[hero].w,boxes[hero].y,page.nodes[hero].font_px);
    if(boxes[header].h>120||boxes[hero].w<300||boxes[hero].y>400||page.nodes[hero].font_px<48)return 6;
    puts("PASS public GitHub static layout; visibility/hydration is separately required by native QEMU gate");
    return 0;
}
