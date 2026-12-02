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
    puts("PASS: MiniWeb/4 CSS, hierarchical Flex/Grid, animated color/translate, safe DOM");
    return 0;
}
