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
    if(!script&&!strcmp(ref,"large.css")){
        const char *tail="body{background-color:#081221;color:#e8f4ff}h1{font-size:clamp(32px,7vw,96px)}";
        if(cap<14000)return -1;memset(out,' ',12000);strcpy(out+12000,tail);return 12000+(i32)strlen(tail);
    }
    if(!script&&!strcmp(ref,"theme.css"))s="#x{color:#ff0000} p.notice{color:#123456;background-color:#abcdef} #x{font-size:30px}";
    if(script&&!strcmp(ref,"main.js"))s="let number=4;document.getElementById('x').textContent='External: '+number;";
    if(!s||strlen(s)>=cap)return -1;strcpy(out,s);return (i32)strlen(s);
}
static u32 work_calls;
static bool stop_work(void){return ++work_calls<5;}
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
    const char *modern="<style>:root{--bg:#0c1424;--ink:#edf6fb;--title:clamp(32px,8vw,92px)}body{background:var(--bg);color:var(--ink)} .hero{max-width:900px;margin-inline:auto;padding:2rem;background:linear-gradient(180deg,#101c30,#182c56)}h1{font-size:var(--title);font-weight:800} .outline{display:block;-webkit-text-stroke:1px #789abc;color:transparent} .cta{background:rgb(245,247,250);border-radius:40px;padding:1rem}</style><body><section class='hero' id='hero'><h1 id='headline'>Born to fly<br><span id='outline' class='outline'>Uçmak için</span></h1><a class='cta' id='cta'>Try FalconOS</a></section></body>";
    assert(falco_miniweb_parse_viewport(&page,modern,0,0,800));
    assert(page.page_bg==0x0c1424&&page.page_fg==0xedf6fb);
    assert(node(&page,"hero")->gradient&&node(&page,"hero")->bg_end==0x182c56&&node(&page,"hero")->padding==32);
    assert(node(&page,"headline")->font_px==64&&node(&page,"headline")->bold);
    assert(node(&page,"outline")->font_px==64&&node(&page,"outline")->stroke&&node(&page,"outline")->stroke_color==0x789abc);
    assert(node(&page,"cta")->radius==40&&node(&page,"cta")->bg==0xf5f7fa);
    assert(fmw_bg_color(0x000000,0xffffff,1,3)==0x7f7f7f);
    char wrapped[32];u32 next=0;assert(fmw_text_line("Uçmak için doğdu",0,5,wrapped,sizeof wrapped,&next)&&!strcmp(wrapped,"Uçmak")&&next==7);
    assert(falco_miniweb_parse_viewport(&page,"<link rel='stylesheet' href='large.css'><body><h1 id='large'>Large stylesheet</h1></body>",resource,0,1000));
    assert(page.resources_loaded==1&&page.page_bg==0x081221&&node(&page,"large")->font_px==70);
    assert(fmw_layout(&page,1000,boxes)>0);
    puts("PASS: MiniWeb/8 CSS variables, responsive length units, gradients, rounded boxes, UTF-8 and stylesheet past the old 8 KiB limit");
    /* Real-world regression pattern found in the public site CSS: the
     * document canvas is light, its hero is a dark layered background,
     * font sizing uses shorthand, and reveal content has reduced-motion
     * fallback. No domain-specific rules are used by the renderer. */
    const char *layered="<style>body{background:#f7f9fc} .shell{max-width:1280px}.hero{max-width:none;min-height:860px;background:radial-gradient(circle at 76% 32%,rgba(47,111,255,.3),transparent 30%),radial-gradient(circle at 20% 80%,rgba(30,86,180,.3),transparent 32%),linear-gradient(135deg,#050b1c 0%,#08142d 52%,#0b2551 100%);color:#eef7f7;display:grid;grid-template-columns:minmax(0, 1fr) minmax(540px, 1.05fr)} .hero h1{font:800 clamp(62px, 6.6vw, 108px)/.91 sans-serif} .reveal{opacity:0;transform:translateY(24px)} .hero a{color:inherit;display:inline-flex}@media(max-width:760px){.hero{grid-template-columns:1fr;min-height:1050px}.hero h1{font-size:55px}}@media(prefers-reduced-motion:reduce){.reveal{opacity:1;transform:none}}</style><body><section id='hero' class='shell hero'><div id='reveal' class='reveal'><h1 id='title'><span id='line'>Born to fly</span></h1><a id='link'>Try it</a></div><div>Other content</div></section></body>";
    assert(falco_miniweb_parse_viewport(&page,layered,0,0,1000));
    assert(page.page_bg==0xf7f9fcu);
    assert(node(&page,"hero")->bg==0x050b1cu&&node(&page,"hero")->bg_end==0x0b2551u&&node(&page,"hero")->gradient);
    assert(node(&page,"hero")->grid_cols==2&&node(&page,"hero")->max_width==0&&node(&page,"hero")->min_height==860);
    assert(node(&page,"title")->font_px==66&&node(&page,"title")->line_height_pct==91&&node(&page,"title")->bold);
    assert(node(&page,"line")->font_px==66&&node(&page,"line")->line_height_pct==91);
    assert(node(&page,"reveal")->opacity==255&&node(&page,"reveal")->dy==0);
    assert(node(&page,"link")->color==0xeef7f7u&&node(&page,"link")->display==FMW_FLEX);
    assert(fmw_layout(&page,1000,boxes)>=860&&boxes[node(&page,"title")-page.nodes].valid);
    assert(falco_miniweb_parse_viewport(&page,layered,0,0,700));
    assert(node(&page,"title")->font_px==55&&node(&page,"hero")->grid_cols==1&&node(&page,"hero")->min_height==1050);
    puts("PASS: real-world CSS shorthand fonts, layered base gradients, compact media, reduced motion, visible heading and inherited link color");
    /* Positioned header and decorative overlays must not become grid
     * children or push the real hero headline out of the first viewport. */
    const char *positioned="<style>body{margin:0}.header{position:absolute;top:0;left:0;z-index:20;width:100%;height:70px;padding:0 max(32px,calc((100vw - 1280px)/2 + 40px));display:flex;gap:10px;align-items:center}.logo{width:80px}.nav{margin-left:auto}.hero{position:relative;min-height:640px;padding:100px 24px 40px;display:grid;grid-template-columns:1fr 1fr;align-items:center;background:#091326;color:#ffffff}.copy h1{font-size:50px;line-height:1.1;margin:16px 0}.visual{position:relative;height:400px;overflow:hidden}.orb{position:absolute;width:300px;height:300px;right:10%;top:5%;background:#223355}.card{width:200px;aspect-ratio:1.25;background:#112244}.fixed{position:fixed;right:8px;bottom:8px;width:20px;height:20px;background:#aabbcc;z-index:99}</style><body><header class='header' id='header'><a class='logo'>Brand</a><nav class='nav'>Navigation</nav></header><main><section class='hero' id='hero'><div class='copy'><h1 id='title'><span id='filled'>Visible title</span><br><em>Subtitle</em></h1><p id='lede'>Readable page content.</p></div><div class='visual' id='visual'><div id='orb' class='orb'></div><div id='card' class='card'>Preview</div></div></section></main><div id='fixed' class='fixed'></div></body>";
    assert(falco_miniweb_parse_viewport(&page,positioned,0,0,1100));
    assert(node(&page,"header")->pad[0]==0&&node(&page,"header")->pad[1]==32&&node(&page,"header")->pos==FMW_ABSOLUTE);
    assert(node(&page,"hero")->pad[0]==100&&node(&page,"hero")->pad[1]==24&&node(&page,"hero")->pad[2]==40);
    assert(fmw_layout_viewport(&page,1100,600,boxes)>=640);
    i32 header=(i32)(node(&page,"header")-page.nodes),hero=(i32)(node(&page,"hero")-page.nodes),title=(i32)(node(&page,"filled")-page.nodes),orb=(i32)(node(&page,"orb")-page.nodes),card=(i32)(node(&page,"card")-page.nodes),fixed=(i32)(node(&page,"fixed")-page.nodes),visual=(i32)(node(&page,"visual")-page.nodes);
    assert(boxes[header].y==0&&boxes[hero].y==0&&boxes[hero].h==640);
    assert(boxes[title].valid&&boxes[title].y<400&&boxes[title].y>=100);
    assert(boxes[card].h==160&&boxes[card].y==boxes[visual].y);
    assert(boxes[orb].x==boxes[visual].x+boxes[visual].w-300-boxes[visual].w/10);
    assert(boxes[orb].y==boxes[visual].y+20);
    assert(boxes[fixed].x==1072&&boxes[fixed].y==572);
    static u16 order[FMW_NODES];fmw_paint_order(&page,order);i32 hi=-1,he=-1;
    for(u32 k=0;k<page.count;k++){if(order[k]==header)hi=(i32)k;if(order[k]==hero)he=(i32)k;}
    assert(hi>he&&order[page.count-1]==fixed);
    assert(fmw_corner_inset(0,80,40)>0&&fmw_corner_inset(40,80,40)==0);
    next=0;assert(fmw_text_line_px("Visible title",0,100,20,wrapped,sizeof wrapped,&next)&&!strcmp(wrapped,"Visible"));
    assert(falco_miniweb_parse_viewport(&page,"<style>#box{font-size:20px;padding:1em 2em;margin-left:max(16px,calc((100vw - 1280px)/2 + 40px));width:clamp(100px,calc(100vw - 100px),900px)}</style><div id='box'>Box</div>",0,0,700));
    assert(node(&page,"box")->pad[0]==20&&node(&page,"box")->pad[1]==40&&node(&page,"box")->margin_left==16&&node(&page,"box")->width==600);
    assert(falco_miniweb_parse_viewport(&page,"<style>#box{padding-left:max(32px,calc((100vw - 1280px)/2 + 40px))}</style><div id='box'>Box</div>",0,0,1440));
    assert(node(&page,"box")->pad[3]==120);
    puts("PASS: absolute/fixed layout, containing blocks, layering, asymmetric padding, signed calc, intrinsic flex, visible heading and pixel-width wrapping");
    const char*vector="<style>#mark{width:32px}#ghost{background:rgba(255,255,255,.06)}.word{font-size:18px}</style><div id='ghost'><svg id='mark' viewBox='0 0 42 42'><path d='M7 10.5 34 6 23 17.5l12 1.8L14 36l4.4-14.2L7 10.5Z' fill='#8abaff'/><path d='M18 22L23 18L14 36Z' fill='white' opacity='.85'/></svg><span id='word' class='word'>Falcon<span id='suffix'>OS</span></span></div>";
    assert(falco_miniweb_parse(&page,vector));
    assert(node(&page,"ghost")->bg_alpha==15&&node(&page,"mark")->svg_count==2);
    assert(node(&page,"mark")->svg[0].color==0x8abaffu);
    assert(fmw_svg_contains(&node(&page,"mark")->svg[0],20*16,18*16));
    assert(!fmw_svg_contains(&node(&page,"mark")->svg[0],1,1));
    assert(fmw_layout_viewport(&page,800,600,boxes)>0);
    i32 word=(i32)(node(&page,"word")-page.nodes),suffix=(i32)(node(&page,"suffix")-page.nodes);
    assert(boxes[word].valid&&boxes[suffix].valid&&boxes[word].y==boxes[suffix].y&&boxes[suffix].x>boxes[word].x);
    puts("PASS bounded SVG polygon, translucent backgrounds and inline word fragments");
    /* Weighted/fixed/minmax tracks and auto-repeat, using actual boxes. */
    const char*tracks="<style>body{margin:0}#g{display:grid;width:800px;gap:10px;grid-template-columns:180px 1fr 2fr}#g p{height:24px}</style><div id='g'><p id='a'>A</p><p id='b'>B</p><p id='c'>C</p><p id='d'>D</p></div>";
    assert(falco_miniweb_parse_viewport(&page,tracks,0,0,1000));
    assert(fmw_layout_viewport(&page,1000,600,boxes)>0);
    i32 ia=(i32)(node(&page,"a")-page.nodes),ib=(i32)(node(&page,"b")-page.nodes),ic=(i32)(node(&page,"c")-page.nodes),id=(i32)(node(&page,"d")-page.nodes);
    assert(boxes[ia].w==180&&boxes[ib].w==200&&boxes[ic].w==400);
    assert(boxes[ib].x==190&&boxes[ic].x==400&&boxes[id].x==0&&boxes[id].w==180&&boxes[id].y==34);
    const char*minimum="<style>body{margin:0}#g{display:grid;grid-template-columns:minmax(0,1fr) minmax(540px,1.05fr);gap:20px}#g p{height:20px}</style><div id='g'><p id='a'>A</p><p id='b'>B</p></div>";
    assert(falco_miniweb_parse_viewport(&page,minimum,0,0,1000));
    assert(fmw_layout_viewport(&page,1000,600,boxes)>0);
    ia=(i32)(node(&page,"a")-page.nodes);ib=(i32)(node(&page,"b")-page.nodes);
    assert(boxes[ia].w==440&&boxes[ib].w==540&&boxes[ib].x==460);
    const char*repeat="<style>body{margin:0}#g{display:grid;grid-template-columns:repeat(2,100px 1fr);gap:10px}#g p{height:20px}</style><div id='g'><p id='a'>A</p><p id='b'>B</p><p id='c'>C</p><p id='d'>D</p></div>";
    assert(falco_miniweb_parse_viewport(&page,repeat,0,0,630));
    assert(node(&page,"g")->grid_cols==4&&fmw_layout_viewport(&page,630,600,boxes)>0);
    ia=(i32)(node(&page,"a")-page.nodes);ib=(i32)(node(&page,"b")-page.nodes);ic=(i32)(node(&page,"c")-page.nodes);id=(i32)(node(&page,"d")-page.nodes);
    assert(boxes[ia].w==100&&boxes[ib].w==200&&boxes[ic].w==100&&boxes[id].w==200);
    const char*automatic="<style>body{margin:0}#g{display:grid;grid-template-columns:repeat(auto-fit,minmax(180px,1fr));gap:10px}#g p{height:20px}</style><div id='g'><p id='a'>A</p><p id='b'>B</p><p id='c'>C</p></div>";
    assert(falco_miniweb_parse_viewport(&page,automatic,0,0,600));
    assert(fmw_layout_viewport(&page,600,600,boxes)>0);
    ia=(i32)(node(&page,"a")-page.nodes);ib=(i32)(node(&page,"b")-page.nodes);ic=(i32)(node(&page,"c")-page.nodes);
    assert(boxes[ia].w==193&&boxes[ib].x==203&&boxes[ic].x==406&&boxes[ic].w==194);
    assert(fmw_layout_viewport(&page,360,600,boxes)>0);
    assert(boxes[ia].w==360&&boxes[ib].x==0&&boxes[ib].y==30);
    assert(falco_miniweb_parse(&page,"<style>#g{display:grid;grid-template-columns:120px 1fr;grid-template-columns:repeat(999,1fr)}</style><div id='g'><p>A</p></div>"));
    assert(node(&page,"g")->grid_cols==2&&node(&page,"g")->grid_tracks[0].base==120);
    puts("PASS: weighted CSS Grid tracks, fixed and flexible minima, numeric repeat, responsive auto-fit and invalid declaration retention");
    work_calls=0;fmw_set_work_hook(stop_work);
    assert(!falco_miniweb_parse(&page,"<body><div><p>Cancel test</p></div><p>More</p></body>"));
    assert(work_calls>=5);fmw_set_work_hook(0);
    assert(falco_miniweb_parse(&page,"<p id='recovered'>Recovered</p>"));
    assert(!strcmp(node(&page,"recovered")->text,"Recovered"));
    puts("PASS: cancellable MiniWeb parse and recovery");
    static char big[4u*1024u*1024u];u32 used=0;
    strcpy(big,"<html><head><style>");used=(u32)strlen(big);
    for(u32 j=0;j<1200;j++)used+=(u32)sprintf(big+used,".c%u{color:#123456;padding:0}",j);
    strcpy(big+used,"</style></head><body>");used+=(u32)strlen(big+used);
    memset(big+used,' ',3u*1024u*1024u);used+=3u*1024u*1024u;
    for(u32 j=0;j<800;j++)used+=(u32)sprintf(big+used,"<p id='n%u' class='c%u'>Text %u</p>",j,j,j);
    strcpy(big+used,"<p id='large-tail'>After old HTML limit</p><script>");used+=(u32)strlen(big+used);
    memset(big+used,' ',140000);used+=140000;
    strcpy(big+used,"document.getElementById('large-tail').textContent='Long script passed';</script></body></html>");
    assert(falco_miniweb_parse(&page,big)&&page.count==801&&page.css_rules==1200);
    assert(node(&page,"n799")->color==0x123456);
    assert(!strcmp(node(&page,"large-tail")->text,"Long script passed"));
    puts("PASS: HTML beyond 3 MiB, >1024 CSS rules, >768 nodes, inline JS beyond 128 KiB");
    assert(falco_miniweb_parse(&page,"<video id='v' controls autoplay><source src='/clip.mp4'></video><audio id='a' src='/song.aac'></audio><iframe id='y' src='https://www.youtube.com/embed/M7lc1UVf-VE'><script>document.getElementById('v').textContent='fake';</script></iframe><p id='after'>After media</p>"));
    assert(!strcmp(node(&page,"v")->href,"/clip.mp4")&&node(&page,"v")->button);
    assert(!strcmp(node(&page,"a")->href,"/song.aac"));
    assert(!strcmp(node(&page,"y")->href,"https://www.youtube.com/embed/M7lc1UVf-VE"));
    assert(!strcmp(node(&page,"after")->text,"After media")&&!strstr(node(&page,"v")->text,"fake"));
    assert(fmw_layout_viewport(&page,800,600,boxes)>0);
    puts("PASS: explicit video/audio sources and inert YouTube embed links; no autoplay");
    assert(falco_miniweb_parse(&page,"<iframe id='local' src='https://example.com/' srcdoc='&lt;p&gt;inline&lt;/p&gt;'></iframe>"));
    assert(!node(&page,"local")->href[0]);
    puts("PASS: unsupported srcdoc never fetches fallback URL");
    static char heavy[1024u*1024u];used=(u32)sprintf(heavy,"<style>");
    for(u32 j=0;j<6000;j++)used+=(u32)sprintf(heavy+used,".heavy%u{color:#123456}",j);
    used+=(u32)sprintf(heavy+used,"</style><template>");
    for(u32 j=0;j<5000;j++)used+=(u32)sprintf(heavy+used,"<div>Inert template</div>");
    used+=(u32)sprintf(heavy+used,"</template><main>");
    for(u32 j=0;j<32;j++)used+=(u32)sprintf(heavy+used,"<div>");
    for(u32 j=0;j<3000;j++)used+=(u32)sprintf(heavy+used,"<p id='heavy%u' class='heavy%u'>Item %u</p>",j,j,j);
    for(u32 j=0;j<32;j++)used+=(u32)sprintf(heavy+used,"</div>");
    used+=(u32)sprintf(heavy+used,"<p hidden id='hidden'>Invisible</p><p id='tail' class='heavy5999'>End of heavy page</p></main>");
    assert(falco_miniweb_parse(&page,heavy));
    assert(page.count==3035&&page.css_rules==6000&&!page.limits_hit);
    assert(node(&page,"heavy2999")->color==0x123456&&node(&page,"tail")->color==0x123456);
    assert(node(&page,"hidden")->hidden);
    assert(fmw_layout_viewport(&page,1024,768,boxes)>0);
    assert(boxes[node(&page,"tail")-page.nodes].valid&&!boxes[node(&page,"hidden")-page.nodes].valid);
    fmw_paint_order(&page,order);assert(order[page.count-1]==page.count-1);
    puts("PASS heavy DOM: 3000 content nodes, 6000 CSS rules, 32 deep wrappers, inert templates, hidden nodes, layout and paint order");
    assert(falco_miniweb_parse(&page,"<main><p>Visible content</p><script type='module' src='x.js'></script></main>"));
    assert(page.module_scripts==1&&!page.limits_hit);
    assert(falco_miniweb_parse(&page,"<details><summary id='summary'>Menu</summary><div id='inside'>Hidden</div><p hidden id='always'>Still hidden</p></details><p id='after'>After</p>"));
    assert(node(&page,"inside")->hidden&&node(&page,"always")->hidden);
    assert(falco_miniweb_action(&page,(u32)(node(&page,"summary")-page.nodes)));
    assert(!node(&page,"inside")->hidden&&node(&page,"always")->hidden);
    assert(falco_miniweb_action(&page,(u32)(node(&page,"summary")-page.nodes))&&node(&page,"inside")->hidden);
    assert(falco_miniweb_parse(&page,"<p id='target'>Old</p><script>let text='abc';let n=0;for(let i=0;i<text.length;i++){n+=2;}document.getElementById('target').textContent='Loop '+n;</script>"));
    assert(!strcmp(node(&page,"target")->text,"Loop 6")&&!page.js_errors);
    assert(falco_miniweb_parse(&page,"<style>.a{color:#111111}.b{color:#222222}</style><p class='a b' id='last'>cascade</p>")&&node(&page,"last")->color==0x222222);
    puts("PASS indexed CSS source-order tie, native collapsed details, bounded for loops and string length");
    assert(falco_miniweb_parse_viewport(&page,"<style>@media (max-width:1px), (prefers-color-scheme: light){#media{color:#123456}} @media (forced-colors: active){#media{color:#ff0000}} @media (prefers-contrast: no-preference){#media{font-size:22px}}</style><p id='media'>Media</p>",0,0,960));
    assert(node(&page,"media")->color==0x123456&&node(&page,"media")->font_px==22);
    puts("PASS CSS media query lists, color scheme and contrast");
    const char*modern_css="<html data-color-mode='light'><head><style>html[data-color-mode=light]{--fg:#123456;--canvas:#182438} @layer base{body{background:var(--canvas);color:var(--fg)} .nav{display:flex;gap:8px} .nav [data-role~=menu]{font-size:20px} .nav [data-title='A, B']{color:#abcdef} .nav :is(.first,.last){padding-inline:4px}} @media(min-width:48rem){.nav{gap:16px}} [data-role^=menu]:not(.disabled){background:#234567} [data-role$=item]{font-weight:bold}</style></head><body><nav class='nav' id='nav'><button id='a' class='first' data-role='menu item' data-title='A, B'>Products</button><button id='b' class='last disabled' data-role='menu item'>Developers</button></nav></body></html>";
    assert(falco_miniweb_parse_viewport(&page,modern_css,0,0,960));
    assert(page.page_bg==0x182438&&page.page_fg==0x123456&&node(&page,"nav")->display==FMW_FLEX&&node(&page,"nav")->gap==16);
    assert(node(&page,"a")->font_px==20&&node(&page,"a")->color==0xabcdef&&node(&page,"a")->bg==0x234567&&node(&page,"a")->bold&&node(&page,"a")->pad[1]==4);
    assert(node(&page,"b")->bg!=0x234567&&node(&page,"b")->bold);
    assert(fmw_selector_score(&page,(i32)(node(&page,"a")-page.nodes),"html[data-color-mode=light] > body .nav > button[data-title=\"A, B\"]")>=0);
    assert(fmw_layout_viewport(&page,960,600,boxes)>0);assert(boxes[node(&page,"a")-page.nodes].y==boxes[node(&page,"b")-page.nodes].y);
    puts("PASS modern attributes, root-scoped variables, layer rule parsing, rem media, functional selectors and horizontal menu");
    static char mega_css[4u*1024u*1024u];used=(u32)sprintf(mega_css,"<style>");
    for(u32 j=0;j<24000;j++)used+=(u32)sprintf(mega_css+used,".unused%u,.x%u{color:#123456}",j,j);
    used+=(u32)sprintf(mega_css+used,"#final[data-ready=yes]{color:#abcdef;font-size:42px}</style><h1 id='final' data-ready='yes'>Visible hero</h1>");
    assert(falco_miniweb_parse(&page,mega_css)&&page.css_rules==48001&&!page.css_limits&&!page.limits_hit);
    assert(node(&page,"final")->color==0xabcdef&&node(&page,"final")->font_px==42);
    assert(fmw_layout_viewport(&page,960,600,boxes)>0&&boxes[node(&page,"final")-page.nodes].valid);
    puts("PASS 48001 CSS rules, shared declaration storage and final matching hero style");
    const char*range_grid="<style>body{margin:0;--outer:12px}.bar{height:68px;display:block}@media(width>=63.25rem){.bar{display:flex}} @media(width<=1011.98px){.bar{height:300px}} #g{display:grid;grid-template-columns:repeat(12,minmax(0,1fr));gap:0;--fg:#123456} .hero{grid-column:auto/span 12;color:var(--fg);font-size:56px;width:100%;width:broken(10px)} .hero.reveal{opacity:1!important} .hero{opacity:0} .hero p{color:var(--fg)} .next{grid-column:auto/span 6}</style><div class='bar' id='bar'><p>A</p><p>B</p></div><div id='g'><div class='hero' id='hero' style='opacity:0'><p id='title'>Heading</p></div><p class='next' id='n1'>One</p><p class='next' id='n2'>Two</p></div>";
    assert(falco_miniweb_parse_viewport(&page,range_grid,0,0,1150));
    assert(node(&page,"bar")->display==FMW_FLEX&&node(&page,"bar")->height==68);
    assert(node(&page,"hero")->grid_span==12&&node(&page,"hero")->width_pct&&node(&page,"hero")->width==100&&node(&page,"title")->color==0x123456&&node(&page,"hero")->opacity==0);
    assert(fmw_layout_viewport(&page,1150,530,boxes)>0&&boxes[node(&page,"hero")-page.nodes].w==1150);
    assert(boxes[node(&page,"n1")-page.nodes].y==boxes[node(&page,"n2")-page.nodes].y&&boxes[node(&page,"n1")-page.nodes].w+boxes[node(&page,"n2")-page.nodes].w==1150&&boxes[node(&page,"n1")-page.nodes].w>=570&&boxes[node(&page,"n1")-page.nodes].w<=580);
    u32 hero_idx=(u32)(node(&page,"hero")-page.nodes);assert(fmw_render_update(&page,hero_idx,"hero","hero reveal",false,"opacity: 0;"));assert(fmw_render_restyle(&page));assert(node(&page,"hero")->opacity==255);
    assert(fmw_render_update(&page,hero_idx,"hero","hero",false,"opacity: 1;"));assert(fmw_render_restyle(&page));assert(node(&page,"hero")->opacity==255);
    assert(fmw_render_update(&page,hero_idx,"hero","hero",false,""));assert(fmw_render_restyle(&page));assert(node(&page,"hero")->opacity==0);
    puts("PASS range breakpoints, scoped variables, full-width grid span, invalid width retention, important cascade and real style recascade");
    assert(falco_miniweb_parse_viewport(&page,"<style>test-app[data-state=ready] > h1{font-size:48px;color:#123456}</style><test-app id='wrapper' data-state='ready'><h1 id='real-hero'>Heading</h1></test-app>",0,0,1150));
    assert(!strcmp(node(&page,"wrapper")->tag,"test-app")&&node(&page,"real-hero")->parent==node(&page,"wrapper")-page.nodes&&node(&page,"real-hero")->font_px==48&&node(&page,"real-hero")->color==0x123456);
    puts("PASS native custom element ancestry and scoped CSS selector");
    return 0;
}
