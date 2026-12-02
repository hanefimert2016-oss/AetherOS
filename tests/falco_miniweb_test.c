#include "falco_miniweb.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
void k_memset(void *d,u8 v,u32 n){memset(d,v,n);}
i32 k_strlen(const char*s){return (i32)strlen(s);}
static fmw_node_t*node(fmw_page_t*p,const char*id){
    for(u32 i=0;i<p->count;i++)if(strcmp(p->nodes[i].id,id)==0)return &p->nodes[i];
    return NULL;
}
static i32 resource(void*ctx,const char*ref,bool script,char*out,u32 cap){
    (void)ctx;const char*s=0;
    if(!script&&!strcmp(ref,"theme.css"))s="#x{color:#ff0000} p.notice{color:#123456;background-color:#abcdef} #x{font-size:30px}";
    if(script&&!strcmp(ref,"main.js"))s="let number=4;document.getElementById('x').textContent='External: '+number;";
    if(!s||strlen(s)>=cap)return -1;strcpy(out,s);return (i32)strlen(s);
}
int main(void){
    static fmw_page_t page;
    const char *html="<html><head><title>MiniWeb test</title>"
       "<style>.hero {color:#1589c5;font-size:30px;font-weight:bold}"
       "#status {background-color:#ecf0f5;text-align:center}</style>"
       "</head><body style='background-color:#f0f6fc'>"
       "<h1 class='hero'>Hello FalconOS</h1>"
       "<p id='status'>Waiting</p>"
       "<button onclick=\"document.getElementById('status').textContent='Clicked'\">Press</button>"
       "<script>document.getElementById('status').textContent='Loaded';"
       "eval('evil'); fetch('/evil'); </script></body></html>";
    assert(falco_miniweb_parse(&page,html));
    assert(page.count==3 && page.buttons==1);
    assert(strcmp(page.title,"MiniWeb test")==0);
    assert(page.page_bg==0xF0F6FC);
    assert(page.nodes[0].color==0x1589c5);
    assert(page.nodes[0].font_px==30 && page.nodes[0].bold);
    assert(node(&page,"status")->bg==0xECF0F5);
    assert(node(&page,"status")->align==1);
    assert(strcmp(node(&page,"status")->text,"Loaded")==0);
    assert(page.js_mutations==1);
    assert(falco_miniweb_action(&page,2));
    assert(strcmp(node(&page,"status")->text,"Clicked")==0);
    assert(!falco_miniweb_action(&page,1));
    const char *x="<p id='a'>safe</p><script>eval('bad');"
                  "document.cookie='secret';</script>";
    assert(falco_miniweb_parse(&page,x));
    assert(strcmp(node(&page,"a")->text,"safe")==0);
    assert(page.js_mutations==0);
    assert(!falco_miniweb_parse(&page,"<script>alert(1)</script>"));
    assert(falco_miniweb_parse(&page,"<body style=\"color:#ddeeff;background-color:#112233\"><p id=\"bodytext\">Text</p><a id=\"link\" href=\"/docs\">Docs</a></body>"));
    assert(page.page_bg==0x112233 && node(&page,"bodytext")->color==0xddeeff);
    assert(strcmp(node(&page,"link")->href,"/docs")==0);
    assert(falco_miniweb_parse(&page,"<style>.r{display:flex;gap:12px;padding:0}.g{display:grid;grid-template-columns:repeat(2,1fr);gap:8px;padding:0}@keyframes pulse{from{background-color:#000000;transform:translateX(0px)}to{background-color:#ffffff;transform:translateX(20px)}}.anim{animation:pulse 2s infinite}</style><div class='r'><p id='left'>Left</p><p id='right'>Right</p></div><div class='g'><p id='one'>One</p><p id='two'>Two</p><p id='three'>Three</p></div><p class='anim' id='animated'>Animation</p>"));
    static fmw_box_t boxes[FMW_NODES];assert(fmw_layout(&page,640,boxes)>0);
    i32 a=(i32)(node(&page,"left")-page.nodes),b=(i32)(node(&page,"right")-page.nodes);
    assert(page.nodes[a].parent==page.nodes[b].parent&&boxes[a].y==boxes[b].y);
    assert(boxes[b].x>=boxes[a].x+boxes[a].w+12);
    a=(i32)(node(&page,"one")-page.nodes);b=(i32)(node(&page,"two")-page.nodes);i32 d=(i32)(node(&page,"three")-page.nodes);
    assert(boxes[a].y==boxes[b].y&&boxes[d].y>boxes[a].y&&boxes[d].x==boxes[a].x);
    a=(i32)(node(&page,"animated")-page.nodes);fmw_visual_t v=fmw_visual(&page,(u32)a,1000);
    assert(v.dx==10&&v.bg==0x7f7f7fu);assert(fmw_visual(&page,(u32)a,2000).dx==0);
    assert(falco_miniweb_parse(&page,"<p id='count'>0</p><button id='add' onclick='increment()'>Add</button><button id='event'>Add event</button><script>let count=0;function increment(){count+=2;if(count>=2){document.getElementById('count').textContent='Count: '+count;}}document.querySelector('#event').addEventListener('click',increment);</script>"));
    assert(!page.js_errors&&page.func_count==1);
    assert(falco_miniweb_action(&page,1));assert(strcmp(node(&page,"count")->text,"Count: 2")==0);
    assert(falco_miniweb_action(&page,2));assert(strcmp(node(&page,"count")->text,"Count: 4")==0);
    assert(falco_miniweb_parse(&page,"<p id='x'>Safe</p><script>let i=0;while(i<3){i++;}let el=document.getElementById('x');el.textContent='Loops: '+i;el.style.backgroundColor='#abcdef';</script>"));
    assert(!page.js_errors&&strcmp(node(&page,"x")->text,"Loops: 3")==0&&node(&page,"x")->bg==0xabcdefu);
    assert(falco_miniweb_parse(&page,"<p id='x'>Safe</p><script>/* document.getElementById('x').textContent='bad'; */ if(false){document.getElementById('x').textContent='bad';} while(true){} </script>"));
    assert(page.js_errors==1&&strcmp(node(&page,"x")->text,"Safe")==0);
    assert(falco_miniweb_parse_with_resources(&page,"<!-- <link rel='stylesheet' href='ignored'> --><link rel='stylesheet' href='theme.css'><p id='x' class='notice'>Old</p><script src='main.js'></script><script>document.getElementById('x').textContent='After: '+number;</script><script src='missing.js'></script>",resource,0));
    assert(page.resources_loaded==2&&page.resources_failed==1);
    assert(node(&page,"x")->color==0xff0000&&node(&page,"x")->bg==0xabcdef&&node(&page,"x")->font_px==30);
    assert(strcmp(node(&page,"x")->text,"After: 4")==0);
    assert(falco_miniweb_parse(&page,"<style>.outer p{color:#112233}.outer > p{background-color:#abcdef}section > p.note{font-size:32px}</style><div class='outer'><p id='direct'>direct</p><section><p class='note' id='nested'>nested</p></section></div><script>document.querySelector('.outer section > p.note').textContent='DOM selector OK';</script>"));
    assert(node(&page,"direct")->bg==0xabcdefu&&node(&page,"nested")->bg==0xffffffffu);
    assert(node(&page,"nested")->color==0x112233&&node(&page,"nested")->font_px==32);
    assert(!page.js_errors&&!strcmp(node(&page,"nested")->text,"DOM selector OK"));
    const char *responsive="<style>#x{color:#111111}@media screen and (max-width: 600px){#x{color:#222222}}@media (min-width: 601px) and (max-width: 1200px){#x{color:#333333}}@media print{#x{color:#444444}}@media (unknown: 2px){#x{color:#555555}}</style><p id=\'x\'>Responsive</p>";
    assert(falco_miniweb_parse_viewport(&page,responsive,0,0,480)&&node(&page,"x")->color==0x222222u);
    assert(falco_miniweb_parse_viewport(&page,responsive,0,0,900)&&node(&page,"x")->color==0x333333u);
    assert(falco_miniweb_parse_viewport(&page,responsive,0,0,1600)&&node(&page,"x")->color==0x111111u);
    puts("PASS: MiniWeb/7 external CSS/JS, selectors, viewport media queries and bounded DOM actions");
    return 0;
}
