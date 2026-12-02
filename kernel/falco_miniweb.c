#include "falco_miniweb.h"
/* No heap, libc, network, embedded interpreter, eval or executable code. */
static char low(char c){return c>='A'&&c<='Z'?(char)(c+32):c;}
static bool alpha(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z');}
static bool space(char c){return c==' '||c=='\t'||c=='\n'||c=='\r';}
static bool eq(const char*a,const char*b){
    while(*a&&*b){if(low(*a++)!=low(*b++))return false;}
    return !*a&&!*b;
}
static bool starts(const char*a,const char*b){
    while(*b){if(low(*a++)!=low(*b++))return false;}
    return true;
}
static void strcopy(char*d,u32 cap,const char*s){
    u32 j=0;while(s[j]&&j+1<cap){d[j]=s[j];j++;}d[j]=0;
}
static void trim(char*s){
    u32 n=0;while(space(s[n]))n++;
    if(n){u32 i=0;while(s[n])s[i++]=s[n++];s[i]=0;}
    u32 l=0;while(s[l])l++;
    while(l&&space(s[l-1]))s[--l]=0;
}
static void slice(char*d,u32 cap,const char*b,const char*e){
    u32 n=0;while(b<e&&n+1<cap)d[n++]=*b++;d[n]=0;trim(d);
}
static bool contains_class(const char*names,const char*klass){
    u32 n=0;const char *p=names;
    while(*p){while(space(*p))p++;const char *b=p;
        while(*p&&!space(*p))p++;
        if(p>b){char token[32];slice(token,sizeof token,b,p);if(eq(token,klass))return true;}
        if(++n>12)break;
    }return false;
}
static const char*find_ci(const char*p,const char*what){
    for(;*p;p++)if(starts(p,what))return p;
    return 0;
}
static u32 hex(char c){
    if(c>='0'&&c<='9')return (u32)(c-'0');
    c=low(c);return c>='a'&&c<='f'?(u32)(c-'a'+10):99;
}
static u32 color(const char*v,u32 previous){
    if(*v=='#'){
        v++;u32 n=0,value=0;
        while(n<6&&hex(v[n])<16){value=(value<<4)|hex(v[n]);n++;}
        if(n==3&&!v[n])return (((value>>8)&15)*17<<16)|(((value>>4)&15)*17<<8)|((value&15)*17);
        if(n==6&&!v[n])return value;
    }
    if(eq(v,"red"))return 0xCF304Bu;
    if(eq(v,"blue"))return 0x285ACC;
    if(eq(v,"green"))return 0x148E68;
    if(eq(v,"white"))return 0xFFFFFFu;
    if(eq(v,"black"))return 0x111111u;
    if(eq(v,"navy"))return 0x131E3Du;
    if(eq(v,"gray")||eq(v,"grey"))return 0x808080u;
    if(eq(v,"orange"))return 0xD98222u;
    if(eq(v,"transparent"))return 0xFFFFFFFFu;
    return previous;
}
static u32 number(const char*s,u32 limit){
    u32 n=0;while(*s>='0'&&*s<='9'){if(n>limit/10u)return limit;n=n*10u+(u32)(*s++-'0');if(n>limit)return limit;}return n;
}
static u32 duration_ms(const char*s){
    u32 whole=number(s,120000u);while(*s>='0'&&*s<='9')s++;
    u32 fraction=0,scale=1;
    if(*s=='.'){s++;while(*s>='0'&&*s<='9'){if(scale<1000u){scale*=10;fraction=fraction*10+(u32)(*s-'0');}s++;}}
    if(eq(s,"ms"))return whole<=120000u?whole:0;
    if(eq(s,"s")&&whole<=120u)return whole*1000u+fraction*1000u/scale;
    return 0;
}
static i16 signed_px(const char*s){
    bool neg=*s=='-';if(neg)s++;i16 v=(i16)number(s,1000u);return neg?-v:v;
}
static u8 columns(const char*s){
    if(starts(s,"repeat(")){u32 n=number(s+7,12);return n?(u8)n:1;}
    u8 n=0;const char*p=s;
    while(*p){while(space(*p))p++;if(!*p)break;n++;while(*p&&!space(*p))p++;if(n>=12)return 12;}
    return n?n:1;
}
static u8 alignment(const char*s){return eq(s,"center")?FMW_CENTER:(eq(s,"end")||eq(s,"flex-end"))?FMW_END:eq(s,"space-between")?FMW_BETWEEN:FMW_START;}
static void animation_short(fmw_node_t*n,const char*v){
    char part[40];const char*p=v;
    while(*p){while(space(*p))p++;const char*b=p;while(*p&&!space(*p))p++;
        slice(part,sizeof part,b,p);if(!part[0])break;
        u32 ms=duration_ms(part);
        if(ms)n->duration=ms;
        else if(eq(part,"infinite"))n->repeat=1;
        else if(!eq(part,"linear")&&!eq(part,"ease")&&!eq(part,"ease-in")&&!eq(part,"ease-out")&&!eq(part,"ease-in-out")&&!eq(part,"forwards")&&!eq(part,"normal")&&!eq(part,"both")&&!eq(part,"1"))strcopy(n->animation,sizeof n->animation,part);
    }
}
static void declarations(fmw_node_t*n,const char*data,u32 len){
    const char*p=data,*end=data+len;
    for(u32 guard=0;guard<32&&p<end;guard++){
        const char*b=p;while(p<end&&*p!=':'&&*p!=';')p++;
        if(p>=end||*p!=':'){while(p<end&&*p!=';')p++;if(p<end)p++;continue;}
        char key[32],value[100];slice(key,sizeof key,b,p++);b=p;
        while(p<end&&*p!=';')p++;
        slice(value,sizeof value,b,p);if(p<end)p++;
        if(eq(key,"color"))n->color=color(value,n->color);
        else if(eq(key,"background")||eq(key,"background-color"))n->bg=color(value,n->bg);
        else if(eq(key,"font-size")){
            u32 px=0;
            for(u32 i=0;value[i]>='0'&&value[i]<='9'&&i<3;i++)px=px*10u+(u32)(value[i]-'0');
            if(px>=10&&px<=72)n->font_px=(u16)px;
        }else if(eq(key,"text-align"))n->align=eq(value,"center")?1:(eq(value,"right")?2:0);
        else if(eq(key,"font-weight"))n->bold=eq(value,"bold")||eq(value,"700");
        else if(eq(key,"display")){
            n->hidden=eq(value,"none");
            n->display=eq(value,"flex")?FMW_FLEX:eq(value,"grid")?FMW_GRID:FMW_BLOCK;
        }else if(eq(key,"flex-direction"))n->column=eq(value,"column");
        else if(eq(key,"flex-wrap"))n->wrap=eq(value,"wrap");
        else if(eq(key,"gap"))n->gap=(u16)number(value,64);
        else if(eq(key,"padding"))n->padding=(u16)number(value,64);
        else if(eq(key,"width")){
            n->width=(u16)number(value,2560);
            u32 l=(u32)k_strlen(value);n->width_pct=l&&value[l-1]=='%';
            if(n->width_pct&&n->width>100)n->width=100;
        }else if(eq(key,"height")||eq(key,"min-height"))n->height=(u16)number(value,2000);
        else if(eq(key,"flex-basis"))n->basis=(u16)number(value,2560);
        else if(eq(key,"flex-grow")||eq(key,"flex"))n->grow=(u8)number(value,16);
        else if(eq(key,"grid-template-columns"))n->grid_cols=columns(value);
        else if(eq(key,"justify-content"))n->justify=alignment(value);
        else if(eq(key,"align-items"))n->items=alignment(value);
        else if(eq(key,"animation"))animation_short(n,value);
        else if(eq(key,"animation-name"))strcopy(n->animation,sizeof n->animation,value);
        else if(eq(key,"animation-duration"))n->duration=duration_ms(value);
        else if(eq(key,"animation-iteration-count"))n->repeat=eq(value,"infinite");
        else if(eq(key,"transform")){
            if(starts(value,"translateX("))n->dx=signed_px(value+11);
            if(starts(value,"translateY("))n->dy=signed_px(value+11);
        }else if(eq(key,"opacity")){
            u32 v=number(value,1);const char*q=value;
            while(*q>='0'&&*q<='9')q++;
            u32 a=0,scale=1;if(*q=='.'){q++;while(*q>='0'&&*q<='9'&&scale<1000){scale*=10;a=a*10+(u32)(*q++-'0');}}
            n->opacity=(u8)(v?255:a*255u/scale);
        }
    }
}
typedef struct{char selector[36];char decl[240];} rule_t;
static rule_t rules[FMW_STYLES];
static u32 rule_count;
static const char *block_end(const char*p,const char*end){
    u32 depth=1;char q=0;
    while(p<end){char ch=*p;if(q){if(ch==q)q=0;}
        else if(ch=='"'||ch==39)q=ch;
        else if(ch=='{'){if(++depth>16)return end;}
        else if(ch=='}'&&--depth==0)return p;
        p++;
    }return end;
}
static void node_defaults(fmw_node_t*n,i16 parent,u32 fg){
    k_memset(n,0,sizeof *n);n->parent=parent;n->color=fg;n->bg=0xffffffffu;
    n->font_px=16;n->gap=8;n->padding=6;n->grid_cols=2;n->opacity=255;
}
static u8 anim_mask(const fmw_node_t*n){
    return (n->color!=0xffffffffu?1:0)|(n->bg!=0xffffffffu?2:0)|
        (n->dx!=32767?4:0)|(n->dy!=32767?8:0)|(n->opacity!=254?16:0);
}
static void parse_keyframes(fmw_page_t*page,const char*name,const char*p,const char*end){
    if(page->anim_count>=FMW_ANIMS||!*name)return;
    fmw_animation_t*a=&page->anims[page->anim_count];
    strcopy(a->name,sizeof a->name,name);
    node_defaults(&a->from,-1,0xffffffffu);node_defaults(&a->to,-1,0xffffffffu);
    a->from.dx=a->from.dy=a->to.dx=a->to.dy=32767;a->from.opacity=a->to.opacity=254;
    while(p<end){
        const char*b=p;while(p<end&&*p!='{')p++;if(p==end)break;
        char key[24];slice(key,sizeof key,b,p++);const char*e=block_end(p,end);
        fmw_node_t*n=eq(key,"from")||eq(key,"0%")?&a->from:eq(key,"to")||eq(key,"100%")?&a->to:0;
        if(n)declarations(n,p,(u32)(e-p));
        p=e<end?e+1:end;
    }
    a->from_mask=anim_mask(&a->from);a->to_mask=anim_mask(&a->to);
    if(a->from_mask||a->to_mask)page->anim_count++;
}
static void parse_css(fmw_page_t*page,const char*begin,const char*end){
    const char*p=begin;
    while(p<end&&rule_count<FMW_STYLES){
        while(p<end&&space(*p))p++;
        if(end-p>=2&&p[0]=='/'&&p[1]=='*'){p+=2;while(end-p>=2&&!(p[0]=='*'&&p[1]=='/'))p++;p=end-p>=2?p+2:end;continue;}
        const char*b=p;
        while(p<end&&*p!='{'&&*p!='}'&&*p!=';')p++;
        if(p>=end)break;
        if(*p!='{'){p++;continue;}
        char selector[100];slice(selector,sizeof selector,b,p++);
        const char*e=block_end(p,end);if(e==end)break;
        if(starts(selector,"@keyframes ")){
            char name[32];strcopy(name,sizeof name,selector+11);trim(name);parse_keyframes(page,name,p,e);
        }else if(selector[0]!='@'){
            /* Handle comma-separated simple selectors independently. */
            const char*s=selector;
            while(*s&&rule_count<FMW_STYLES){
                const char*q=s;while(*q&&*q!=',')q++;
                rule_t*r=&rules[rule_count];slice(r->selector,sizeof r->selector,s,q);
                slice(r->decl,sizeof r->decl,p,e);
                if(r->selector[0]&&r->decl[0])rule_count++;
                s=*q?q+1:q;
            }
        }
        p=e+1;
    }
    page->css_rules=rule_count;
}
static bool select_node(const fmw_node_t*n,const char*s){
    if(s[0]=='#')return eq(n->id,s+1);
    if(s[0]=='.')return contains_class(n->klass,s+1);
    return eq(n->tag,s);
}
static void apply_rules(fmw_node_t*n){
    for(u32 i=0;i<rule_count;i++)if(select_node(n,rules[i].selector))
        declarations(n,rules[i].decl,(u32)k_strlen(rules[i].decl));
}
/* HTML attributes are quoted literals only. This ignores events other than
 * inline onclick, which is parsed but NEVER evaluated as arbitrary JS. */
static void attr(const char*b,const char*end,const char*key,char*out,u32 cap){
    out[0]=0;
    while(b<end){
        while(b<end&&(space(*b)||*b=='/'))b++;
        const char*s=b;
        while(b<end&&(alpha(*b)||*b=='-'||*b=='_'))b++;
        if(b==s){b++;continue;}
        char name[28];slice(name,sizeof name,s,b);
        while(b<end&&space(*b))b++;
        if(b>=end||*b!='=')continue;
        b++;while(b<end&&space(*b))b++;
        if(b>=end)break;
        char q=0;if(*b=='"'||*b==39)q=*b++;
        s=b;
        if(q){while(b<end&&*b!=q)b++;}
        else{while(b<end&&!space(*b)&&*b!='>')b++;}
        if(eq(name,key)){slice(out,cap,s,b);return;}
        if(b<end&&q&&*b==q)b++;
    }
}
static bool is_node(const char*t){
    return eq(t,"h1")||eq(t,"h2")||eq(t,"h3")||eq(t,"p")||eq(t,"div")||
           eq(t,"section")||eq(t,"article")||eq(t,"li")||eq(t,"button")||
           eq(t,"a")||eq(t,"blockquote")||eq(t,"label")||eq(t,"h4")||eq(t,"pre")||eq(t,"code")||eq(t,"main")||eq(t,"header")||eq(t,"footer")||eq(t,"nav")||eq(t,"aside")||eq(t,"ul")||eq(t,"ol")||eq(t,"form");
}
static void push_text(fmw_node_t*n,const char*p,const char*end){
    u32 used=(u32)k_strlen(n->text);
    for(;p<end&&used+1<sizeof n->text;p++){
        if(*p=='&'){
            if(end-p>=5&&starts(p,"&amp;")){n->text[used++]='&';p+=4;continue;}
            if(end-p>=4&&starts(p,"&lt;")){n->text[used++]='<';p+=3;continue;}
            if(end-p>=4&&starts(p,"&gt;")){n->text[used++]='>';p+=3;continue;}
        }
        if(space(*p)){
            if(used&&n->text[used-1]!=' ')n->text[used++]=' ';
        }else if((unsigned char)*p>=32)n->text[used++]=*p;
    }
    n->text[used]=0;
}
/* JS subset: exactly document.getElementById('id').textContent='literal'
 * or document.getElementById('id').style.color='color'.
 * No functions, expressions, timers, fetch, dynamic code or script src. */
static u32 mutate(fmw_page_t*page,const char*js,u32 length){
    if(!js||length>768)return 0;
    const char*prefix="document.getElementById(";
    const char*p=js,*end=js+length;
    u32 changed=0;
    while(p<end&&changed<16){
        const char*b=p;
        while(b<end&&!starts(b,prefix))b++;
        if(b>=end)break;
        p=b+k_strlen(prefix);
        if(p>=end||(*p!=39&&*p!='"')){p++;continue;}
        char quote=*p++;b=p;
        while(p<end&&*p!=quote&&p-b<32)p++;
        char id[32];slice(id,sizeof id,b,p);
        if(p>=end||*p!=quote){p++;continue;}
        p++;if(p>=end||*p++!=')')continue;
        bool text=false,fg=false;
        if(end-p>=12&&starts(p,".textContent")){p+=12;text=true;}
        else if(end-p>=12&&starts(p,".style.color")){p+=12;fg=true;}
        else continue;
        while(p<end&&space(*p))p++;
        if(p>=end||*p++!='=')continue;
        while(p<end&&space(*p))p++;
        if(p>=end||(*p!=39&&*p!='"'))continue;
        quote=*p++;b=p;
        while(p<end&&*p!=quote&&p-b<224)p++;
        if(p>=end||*p!=quote){p++;continue;}
        char value[224];slice(value,sizeof value,b,p);p++;
        for(u32 i=0;i<page->count;i++)if(eq(page->nodes[i].id,id)){
            if(text)strcopy(page->nodes[i].text,sizeof page->nodes[i].text,value);
            if(fg)page->nodes[i].color=color(value,page->nodes[i].color);
            changed++;break;
        }
    }
    return changed;
}
bool falco_miniweb_parse(fmw_page_t*page,const char*html){
    if(!page||!html)return false;
    k_memset(page,0,sizeof *page);page->page_bg=0xFFFFFFu;page->page_fg=0x273346u;
    rule_count=0;node_defaults(&page->root,-1,page->page_fg);page->root.padding=8;
    const char*p=html;
    /* First pass CSS. Limit all scans to input already bounded by host
     * bridge (browser_result has 4096 bytes). Scripts are never executed. */
    for(u32 i=0;p[i]&&i<FMW_HTML_LIMIT-1u;i++)if(p[i]=='<'&&starts(p+i,"<style")){
        const char*open=p+i;while(*open&&*open!='>')open++;
        if(!*open)break;
        open++;
        const char*end=find_ci(open,"</style>");
        if(!end)break;
        parse_css(page,open,end);
        i=(u32)(end-p)+7u;
    }
    char embedded_js[768]={0};u32 jslen=0;i32 cur=-1;u32 depth=0;
    for(u32 i=0;p[i]&&i<FMW_HTML_LIMIT-1u;){
        if(p[i]!='<'){
            const char*b=p+i;while(p[i]&&p[i]!='<'&&i<FMW_HTML_LIMIT-1u)i++;
            if(cur>=0&&(u32)cur<page->count)push_text(&page->nodes[cur],b,p+i);
            continue;
        }
        if(starts(p+i,"<!--")){
            const char*end=find_ci(p+i+4,"-->");if(!end)break;i=(u32)(end-p)+3u;continue;
        }
        const char*tag=p+i+1;bool closing=false;
        if(*tag=='/'){closing=true;tag++;}
        const char*name=tag;while(alpha(*tag)||(*tag>='0'&&*tag<='9'))tag++;
        char node_tag[16];slice(node_tag,sizeof node_tag,name,tag);
        const char*gt=tag;char q=0;
        while(*gt&&(u32)(gt-p)<FMW_HTML_LIMIT){
            if(q){if(*gt==q)q=0;}
            else if(*gt==39||*gt=='"')q=*gt;
            else if(*gt=='>')break;
            gt++;
        }
        if(*gt!='>')break;
        i=(u32)(gt-p)+1u;
        if(eq(node_tag,"style")||eq(node_tag,"script")||eq(node_tag,"title")){
            if(!closing){
                char close[22]="</";u32 n=2;
                for(u32 k=0;node_tag[k]&&n+2<sizeof close;k++)close[n++]=node_tag[k];
                close[n++]='>';close[n]=0;
                const char*end=find_ci(p+i,close);if(!end)break;
                if(eq(node_tag,"script")&&jslen==0){
                    u32 count=(u32)(end-(p+i));if(count>=sizeof embedded_js)count=0;
                    for(u32 k=0;k<count;k++)embedded_js[k]=p[i+k];
                    jslen=count;
                }
                if(eq(node_tag,"title"))slice(page->title,sizeof page->title,p+i,end);
                i=(u32)(end-p)+(u32)k_strlen(close);
            }
            continue;
        }
        if(closing){
            i32 k=cur;while(k>=0&&!eq(page->nodes[k].tag,node_tag))k=page->nodes[k].parent;
            if(k>=0){cur=page->nodes[k].parent;depth=0;for(i32 j=cur;j>=0;j=page->nodes[j].parent)depth++;}
            continue;
        }
        if(eq(node_tag,"body")){
            char style[160];attr(tag,gt,"style",style,sizeof style);
            fmw_node_t body=page->root;body.bg=page->page_bg;body.color=page->page_fg;strcopy(body.tag,sizeof body.tag,"body");
            attr(tag,gt,"class",body.klass,sizeof body.klass);
            apply_rules(&body);
            declarations(&body,style,(u32)k_strlen(style));
            page->root=body;page->page_bg=body.bg;page->page_fg=body.color;continue;
        }
        if(!is_node(node_tag)||page->count>=FMW_NODES||depth>=16)continue;
        i32 parent=cur;cur=(i32)page->count++;depth++;
        fmw_node_t*n=&page->nodes[cur];node_defaults(n,(i16)parent,parent>=0?page->nodes[parent].color:page->page_fg);
        strcopy(n->tag,sizeof n->tag,node_tag);
        strcopy(n->id,sizeof n->id,"");
        if(eq(node_tag,"a"))n->color=0x1767C2u;
        if(eq(node_tag,"button"))n->bg=0xE2EDFFu;
        n->font_px=eq(node_tag,"h1")?34:eq(node_tag,"h2")?26:eq(node_tag,"h3")?22:16;
        n->bold=eq(node_tag,"h1")||eq(node_tag,"h2")||eq(node_tag,"h3");
        n->button=eq(node_tag,"button");
        attr(tag,gt,"id",n->id,sizeof n->id);
        attr(tag,gt,"class",n->klass,sizeof n->klass);
        attr(tag,gt,"onclick",n->onclick,sizeof n->onclick);
        if(eq(node_tag,"a"))attr(tag,gt,"href",n->href,sizeof n->href);
        apply_rules(n);
        char inline_style[160];attr(tag,gt,"style",inline_style,sizeof inline_style);
        declarations(n,inline_style,(u32)k_strlen(inline_style));
        if(n->button)page->buttons++;
        if(gt>tag&&gt[-1]=='/'){cur=parent;depth--;}
    }
    if(jslen)page->js_mutations=mutate(page,embedded_js,jslen);
    return page->count>0;
}
bool falco_miniweb_action(fmw_page_t*page,u32 index){
    if(!page||index>=page->count||!page->nodes[index].onclick[0])return false;
    return mutate(page,page->nodes[index].onclick,(u32)k_strlen(page->nodes[index].onclick))!=0;
}
