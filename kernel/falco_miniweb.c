#include "falco_miniweb.h"
#ifdef FALCON_QUICKJS_WORKER
#include "../workers/falco_js_abi.h"
#endif
static bool (*work_hook)(void);
void fmw_set_work_hook(bool (*hook)(void)){work_hook=hook;}
static bool work_ok(void){return !work_hook||work_hook();}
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
        if(p>b){char token[128];if(p-b>=sizeof token)continue;slice(token,sizeof token,b,p);if(eq(token,klass))return true;}
        if(++n>32)break;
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
static u32 css_viewport=1024;
static u32 css_root_px=16;
static fmw_node_t css_html;
static char css_html_attrs[1024],css_body_attrs[1024],css_node_attrs[FMW_NODES][384];
static bool attr_present(const char*,const char*,const char*);
static void attr(const char*,const char*,const char*,char*,u32);
/* Custom declarations reference immutable stylesheet or inline source spans.
 * Lookup is hashed by exact name and scope, with DOM inheritance. */
#define CUSTOM_SLOTS 32768u
typedef struct {const char*name,*value;u32 hash;u16 name_len,value_len;i16 scope;u8 used,important;} custom_t;
static custom_t custom[CUSTOM_SLOTS];
static u32 custom_count;
static i32 css_scope=-2;
static fmw_page_t*css_page;
static bool custom_overflow;
static char css_inline[FMW_NODES][384],css_html_inline[512],css_body_inline[512];
static u8 css_hidden_attrs[FMW_NODES];
static u32 custom_hash(const char*name,u32 n,i32 scope){u32 h=2166136261u^(u32)(scope+3);for(u32 i=0;i<n;i++)h=(h^(u8)name[i])*16777619u;return h;}
static custom_t*custom_slot(const char*name,u32 n,i32 scope,bool insert){
    u32 h=custom_hash(name,n,scope),at=h&(CUSTOM_SLOTS-1u);
    for(u32 probe=0;probe<CUSTOM_SLOTS;probe++,at=(at+1u)&(CUSTOM_SLOTS-1u)){
        custom_t*c=&custom[at];if(!c->used)return insert?c:0;
        if(c->hash!=h||c->scope!=scope||c->name_len!=n)continue;
        u32 j=0;while(j<n&&c->name[j]==name[j])j++;if(j==n)return c;
    }return 0;
}
static void custom_set(const char*name,const char*name_end,const char*value,const char*value_end,bool important){
    while(name<name_end&&space(*name))name++;while(name_end>name&&space(name_end[-1]))name_end--;
    while(value<value_end&&space(*value))value++;while(value_end>value&&space(value_end[-1]))value_end--;
    u32 n=(u32)(name_end-name),len=(u32)(value_end-value);if(n<3||n>127||name[0]!='-'||name[1]!='-'||len>=512)return;
    custom_t*c=custom_slot(name,n,css_scope,true);if(!c){custom_overflow=true;return;}
    if(c->used&&c->important&&!important)return;
    if(!c->used){if(custom_count>=CUSTOM_SLOTS*3u/4u){custom_overflow=true;return;}custom_count++;}
    *c=(custom_t){name,value,custom_hash(name,n,css_scope),(u16)n,(u16)len,(i16)css_scope,1,important};
}
static const custom_t*custom_get(const char*name,i32 scope){
    u32 n=(u32)k_strlen(name);for(u32 depth=0;scope>=-2&&depth<=FMW_DEPTH+2u;depth++){
        custom_t*c=custom_slot(name,n,scope,false);if(c)return c;
        scope=scope==-2?-3:scope==-1?-2:css_page->nodes[scope].parent;
    }return 0;
}
static bool expand_vars_at(const char*src,char*out,u32 cap,u32 depth,i32 scope){
    if(depth>12||!cap)return false;u32 at=0;
    while(*src){
        if(starts(src,"var(")){
            const char*b=src+4,*q=b,*comma=0;u32 nest=1;
            while(*q&&nest){if(*q=='(')nest++;else if(*q==')'){if(!--nest)break;}else if(*q==','&&nest==1&&!comma)comma=q;q++;}
            if(!*q)return false;char name[128],fallback[512],resolved[512],raw[512];slice(name,sizeof name,b,comma?comma:q);
            const custom_t*v=custom_get(name,scope);bool ok=false;
            if(v){for(u32 i=0;i<v->value_len;i++)raw[i]=v->value[i];raw[v->value_len]=0;ok=expand_vars_at(raw,resolved,sizeof resolved,depth+1,v->scope);}
            if(!ok&&comma){slice(fallback,sizeof fallback,comma+1,q);ok=expand_vars_at(fallback,resolved,sizeof resolved,depth+1,scope);}
            if(!ok)return false;u32 n=(u32)k_strlen(resolved);if(n>=cap-at)return false;
            for(u32 i=0;i<n;i++)out[at++]=resolved[i];src=q+1;
        }else {if(at+1>=cap)return false;out[at++]=*src++;}
    }out[at]=0;return true;
}
static bool expand_vars(const char*src,char*out,u32 cap,u32 depth){return expand_vars_at(src,out,cap,depth,css_scope);}
static u32 color(const char*v,u32 previous){
    if(*v=='#'){
        v++;u32 n=0,value=0;
        while(n<8&&hex(v[n])<16){value=(value<<4)|hex(v[n]);n++;}
        if(n==8&&!v[n])return value>>8;
        if(n==4&&!v[n])return (((value>>12)&15)*17<<16)|(((value>>8)&15)*17<<8)|(((value>>4)&15)*17);
        if(n==3&&!v[n])return (((value>>8)&15)*17<<16)|(((value>>4)&15)*17<<8)|((value&15)*17);
        if(n==6&&!v[n])return value;
    }
    if(starts(v,"rgb(")||starts(v,"rgba(")){
        const char*p=v+(starts(v,"rgba(")?5:4);u32 channels[3];
        for(u32 i=0;i<3;i++){
            while(space(*p)||*p==',')p++;if(*p<'0'||*p>'9')return previous;
            u32 n=0;while(*p>='0'&&*p<='9'){n=n*10u+(u32)(*p++-'0');if(n>255)return previous;}
            if(*p=='%'){if(n>100)return previous;n=n*255u/100u;p++;}channels[i]=n;
        }return channels[0]<<16|channels[1]<<8|channels[2];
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
/* Bounded CSS length subset: pixels, rem/em, viewport widths and clamp().
 * No unsupported expressions are silently treated as pixels. */
static i32 css_length(const char*s,u32 em,u32 limit,u32 depth);
/* Bounded signed arithmetic for common calc() lengths. Each intermediate
 * retains its sign; final negative lengths are rejected by the caller. */
static void calc_space(const char**p){while(space(**p))(*p)++;}
static bool calc_expr(const char**,u32,u32,i64*,bool*);
static bool calc_term(const char**p,u32 em,u32 depth,i64*out,bool*dimension){
    if(depth>8)return false;calc_space(p);
    bool neg=false;if(**p=='+'||**p=='-'){neg=**p=='-';(*p)++;}
    calc_space(p);
    if(starts(*p,"calc(")){*p+=5;if(!calc_expr(p,em,depth+1,out,dimension))return false;calc_space(p);if(**p!=')')return false;(*p)++;if(neg)*out=-*out;return true;}
    if(starts(*p,"min(")||starts(*p,"max(")||starts(*p,"clamp(")){
        bool clamp=starts(*p,"clamp("),minimum=starts(*p,"min(");*p+=clamp?6:4;
        i64 values[3];bool dims[3];u32 count=clamp?3:2;
        for(u32 j=0;j<count;j++){if(!calc_expr(p,em,depth+1,&values[j],&dims[j]))return false;calc_space(p);if(**p!=(j+1<count?',':')'))return false;(*p)++;if(j&&dims[j]!=dims[0])return false;}
        *dimension=dims[0];*out=clamp?(values[1]<values[0]?values[0]:values[1]>values[2]?values[2]:values[1]):minimum?(values[0]<values[1]?values[0]:values[1]):(values[0]>values[1]?values[0]:values[1]);if(neg)*out=-*out;return true;
    }
    if(**p=='('){
        (*p)++;if(!calc_expr(p,em,depth+1,out,dimension))return false;calc_space(p);
        if(**p!=')')return false;(*p)++;if(neg)*out=-*out;return true;
    }
    u32 whole=0,frac=0,scale=1;bool digits=false;
    while(**p>='0'&&**p<='9'){digits=true;whole=whole*10u+(u32)(*(*p)++-'0');if(whole>100000)return false;}
    if(**p=='.'){(*p)++;while(**p>='0'&&**p<='9'){digits=true;if(scale<1000){frac=frac*10u+(u32)(**p-'0');scale*=10;}(*p)++;}}
    if(!digits)return false;
    i64 value=(i64)whole*1000+(i64)frac*1000/scale;
    *dimension=true;
    if(starts(*p,"rem")){value*=css_root_px;*p+=3;}
    else if(starts(*p,"em")){value*=em;*p+=2;}
    else if(starts(*p,"vw")){value=value*css_viewport/100;*p+=2;}
    else if(starts(*p,"px"))*p+=2;
    else if(**p=='%'){value=value*em/100;(*p)++;}
    else *dimension=false;
    if(value>1000000000ll)return false;*out=neg?-value:value;return true;
}
static bool calc_product(const char**p,u32 em,u32 depth,i64*out,bool*dimension){
    if(!calc_term(p,em,depth,out,dimension))return false;
    for(u32 i=0;i<16;i++){
        calc_space(p);char op=**p;if(op!='*'&&op!='/')return true;(*p)++;
        i64 b;bool bd;if(!calc_term(p,em,depth,&b,&bd))return false;
        if(op=='*'){if(*dimension&&bd)return false;*out=*out*b/1000;*dimension=*dimension||bd;}
        else {if(bd||!b)return false;*out=*out*1000/b;}
        if(*out>1000000000ll||*out< -1000000000ll)return false;
    }return false;
}
static bool calc_expr(const char**p,u32 em,u32 depth,i64*out,bool*dimension){
    if(!calc_product(p,em,depth,out,dimension))return false;
    for(u32 i=0;i<16;i++){
        calc_space(p);char op=**p;if(op!='+'&&op!='-')return true;(*p)++;
        i64 b;bool bd;if(!calc_product(p,em,depth,&b,&bd)||bd!=*dimension)return false;
        *out=op=='+'?*out+b:*out-b;
        if(*out>1000000000ll||*out< -1000000000ll)return false;
    }return false;
}
static bool calc_length_signed(const char*s,u32 em,i32*out){
    const char*p=s+5;i64 value;bool dimension;
    if(!calc_expr(&p,em,0,&value,&dimension)||!dimension)return false;
    calc_space(&p);if(*p!=')')return false;p++;calc_space(&p);if(*p)return false;
    *out=(i32)(value/1000);return true;
}
static i32 css_length(const char*s,u32 em,u32 limit,u32 depth){
    if(depth>4)return -1;
    while(space(*s))s++;
    if(starts(s,"calc(")){
        i32 value;if(!calc_length_signed(s,em,&value)||value<0)return -1;
        return value>(i32)limit?(i32)limit:value;
    }
    if(starts(s,"clamp(")||starts(s,"min(")||starts(s,"max(")){
        bool clamp=starts(s,"clamp("),minimum=starts(s,"min(");
        const char*p=s+(clamp?6:4);i32 values[3];u32 count=0;
        while(count<3){
            const char*b=p;u32 nest=0;while(*p){if(*p=='(')nest++;else if(*p==')'){if(!nest)break;nest--;}else if(*p==','&&!nest)break;p++;}
            char part[128];slice(part,sizeof part,b,p);
            /* calc() is allowed to be negative inside min/max/clamp.
             * Evaluate the selection first; reject negative final lengths. */
            if(starts(part,"calc(")){if(!calc_length_signed(part,em,&values[count]))return -1;}
            else {values[count]=css_length(part,em,limit,depth+1);if(values[count]<0)return -1;}
            count++;
            if(*p==')')break;if(*p!=',')return -1;p++;
        }
        i32 result=-1;
        if(clamp&&count==3){i32 n=values[1]<values[2]?values[1]:values[2];result=n>values[0]?n:values[0];}
        else if(!clamp&&count==2)result=minimum?(values[0]<values[1]?values[0]:values[1]):(values[0]>values[1]?values[0]:values[1]);
        if(result<0)return -1;return result>(i32)limit?(i32)limit:result;
    }
    u32 whole=0,frac=0,scale=1;bool digit=false;
    while(*s>='0'&&*s<='9'){digit=true;whole=whole*10+(u32)(*s++-'0');if(whole>10000)return -1;}
    if(*s=='.'){s++;while(*s>='0'&&*s<='9'){digit=true;if(scale<1000){frac=frac*10+(u32)(*s-'0');scale*=10;}s++;}}
    if(!digit)return -1;
    u32 multiplier=1,div=1;
    if(eq(s,"rem"))multiplier=css_root_px;
    else if(eq(s,"em"))multiplier=em;
    else if(eq(s,"vw")){multiplier=css_viewport;div=100;}
    else if(eq(s,"ch")){multiplier=em*55u;div=100;}
    else if(eq(s,"%")){multiplier=em;div=100;}
    else if(!eq(s,"px")&&*s&& !eq(s,"0"))return -1;
    u64 result=(u64)(whole*scale+frac)*multiplier/(scale*div);
    return (i32)(result>limit?limit:result);
}
static u32 length_or(const char*s,u32 em,u32 max,u32 old){i32 n=css_length(s,em,max,0);return n<0?old:(u32)n;}
static u8 color_alpha(const char*v){
    if(eq(v,"transparent")||eq(v,"none"))return 0;
    if(!starts(v,"rgba("))return 255;
    const char*p=v+5;u32 comma=0;
    while(*p&&*p!=')'&&comma<3){if(*p==',')comma++;p++;}
    if(comma!=3)return 255;
    while(space(*p))p++;
    u32 whole=0,frac=0,scale=1;
    while(*p>='0'&&*p<='9'){whole=whole*10u+(u32)(*p++-'0');if(whole>100)return 255;}
    if(*p=='.'){p++;while(*p>='0'&&*p<='9'){if(scale<1000){frac=frac*10u+(u32)(*p-'0');scale*=10u;}p++;}}
    while(space(*p))p++;
    if(*p=='%'){u32 pct=whole*scale+frac;return (u8)(pct>=100u*scale?255:pct*255u/(100u*scale));}
    return (u8)(whole>=1?255:frac*255u/scale);
}
static void background(fmw_node_t*n,const char*v){
    /* Approximate a layered CSS background with its bottom linear layer,
     * rather than treating a translucent upper glow as the opaque base.
     * True radial geometry and alpha-compositing remain future work. */
    const char*layer=0,*p=v;
    while((p=find_ci(p,"linear-gradient("))!=0){layer=p;p++;}
    if(!layer){p=v;while((p=find_ci(p,"radial-gradient("))!=0){layer=p;p++;}}
    if(layer){
        const char*end=layer;while(*end&&*end!='(')end++;
        if(*end=='('){u32 depth=1;end++;while(*end&&depth){if(*end=='(')depth++;else if(*end==')')depth--;if(depth)end++;}}
        u32 found[2],count=0;u8 alpha_values[2]={255,255};
        for(const char*p=layer;p<end;p++){
            if(*p=='#'){
                const char*q=p+1;while(q<end&&hex(*q)<16&&q-p<=8)q++;char c[12];slice(c,sizeof c,p,q);
                u32 value=color(c,0xffffffffu);if(value!=0xffffffffu){if(!count){found[0]=value;alpha_values[0]=color_alpha(c);}found[1]=value;alpha_values[1]=color_alpha(c);count++;}
            }else if(starts(p,"rgb(")||starts(p,"rgba(")){
                const char*q=p;while(q<end&&*q!=')')q++;if(q<end){char c[96];slice(c,sizeof c,p,q+1);u32 value=color(c,0xffffffffu);if(value!=0xffffffffu){if(!count){found[0]=value;alpha_values[0]=color_alpha(c);}found[1]=value;alpha_values[1]=color_alpha(c);count++;}p=q;}
            }
        }
        if(count){n->bg=found[0];n->bg_end=found[1];n->bg_alpha=alpha_values[0];n->bg_end_alpha=alpha_values[1];n->gradient=count>1;return;}
    }
    u32 c=eq(v,"currentColor")?n->color:eq(v,"none")?0xffffffffu:color(v,0xfffffffeu);if(c!=0xfffffffeu){n->bg=c;n->gradient=0;n->bg_alpha=color_alpha(v);n->bg_end_alpha=n->bg_alpha;}
}
/* Read a CSS shorthand component without splitting nested functions such
 * as clamp(62px, 6.6vw, 108px). Slash separates font size and line height. */
static const char*css_component(const char*p,char*out,u32 cap){
    while(space(*p))p++;
    const char*b=p;u32 nesting=0;char quote=0;
    while(*p){
        char c=*p;
        if(quote){if(c==quote)quote=0;}
        else if(c==39||c=='"')quote=c;
        else if(c=='('){if(++nesting>12)break;}
        else if(c==')'){if(!nesting)break;nesting--;}
        else if(!nesting&&(space(c)||c=='/'))break;
        p++;
    }
    if(p-b>=cap||nesting||quote)out[0]=0;else slice(out,cap,b,p);
    return p;
}
static void line_height(fmw_node_t*n,const char*v){
    if(eq(v,"normal")){n->line_height_pct=135;return;}
    const char*p=v;u32 whole=0,frac=0,scale=1;bool digit=false;
    while(*p>='0'&&*p<='9'){digit=true;whole=whole*10u+(u32)(*p++-'0');if(whole>10000)return;}
    if(*p=='.'){p++;while(*p>='0'&&*p<='9'){digit=true;if(scale<1000u){frac=frac*10u+(u32)(*p-'0');scale*=10u;}p++;}}
    if(!digit)return;
    u32 pct;
    if(!*p)pct=(whole*scale+frac)*100u/scale;
    else if(eq(p,"%"))pct=(whole*scale+frac)/scale;
    else {i32 px=css_length(v,n->font_px,600,0);if(px<0||!n->font_px)return;pct=(u32)px*100u/n->font_px;}
    if(pct>=20&&pct<=400)n->line_height_pct=(u16)pct;
}
static void font_shorthand(fmw_node_t*n,const char*v){
    if(eq(v,"inherit"))return;
    const char*p=v;bool bold=false;
    for(u32 i=0;i<8&&*p;i++){
        char part[128];const char*q=css_component(p,part,sizeof part);
        if(q<=p||!part[0])return;
        p=q;while(space(*p))p++;
        if(eq(part,"bold")||eq(part,"bolder")){bold=true;continue;}
        if(eq(part,"normal")||eq(part,"italic")||eq(part,"oblique")||eq(part,"small-caps")||eq(part,"lighter"))continue;
        if(k_strlen(part)==3&&part[0]>='1'&&part[0]<='9'&&part[1]=='0'&&part[2]=='0'){
            bold=part[0]>='6';continue;
        }
        /* CSS requires a length (or size keyword), not a bare number. */
        if(!find_ci(part,"px")&&!find_ci(part,"em")&&!find_ci(part,"vw")&&!find_ci(part,"%"))return;
        i32 size=css_length(part,n->font_px,144,0);if(size<8)return;
        n->font_px=(u16)size;n->bold=bold;n->line_height_pct=135;
        if(*p=='/'){char height[80];css_component(p+1,height,sizeof height);line_height(n,height);}
        return;
    }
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
/* Bounded CSS grid track subset. Retain a previously valid declaration
 * on unsupported/invalid syntax, rather than silently changing its count.
 * auto tracks use an equal fractional share; no min-content measurement. */
static bool grid_fraction(const char*s,u16*out){
    u32 n=0,frac=0,scale=1;bool digits=false;
    while(*s>='0'&&*s<='9'){digits=true;n=n*10u+(u32)(*s++-'0');if(n>32)return false;}
    if(*s=='.'){s++;while(*s>='0'&&*s<='9'){digits=true;if(scale<1000u){frac=frac*10u+(u32)(*s-'0');scale*=10u;}s++;}}
    if(!digits||!eq(s,"fr"))return false;
    n=n*1000u+frac*1000u/scale;if(n>32000u)return false;
    *out=(u16)n;return true;
}
static bool grid_base(const char*s,u32 em,fmw_grid_track_t*out){
    i32 n=k_strlen(s);if(n<1)return false;
    bool pct=s[n-1]=='%';
    if(eq(s,"auto")||eq(s,"min-content")){out->base=0;out->percent=0;return true;}
    if(!pct&&!eq(s,"0")&&!find_ci(s,"px")&&!find_ci(s,"rem")&&!find_ci(s,"em")&&!find_ci(s,"vw"))return false;
    i32 value=css_length(s,pct?10000u:em,pct?10000u:8192u,0);
    if(value<0)return false;
    out->base=(u16)value;out->percent=pct;return true;
}
static bool grid_args(const char*s,u32 prefix,char*left,u32 lc,char*right,u32 rc){
    const char*b=s+prefix,*comma=0,*p=b;u32 depth=0;
    while(*p){if(*p=='(')depth++;else if(*p==')'){if(!depth)break;depth--;}else if(*p==','&&!depth){if(comma)return false;comma=p;}p++;}
    if(!comma||*p!=')'||p[1]||comma-b>=lc||p-comma-1>=rc)return false;
    slice(left,lc,b,comma);slice(right,rc,comma+1,p);return left[0]&&right[0];
}
static bool grid_track(const char*s,u32 em,fmw_grid_track_t*out){
    k_memset(out,0,sizeof *out);
    if(grid_fraction(s,&out->fr))return true;
    if(eq(s,"auto")){out->fr=1000;return true;}
    if(starts(s,"minmax(")){
        char lo[128],hi[128];
        return grid_args(s,7,lo,sizeof lo,hi,sizeof hi)&&grid_base(lo,em,out)&&grid_fraction(hi,&out->fr)&&out->fr>0;
    }
    /* Bare min-content is not supported as a fixed track. */
    if(eq(s,"min-content"))return false;
    return grid_base(s,em,out);
}
static bool grid_list(const char*s,u32 em,fmw_grid_track_t*out,u32*used,u8*automatic,bool repeat_ok){
    while(*s){
        while(space(*s))s++;if(!*s)break;
        char token[512];const char*q=css_component(s,token,sizeof token);
        if(q<=s||!token[0]||*used>=FMW_GRID_TRACKS||*automatic)return false;
        s=q;
        if(starts(token,"repeat(")){
            if(!repeat_ok)return false;
            char times[32],inside[480];
            if(!grid_args(token,7,times,sizeof times,inside,sizeof inside))return false;
            fmw_grid_track_t group[FMW_GRID_TRACKS];u32 n=0;u8 nested=0;
            if(!grid_list(inside,em,group,&n,&nested,false)||!n||nested)return false;
            if(eq(times,"auto-fit")||eq(times,"auto-fill")){
                /* The single-track auto-repeat case covers fluid card grids. */
                if(*used||n!=1||!group[0].base||group[0].percent||!group[0].fr)return false;
                while(space(*s))s++;if(*s)return false;
                out[0]=group[0];*used=1;*automatic=eq(times,"auto-fit")?1:2;return true;
            }
            u32 copies=0;const char*p=times;
            while(*p>='0'&&*p<='9'){copies=copies*10u+(u32)(*p++-'0');if(copies>FMW_GRID_TRACKS)return false;}
            if(*p||!copies||copies*n>FMW_GRID_TRACKS-*used)return false;
            for(u32 i=0;i<copies;i++)for(u32 j=0;j<n;j++)out[(*used)++]=group[j];
        }else{
            if(!grid_track(token,em,&out[*used]))return false;
            (*used)++;
        }
    }
    return *used>0;
}
static void grid_columns(fmw_node_t*n,const char*v){
    fmw_grid_track_t tracks[FMW_GRID_TRACKS];u32 count=0;u8 automatic=0;
    if(eq(v,"none")){n->grid_cols=1;n->grid_explicit=0;n->grid_auto=0;return;}
    if(!grid_list(v,n->font_px,tracks,&count,&automatic,true))return;
    n->grid_cols=(u8)count;n->grid_explicit=1;n->grid_auto=automatic;
    for(u32 i=0;i<count;i++)n->grid_tracks[i]=tracks[i];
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
static bool is_pct(const char*s){i32 n=k_strlen(s);return n>0&&s[n-1]=='%';}
static u32 box_values(const char*v,char parts[4][128]){
    u32 n=0;while(*v&&n<4){while(space(*v))v++;if(!*v)break;const char*q=css_component(v,parts[n],128);if(q<=v||!parts[n][0])return 0;n++;v=q;}
    while(space(*v))v++;return *v?0:n;
}
static u32 box_index(u32 count,u32 side){return count==1?0:count==2?side%2:count==3?(side==3?1:side):side;}
static u32 box_length(const fmw_node_t*n,const char*v,u32 old){return length_or(v,is_pct(v)?css_viewport:n->font_px,1024,old);}
static void padding_shorthand(fmw_node_t*n,const char*v){
    char parts[4][128];u32 count=box_values(v,parts);if(!count)return;
    for(u32 side=0;side<4;side++)n->pad[side]=(u16)box_length(n,parts[box_index(count,side)],n->pad[side]);
    n->padding=n->pad[0];
}
static void margin_side(fmw_node_t*n,u32 side,const char*v){
    if(side==FMW_LEFT){n->margin_auto_left=eq(v,"auto");n->margin_left=n->margin_auto_left?0:(u16)box_length(n,v,n->margin_left);}
    else if(side==FMW_RIGHT){n->margin_auto_right=eq(v,"auto");n->margin_right=n->margin_auto_right?0:(u16)box_length(n,v,n->margin_right);}
    else if(side==FMW_TOP)n->margin_top=eq(v,"auto")?0:(u16)box_length(n,v,n->margin_top);
    else n->margin_bottom=eq(v,"auto")?0:(u16)box_length(n,v,n->margin_bottom);
    n->auto_center=n->margin_auto_left&&n->margin_auto_right;
    n->margin_x=(u16)((n->margin_left+n->margin_right)/2);
}
static void margin_shorthand(fmw_node_t*n,const char*v){
    char parts[4][128];u32 count=box_values(v,parts);if(!count)return;
    for(u32 side=0;side<4;side++)margin_side(n,side,parts[box_index(count,side)]);
}
static void offset_side(fmw_node_t*n,u32 side,const char*v){
    if(eq(v,"auto")){n->offset_set&=(u8)~(1u<<side);return;}
    bool neg=*v=='-';if(neg)v++;
    bool pct=is_pct(v);i32 px=css_length(v,pct?100:css_viewport,8192,0);if(px<0)return;
    n->offset[side]=(i16)(neg?-px:px);n->offset_set|=(u8)(1u<<side);
    if(pct)n->offset_pct|=(u8)(1u<<side);else n->offset_pct&=(u8)~(1u<<side);
}
static void inset_shorthand(fmw_node_t*n,const char*v){
    char parts[4][128];u32 count=box_values(v,parts);if(!count)return;
    for(u32 side=0;side<4;side++)offset_side(n,side,parts[box_index(count,side)]);
}
static void declarations_phase(fmw_node_t*n,const char*data,u32 len,u8 phase){
    const char*p=data,*end=data+len;
    for(u32 guard=0;guard<8192&&p<end;guard++){
        if((guard&127u)==0&&!work_ok())return;
        const char*b=p;while(p<end&&*p!=':'&&*p!=';')p++;
        if(p>=end||*p!=':'){while(p<end&&*p!=';')p++;if(p<end)p++;continue;}
        const char*key_begin=b,*key_end=p;char key[128],raw[512],value[512];slice(key,sizeof key,b,p++);b=p;
        u32 par=0;char quote=0;while(p<end){char c=*p;if(quote){if(c=='\\'&&p+1<end){p+=2;continue;}if(c==quote)quote=0;}else if(c=='"'||c==39)quote=c;else if(c=='(')par++;else if(c==')'&&par)par--;else if(c==';'&&!par)break;p++;}
        const char*value_end=p;while(value_end>b&&space(value_end[-1]))value_end--;
        bool important=false;if(value_end-b>=10){const char*q=value_end-10;char suffix[11];slice(suffix,sizeof suffix,q,value_end);if(eq(suffix,"!important")){important=true;value_end=q;}}
        if(p<end)p++;
        if(starts(key,"--")){if(phase==1)custom_set(key_begin,key_end,b,value_end,important);continue;}
        if(phase==1||(phase==2&&important)||(phase==3&&!important)||value_end-b>=sizeof raw)continue;
        slice(raw,sizeof raw,b,value_end);if(!expand_vars(raw,value,sizeof value,0))continue;
        if(eq(key,"color"))n->color=eq(value,"inherit")?n->inherited_color:color(value,n->color);
        else if(eq(key,"background")||eq(key,"background-color")||eq(key,"background-image"))background(n,value);
        else if(eq(key,"font"))font_shorthand(n,value);
        else if(eq(key,"line-height"))line_height(n,value);
        else if(eq(key,"font-size")){
            u32 px=length_or(value,n->font_px,144,n->font_px);if(px>=8)n->font_px=(u16)px;
        }else if(eq(key,"text-align"))n->align=eq(value,"center")?1:(eq(value,"right")?2:0);
        else if(eq(key,"font-weight"))n->bold=eq(value,"bold")||number(value,1000)>=600;
        else if(eq(key,"border-radius")){char first[128];css_component(value,first,sizeof first);n->radius_pct=is_pct(first);n->radius=(u16)length_or(first,n->radius_pct?100:n->font_px,1024,n->radius);}
        else if(eq(key,"max-width")||eq(key,"max-inline-size"))n->max_width=eq(value,"none")?0:(u16)length_or(value,css_viewport,2560,n->max_width);
        else if(eq(key,"margin-top"))margin_side(n,FMW_TOP,value);
        else if(eq(key,"margin-right"))margin_side(n,FMW_RIGHT,value);
        else if(eq(key,"margin-bottom"))margin_side(n,FMW_BOTTOM,value);
        else if(eq(key,"margin-left"))margin_side(n,FMW_LEFT,value);
        else if(eq(key,"margin-inline")){margin_side(n,FMW_LEFT,value);margin_side(n,FMW_RIGHT,value);}
        else if(eq(key,"margin-block")){margin_side(n,FMW_TOP,value);margin_side(n,FMW_BOTTOM,value);}
        else if(eq(key,"margin-inline-start"))margin_side(n,FMW_LEFT,value);
        else if(eq(key,"margin-inline-end"))margin_side(n,FMW_RIGHT,value);
        else if(eq(key,"margin-block-start"))margin_side(n,FMW_TOP,value);
        else if(eq(key,"margin-block-end"))margin_side(n,FMW_BOTTOM,value);
        else if(eq(key,"margin"))margin_shorthand(n,value);
        else if(eq(key,"position"))n->pos=eq(value,"absolute")?FMW_ABSOLUTE:eq(value,"fixed")?FMW_FIXED:(eq(value,"relative")||eq(value,"sticky"))?FMW_RELATIVE:FMW_STATIC;
        else if(eq(key,"top"))offset_side(n,FMW_TOP,value);
        else if(eq(key,"right"))offset_side(n,FMW_RIGHT,value);
        else if(eq(key,"bottom"))offset_side(n,FMW_BOTTOM,value);
        else if(eq(key,"left"))offset_side(n,FMW_LEFT,value);
        else if(eq(key,"inset"))inset_shorthand(n,value);
        else if(eq(key,"z-index"))n->z_index=signed_px(value);
        else if(eq(key,"overflow"))n->clip=eq(value,"hidden")||eq(value,"clip");
        else if(eq(key,"pointer-events"))n->ignore_pointer=eq(value,"none");
        else if(eq(key,"aspect-ratio")){
            const char*p=value;u32 num=number(p,100);while(*p>='0'&&*p<='9')p++;
            u32 frac=0,scale=1;if(*p=='.'){p++;while(*p>='0'&&*p<='9'){if(scale<1000){frac=frac*10u+(u32)(*p-'0');scale*=10;}p++;}}
            while(space(*p))p++;u32 den=1;if(*p=='/'){p++;while(space(*p))p++;den=number(p,100);}
            u32 ratio=den?(num*1000u+frac*1000u/scale)/den:0;
            if(ratio>=100&&ratio<=10000)n->aspect_milli=(u16)ratio;
        }
        else if(eq(key,"-webkit-text-stroke-color")){n->stroke=1;n->stroke_color=color(value,n->color);}
        else if(eq(key,"-webkit-text-stroke")){const char*v=value;while(*v&&!space(*v))v++;while(space(*v))v++;n->stroke=1;n->stroke_color=color(v,n->color);}
        else if(eq(key,"visibility")){if(eq(value,"hidden")||eq(value,"collapse"))n->opacity=0;else if(eq(value,"visible"))n->opacity=255;}
        else if(eq(key,"display")){
            n->hidden=eq(value,"none");
            n->display=(eq(value,"flex")||eq(value,"inline-flex"))?FMW_FLEX:(eq(value,"grid")||eq(value,"inline-grid"))?FMW_GRID:FMW_BLOCK;
            n->inline_run=eq(value,"inline");
        }else if(eq(key,"flex-direction"))n->column=eq(value,"column")||eq(value,"column-reverse");
        else if(eq(key,"flex-flow")){n->column=starts(value,"column");n->wrap=find_ci(value,"wrap")&&!find_ci(value,"nowrap");}
        else if(eq(key,"flex-wrap"))n->wrap=eq(value,"wrap");
        else if(eq(key,"gap")||eq(key,"grid-gap")||eq(key,"column-gap")||eq(key,"grid-column-gap")||eq(key,"row-gap")||eq(key,"grid-row-gap"))n->gap=(u16)length_or(value,n->font_px,256,n->gap);
        else if(eq(key,"padding"))padding_shorthand(n,value);
        else if(eq(key,"padding-inline")){n->pad[1]=(u16)box_length(n,value,n->pad[1]);n->pad[3]=(u16)box_length(n,value,n->pad[3]);}
        else if(eq(key,"padding-block")){n->pad[0]=(u16)box_length(n,value,n->pad[0]);n->pad[2]=(u16)box_length(n,value,n->pad[2]);n->padding=n->pad[0];}
        else if(eq(key,"padding-top")){n->pad[0]=(u16)box_length(n,value,n->pad[0]);n->padding=n->pad[0];}
        else if(eq(key,"padding-right"))n->pad[1]=(u16)box_length(n,value,n->pad[1]);
        else if(eq(key,"padding-bottom"))n->pad[2]=(u16)box_length(n,value,n->pad[2]);
        else if(eq(key,"padding-left"))n->pad[3]=(u16)box_length(n,value,n->pad[3]);
        else if(eq(key,"width")||eq(key,"inline-size")){
            if(eq(value,"auto")||eq(value,"fit-content")||eq(value,"max-content")||eq(value,"min-content")){n->width=0;n->width_pct=0;}
            else if(is_pct(value)){n->width=(u16)number(value,100);n->width_pct=1;}
            else{i32 px=css_length(value,starts(value,"calc(")||starts(value,"min(")||starts(value,"max(")||starts(value,"clamp(")?css_viewport:n->font_px,2560,0);if(px>=0){n->width=(u16)px;n->width_pct=0;}}
        }else if(eq(key,"height")||eq(key,"block-size")){
            if(eq(value,"auto")){n->height=0;n->height_unit=0;}
            else if(is_pct(value)){n->height=(u16)number(value,300);n->height_unit=1;}
            else {i32 len=k_strlen(value);if(len>2&&eq(value+len-2,"vh")){n->height=(u16)number(value,300);n->height_unit=2;}
                else {i32 px=css_length(value,n->font_px,4000,0);if(px>=0){n->height=(u16)px;n->height_unit=0;}}}
        }
        else if(eq(key,"min-height")||eq(key,"min-block-size"))n->min_height=(u16)length_or(value,n->font_px,3000,n->min_height);
        else if(eq(key,"flex-basis"))n->basis=(u16)number(value,2560);
        else if(eq(key,"flex-grow")||eq(key,"flex"))n->grow=(u8)number(value,16);
        else if(eq(key,"grid-template-columns"))grid_columns(n,value);
        else if(eq(key,"grid-column")||eq(key,"grid-column-end")){
            const char*span=find_ci(value,"span ");if(span){u32 v=number(span+5,FMW_GRID_TRACKS);if(v)n->grid_span=(u8)v;}
            else if(eq(value,"1/-1")||eq(value,"1 / -1")){n->grid_start=1;n->grid_span=FMW_GRID_TRACKS;}
        }else if(eq(key,"grid-column-start")){u32 v=number(value,FMW_GRID_TRACKS);n->grid_start=(u8)v;}
        else if(eq(key,"justify-content"))n->justify=alignment(value);
        else if(eq(key,"align-items"))n->items=alignment(value);
        else if(eq(key,"place-items"))n->items=n->justify=alignment(value);
        else if(eq(key,"animation"))animation_short(n,value);
        else if(eq(key,"animation-name"))strcopy(n->animation,sizeof n->animation,value);
        else if(eq(key,"animation-duration"))n->duration=duration_ms(value);
        else if(eq(key,"animation-iteration-count"))n->repeat=eq(value,"infinite");
        else if(eq(key,"transform")){
            if(eq(value,"none"))n->dx=n->dy=0;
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
static void declarations(fmw_node_t*n,const char*data,u32 len){declarations_phase(n,data,len,0);}
/* A cheap necessary-condition filter: rightmost simple atom hashes.
 * Collisions can only admit extra candidates, never bypass matching. */
static u64 atom_bit(char kind,const char*b,const char*e){
    u32 h=(u8)kind+2166136261u;while(b<e)h=(h^(u8)low(*b++))*16777619u;return 1ull<<(h&63u);
}
static const char*selector_end(const char*,const char*,char);
static u64 selector_filter(const char*s){
    const char*end=s+k_strlen(s),*last=s;
    for(const char*q=s;q<end;){
        while(q<end&&(space(*q)||*q=='>'||*q=='+'||*q=='~'))q++;
        if(q==end)break;last=q;q=selector_end(q,end,0);if(q==last)return 0;
    }
    const char*p=last;u64 bits=0;
    if(*p=='*')p++;
    else if(alpha(*p)){const char*b=p;while(alpha(*p)||(*p>='0'&&*p<='9')||*p=='-'||*p=='_')p++;bits=atom_bit('t',b,p);}
    while(*p=='.'||*p=='#'){char kind=*p++;const char*b=p;while(alpha(*p)||(*p>='0'&&*p<='9')||*p=='-'||*p=='_')p++;if(b==p)return 0;bits|=atom_bit(kind,b,p);}
    return bits;
}
static u64 node_filter(const fmw_node_t*n){
    u64 bits=atom_bit('t',n->tag,n->tag+k_strlen(n->tag));
    if(n->id[0])bits|=atom_bit('#',n->id,n->id+k_strlen(n->id));
    const char*p=n->klass;
    while(*p){while(space(*p))p++;const char*b=p;while(*p&&!space(*p))p++;if(p>b)bits|=atom_bit('.',b,p);}
    return bits;
}
/* Compact CSS storage. A comma-list shares one declaration span; large
 * stylesheets no longer reserve a 1024-byte declaration for every selector. */
typedef struct{u32 selector,decl,len;u64 filter;} rule_t;
static rule_t rules[FMW_STYLES];
static char css_pool[FMW_CSS_POOL];
static u32 rule_count,css_pool_used;
static bool css_pool_full;
static u32 css_store(const char*b,const char*e){
    while(b<e&&space(*b))b++;while(e>b&&space(e[-1]))e--;
    u32 n=(u32)(e-b);if(n>=FMW_CSS_POOL-css_pool_used){css_pool_full=true;return 0xffffffffu;}
    u32 at=css_pool_used;for(u32 j=0;j<n;j++)css_pool[at+j]=b[j];css_pool[at+n]=0;css_pool_used+=n+1;return at;
}
static i32 rule_head[65],rule_next[FMW_STYLES];
static void index_rules(void){
    for(u32 b=0;b<65;b++)rule_head[b]=-1;
    for(i32 i=(i32)rule_count-1;i>=0;i--){u64 bits=rules[i].filter;u32 b=64;if(bits){b=0;while(!(bits&1u)){bits>>=1;b++;}}
        rule_next[i]=rule_head[b];rule_head[b]=i;}
}
static const char *block_end(const char*p,const char*end){
    u32 depth=1;char q=0;
    while(p<end){char ch=*p;if(q){if(ch=='\\'&&p+1<end){p+=2;continue;}if(ch==q)q=0;}
        else if(ch=='/'&&p+1<end&&p[1]=='*'){p+=2;while(p+1<end&&!(p[0]=='*'&&p[1]=='/'))p++;p=p+1<end?p+2:end;continue;}
        else if(ch=='"'||ch==39)q=ch;
        else if(ch=='{'){if(++depth>16)return end;}
        else if(ch=='}'&&--depth==0)return p;
        p++;
    }return end;
}
static void node_defaults(fmw_node_t*n,i16 parent,u32 fg){
    k_memset(n,0,sizeof *n);n->parent=parent;n->color=fg;n->inherited_color=fg;n->bg=0xffffffffu;
    n->font_px=16;n->line_height_pct=135;n->grid_cols=2;n->opacity=255;n->image_slot=-1;n->bg_alpha=n->bg_end_alpha=255;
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
/* Screen viewport media queries are deliberately bounded. Unsupported
 * features are not treated as matching. Evaluate on page load. */
static bool media_width_value(const char*s,i64*out){
    if(starts(s,"calc(")){i32 n;if(!calc_length_signed(s,16,&n)||n<0)return false;*out=(i64)n*1000;return true;}
    u32 n=0,f=0,scale=1;bool digit=false;
    while(*s>='0'&&*s<='9'){digit=true;n=n*10u+(u32)(*s++-'0');if(n>10000)return false;}
    if(*s=='.'){s++;while(*s>='0'&&*s<='9'){digit=true;if(scale<1000){f=f*10u+(u32)(*s-'0');scale*=10;}s++;}}
    if(!digit)return false;i64 v=(i64)n*1000+(i64)f*1000/scale;
    if(eq(s,"rem")||eq(s,"em"))v*=16;else if(!eq(s,"px")&&(v||*s))return false;
    *out=v;return true;
}
static bool media_feature(const char*s,u32 width,bool*known){
    char key[64],value[128];const char*q=s;while(*q&&*q!=':'&&*q!='<'&&*q!='>'&&*q!='=')q++;
    slice(key,sizeof key,s,q);char op=*q;if(op)q++;bool equal=false;if((op=='<'||op=='>')&&*q=='='){equal=true;q++;}
    while(space(*q))q++;strcopy(value,sizeof value,q);trim(value);*known=true;
    if(eq(key,"min-width")||eq(key,"max-width")||eq(key,"width")){
        i64 v;if(!media_width_value(value,&v)){*known=false;return false;}
        i64 w=(i64)width*1000;
        if(eq(key,"min-width")&&op==':')return w>=v;
        if(eq(key,"max-width")&&op==':')return w<=v;
        if(eq(key,"width")){if(op==':'||op=='=')return w==v;if(op=='>')return equal?w>=v:w>v;if(op=='<')return equal?w<=v:w<v;}
        *known=false;return false;
    }
    if(eq(key,"prefers-reduced-motion"))return !op||(op==':'&&eq(value,"reduce"));
    if(op==':'){
        if(eq(key,"prefers-color-scheme"))return eq(value,"light");
        if(eq(key,"prefers-contrast"))return eq(value,"no-preference");
        if(eq(key,"forced-colors"))return eq(value,"none");
        if(eq(key,"hover")||eq(key,"any-hover"))return eq(value,"hover");
        if(eq(key,"pointer")||eq(key,"any-pointer"))return eq(value,"fine");
    }
    *known=false;return false;
}
static bool media_matches_one(const char*q,u32 width){
    while(space(*q))q++;if(!*q)return true;bool negate=false,matched=true;
    if(starts(q,"not ")){negate=true;q+=4;while(space(*q))q++;}
    if(starts(q,"only ")){q+=5;while(space(*q))q++;}
    if(starts(q,"screen")&&(space(q[6])||!q[6]))q+=6;
    else if(starts(q,"all")&&(space(q[3])||!q[3]))q+=3;
    else if(starts(q,"print")&&(space(q[5])||!q[5])){matched=false;q+=5;}
    else if(*q!='(')return false;
    while(space(*q))q++;if(!*q)return negate?!matched:matched;
    if(starts(q,"and ")){q+=4;while(space(*q))q++;}
    for(u32 conditions=0;conditions<8;conditions++){
        if(*q++!='(')return false;const char*b=q;u32 nest=1;
        while(*q){if(*q=='(')nest++;else if(*q==')'&&!--nest)break;q++;}
        if(!*q||q-b>=192)return false;char cond[192];slice(cond,sizeof cond,b,q++);
        bool known=false,yes=media_feature(cond,width,&known);if(!known)return false;matched=matched&&yes;
        while(space(*q))q++;if(!*q)return negate?!matched:matched;
        if(!starts(q,"and "))return false;q+=4;while(space(*q))q++;
    }return false;
}
static bool media_matches(const char*q,u32 width){
    while(*q){const char*e=q;u32 nest=0;while(*e){if(*e=='(')nest++;else if(*e==')'&&nest)nest--;else if(*e==','&&!nest)break;e++;}
        char condition[256];if(e-q<(i32)sizeof condition){slice(condition,sizeof condition,q,e);if(media_matches_one(condition,width))return true;}
        if(!*e)return false;q=e+1;
    }return true;
}
static const char*selector_end(const char*,const char*,char);
static void parse_css(fmw_page_t*page,const char*begin,const char*end,u32 viewport,u32 depth){
    const char*p=begin;
    while(p<end&&rule_count<FMW_STYLES&&!css_pool_full&&work_ok()){
        while(p<end&&space(*p))p++;
        if(end-p>=2&&p[0]=='/'&&p[1]=='*'){p+=2;while(end-p>=2&&!(p[0]=='*'&&p[1]=='/'))p++;p=end-p>=2?p+2:end;continue;}
        const char*b=p;
        while(p<end&&*p!='{'&&*p!='}'&&*p!=';')p++;
        if(p>=end)break;
        if(*p!='{'){p++;continue;}
        const char*prelude_end=p;char selector[512];slice(selector,sizeof selector,b,p++);
        const char*e=block_end(p,end);if(e==end)break;
        if(starts(selector,"@keyframes ")){
            char name[32];strcopy(name,sizeof name,selector+11);trim(name);parse_keyframes(page,name,p,e);
        }else if(starts(selector,"@media")&&(space(selector[6])||selector[6]=='(')){
            if(depth<4&&media_matches(selector+6,viewport))parse_css(page,p,e,viewport,depth+1);
        }else if(starts(selector,"@layer ")||eq(selector,"@layer")){
            if(depth<4)parse_css(page,p,e,viewport,depth+1);
        }else if(selector[0]!='@'){
            /* Preserve full selector lists and share the same declaration. */
            u32 decl=css_store(p,e);if(decl==0xffffffffu)break;
            u32 len=(u32)k_strlen(css_pool+decl);
            for(const char*s=b;s<prelude_end&&rule_count<FMW_STYLES&&!css_pool_full;){
                const char*q=selector_end(s,prelude_end,',');
                const char*first=s,*last=q;while(first<last&&space(*first))first++;while(last>first&&space(last[-1]))last--;
                if(first<last&&len){
                    u32 off=css_store(first,last);if(off==0xffffffffu)break;
                    rules[rule_count++]=(rule_t){off,decl,len,selector_filter(css_pool+off)};
                }
                s=q<prelude_end?q+1:prelude_end;
                if(s<prelude_end&&rule_count==FMW_STYLES){page->limits_hit++;page->css_limits++;}
            }
        }
        p=e+1;
    }
    page->css_rules=rule_count;if((rule_count==FMW_STYLES&&p<end)||css_pool_full){page->limits_hit++;page->css_limits++;}
}
/* Bounded selector grammar: attribute operators, nested simple selector
 * lists, real HTML root and body, and ancestor combinators. */
static const fmw_node_t*css_node(const fmw_page_t*p,i32 id){return id==-2?&css_html:id==-1?&p->root:&p->nodes[id];}
static const char*css_attributes(i32 id){return id==-2?css_html_attrs:id==-1?css_body_attrs:css_node_attrs[id];}
static bool css_ident(char c){return alpha(c)||(c>='0'&&c<='9')||c=='-'||c=='_';}
static const char*selector_end(const char*s,const char*end,char stop){
    u32 br=0,par=0;char q=0;
    for(;s<end&&*s;s++){
        char c=*s;if(q){if(c=='\\'&&s+1<end){s++;continue;}if(c==q)q=0;continue;}
        if(c=='"'||c==39){q=c;continue;}
        if(c=='['){br++;continue;}if(c==']'&&br){br--;continue;}
        if(!br&&c=='('){par++;continue;}if(!br&&c==')'&&par){par--;continue;}
        if(!br&&!par&&((stop&&c==stop)||(!stop&&(space(c)||c=='>'||c=='+'||c=='~'))))break;
    }
    return s;
}
static const char*matching_end(const char*s,char open,char close){
    u32 level=1;char q=0;
    for(;*s;s++){
        char c=*s;if(q){if(c=='\\'&&s[1]){s++;continue;}if(c==q)q=0;continue;}
        if(c=='"'||c==39){q=c;continue;}if(c==open)level++;else if(c==close&&!--level)return s;
    }return 0;
}
static bool str_same(const char*a,const char*b,bool fold){
    while(*a&&*b){if((fold?low(*a):*a)!=(fold?low(*b):*b))return false;a++;b++;}return !*a&&!*b;
}
static bool prefix_same(const char*a,const char*b,u32 n,bool fold){for(u32 i=0;i<n;i++){if(!a[i]||(fold?low(a[i]):a[i])!=(fold?low(b[i]):b[i]))return false;}return true;}
static bool attribute_test(i32 id,const char*b,const char*end){
    while(b<end&&space(*b))b++;const char*k=b;
    while(b<end&&(css_ident(*b)||*b==':'))b++;
    if(b==k||b-k>=64)return false;char name[64];slice(name,sizeof name,k,b);
    const char*raw=css_attributes(id);const char*raw_end=raw+k_strlen(raw);
    const fmw_node_t*element=css_node(css_page,id);const char*over=0;
    if(eq(name,"class"))over=element->klass;else if(eq(name,"id"))over=element->id;
    else if(id>=0&&eq(name,"style"))over=css_inline[id];
    else if(id>=0&&eq(name,"hidden")){if(!css_hidden_attrs[id])return false;over="";}
    if(!over&&!attr_present(raw,raw_end,name))return false;
    if(over&&!over[0]&&!eq(name,"hidden")&&!attr_present(raw,raw_end,name))return false;
    while(b<end&&space(*b))b++;if(b==end)return true;
    char op=*b++;if(op!='='){if(op!='~'&&op!='|'&&op!='^'&&op!='$'&&op!='*')return false;if(b==end||*b++!='=')return false;}
    while(b<end&&space(*b))b++;if(b==end)return false;
    char quote=0;if(*b=='"'||*b==39)quote=*b++;
    const char*v=b;
    if(quote){while(b<end&&*b!=quote)b++;if(b==end)return false;}
    else while(b<end&&!space(*b))b++;
    if(b-v>=192)return false;char expected[192];slice(expected,sizeof expected,v,b);
    if(quote)b++;while(b<end&&space(*b))b++;
    bool fold=false;if(b<end&&(low(*b)=='i'||low(*b)=='s')){fold=low(*b++)=='i';while(b<end&&space(*b))b++;}
    if(b!=end)return false;char actual[384];if(over)strcopy(actual,sizeof actual,over);else attr(raw,raw_end,name,actual,sizeof actual);
    u32 n=(u32)k_strlen(expected),m=(u32)k_strlen(actual);
    if(op=='=')return str_same(actual,expected,fold);
    if(op=='|')return m>=n&&prefix_same(actual,expected,n,fold)&&(!actual[n]||actual[n]=='-');
    if(!n||n>m)return false;
    if(op=='^')return prefix_same(actual,expected,n,fold);
    if(op=='$')return prefix_same(actual+m-n,expected,n,fold);
    if(op=='*'){for(u32 i=0;i+n<=m;i++)if(prefix_same(actual+i,expected,n,fold))return true;return false;}
    for(u32 i=0;i+n<=m;i++)if((!i||space(actual[i-1]))&&(!actual[i+n]||space(actual[i+n]))&&prefix_same(actual+i,expected,n,fold))return true;
    return false;
}
static i32 simple_score(const fmw_page_t*p,i32 id,const char*s,u32 depth){
    if(depth>4)return -1;const fmw_node_t*n=css_node(p,id);i32 score=0;bool any=false;
    if(*s=='*'){s++;any=true;}
    else if(alpha(*s)){
        const char*b=s;while(css_ident(*s))s++;char part[64];
        if(s-b>=sizeof part)return -1;slice(part,sizeof part,b,s);if(!eq(n->tag,part))return -1;score++;any=true;
    }
    while(*s){
        char kind=*s++;const char*b=s;
        if(kind=='['){const char*e=matching_end(s,'[',']');if(!e||!attribute_test(id,s,e))return -1;s=e+1;score+=16;any=true;continue;}
        if(kind==':'){
            while(css_ident(*s))s++;char name[32];if(s==b||s-b>=sizeof name)return -1;slice(name,sizeof name,b,s);
            if(eq(name,"root")){if(id!=-2)return -1;score+=16;}
            else if(eq(name,"not")||eq(name,"is")||eq(name,"where")){
                if(*s++!='(')return -1;const char*end=matching_end(s,'(',')');if(!end)return -1;
                i32 best=-1;const char*t=s;bool valid=false;while(t<end){const char*e=selector_end(t,end,',');char item[160];if(e-t>=sizeof item)return -1;slice(item,sizeof item,t,e);if(!item[0])return -1;
                    i32 v=simple_score(p,id,item,depth+1);if(v>=0){valid=true;if(v>best)best=v;}t=e<end?e+1:end;}
                if(eq(name,"not")?valid:!valid)return -1;
                if(!eq(name,"where"))score+=best>0?best:16;s=end+1;
            }else if(eq(name,"link")||eq(name,"any-link")){if(!eq(n->tag,"a")||!n->href[0])return -1;score+=16;}
            else return -1;
            any=true;continue;
        }
        if(kind!='#'&&kind!='.')return -1;
        while(css_ident(*s))s++;if(s==b||s-b>=64)return -1;char part[64];slice(part,sizeof part,b,s);
        if(kind=='#'){if(!str_same(n->id,part,false))return -1;score+=256;}
        else{if(!contains_class(n->klass,part))return -1;score+=16;}
        any=true;
    }return any?score:-1;
}
static i32 css_parent(const fmw_page_t*p,i32 id){return id==-2?-3:id==-1?-2:p->nodes[id].parent;}
i32 fmw_selector_score(const fmw_page_t*p,i32 id,const char*s){
    if(!p||id< -2||id>=(i32)p->count||!s)return -1;
    char part[8][160];u8 relation[8];u32 count=0;const char*end=s+k_strlen(s);
    while(space(*s))s++;
    while(*s){
        if(count==8)return -1;
        const char*b=s;s=selector_end(s,end,0);
        if(s==b||s-b>=sizeof part[0])return -1;slice(part[count],sizeof part[count],b,s);count++;
        bool ws=space(*s);while(space(*s))s++;if(!*s)break;
        if(*s=='>'){relation[count-1]=1;s++;while(space(*s))s++;if(!*s)return -1;}
        else if(ws&&*s!='+'&&*s!='~')relation[count-1]=0;else return -1;
    }
    if(!count)return -1;i32 score=simple_score(p,id,part[count-1],0);if(score<0)return -1;
    while(--count){
        id=css_parent(p,id);for(;;){if(id< -2)return -1;i32 v=simple_score(p,id,part[count-1],0);
            if(v>=0){score+=v;break;}if(relation[count-1])return -1;id=css_parent(p,id);}
    }return score;
}
static void apply_rules(fmw_page_t*p,fmw_node_t*n,i32 id){
    css_page=p;css_scope=id;const char*inline_style=id==-2?css_html_inline:id==-1?css_body_inline:css_inline[id];
    /* Match once and order ONLY matching selectors. Stable sort retains
     * document order for equal specificity, without repeated full scans. */
    static struct {u16 index; i16 score;} matches[FMW_STYLES];
    u32 count=0;u64 bits=node_filter(n);
    u32 checks=0;
    /* Each filterable rule belongs to one bucket. A node visits only
     * buckets matching a tag/class/id bit, plus unfilterable selectors. */
    for(u32 bucket=0;bucket<(id<0?1u:65u);bucket++){
        if(id>=0&&bucket<64&&!(bits&(1ull<<bucket)))continue;
        i32 first=id<0?0:rule_head[bucket];
        for(i32 i=first;i>=0&&i<(i32)rule_count;i=id<0?i+1:rule_next[i]){
            if((checks++&63u)==0&&!work_ok())return;
            if(id>=0&&(rules[i].filter&bits)!=rules[i].filter)continue;
            i32 score=fmw_selector_score(p,id,css_pool+rules[i].selector);
            if(score<0)continue;
            u32 j=count++;
            while(j&&(matches[j-1].score>score||(matches[j-1].score==score&&matches[j-1].index>(u16)i))){matches[j]=matches[j-1];j--;}
            matches[j].index=(u16)i;matches[j].score=(i16)score;
        }
    }
    for(u8 phase=1;phase<=3;phase++){
        for(u32 i=0;i<count;i++){
            if((i&15u)==0&&!work_ok())return;
            const rule_t*r=&rules[matches[i].index];declarations_phase(n,css_pool+r->decl,r->len,phase);
        }
        declarations_phase(n,inline_style,(u32)k_strlen(inline_style),phase);
    }
    if(custom_overflow&&!p->css_limits){p->css_limits++;p->limits_hit++;}
}
/* HTML attributes are quoted literals only. This ignores events other than
 * inline onclick, which is parsed but NEVER evaluated as arbitrary JS. */
static void attr(const char*b,const char*end,const char*key,char*out,u32 cap){
    out[0]=0;
    while(b<end){
        while(b<end&&(space(*b)||*b=='/'))b++;
        const char*s=b;
        while(b<end&&(css_ident(*b)||*b==':'))b++;
        if(b==s){b++;continue;}
        char name[64];slice(name,sizeof name,s,b);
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
static void svg_space(const char**p){while(space(**p)||**p==',')(*p)++;}
static bool svg_num(const char**p,i32*out){
    svg_space(p);bool neg=false;if(**p=='-'||**p=='+'){neg=**p=='-';(*p)++;}
    u32 n=0,f=0,scale=1;bool digit=false;
    while(**p>='0'&&**p<='9'){digit=true;n=n*10u+(u32)(*(*p)++-'0');if(n>1024)return false;}
    if(**p=='.'){(*p)++;while(**p>='0'&&**p<='9'){digit=true;if(scale<1000){f=f*10u+(u32)(**p-'0');scale*=10;}(*p)++;}}
    if(!digit)return false;i32 v=(i32)(n*16u+f*16u/scale);if(v>16384)return false;*out=neg?-v:v;return true;
}
static bool svg_path(fmw_svg_path_t*out,const char*d){
    i32 x=0,y=0;char cmd=0;bool started=false,closed=false;
    out->count=0;
    for(u32 steps=0;steps<96;steps++){
        svg_space(&d);if(!*d)break;
        if(alpha(*d))cmd=*d++;
        bool relative=cmd>='a'&&cmd<='z';char op=low(cmd);
        if(op=='z'){closed=true;svg_space(&d);if(*d)return false;break;}
        if(op!='m'&&op!='l'&&op!='h'&&op!='v')return false;
        if(!started&&op!='m')return false;
        if(started&&op=='m')return false; /* multiple subpaths not supported */
        i32 nx=x,ny=y,value;
        if(op=='m'||op=='l'||op=='h'){if(!svg_num(&d,&value))return false;nx=relative?x+value:value;}
        if(op=='m'||op=='l'||op=='v'){if(!svg_num(&d,&value))return false;ny=relative?y+value:value;}
        if(nx<-16384||nx>16384||ny<-16384||ny>16384||out->count>=FMW_SVG_POINTS)return false;
        x=nx;y=ny;out->x[out->count]=(i16)x;out->y[out->count++]=(i16)y;
        started=true;if(op=='m')cmd=relative?'l':'L';
    }
    return closed&&out->count>=3;
}
static void svg_read(fmw_node_t*n,const char*tag,const char*gt,const char*begin,const char*end){
    char view[96];attr(tag,gt,"viewBox",view,sizeof view);const char*p=view;
    i32 x=0,y=0,w=0,h=0;
    if(!svg_num(&p,&x)||!svg_num(&p,&y)||!svg_num(&p,&w)||!svg_num(&p,&h)||w<16||h<16)return;
    svg_space(&p);if(*p)return;
    n->svg_x=(i16)x;n->svg_y=(i16)y;n->svg_width=(u16)w;n->svg_height=(u16)h;
    if(!n->aspect_milli){u32 ratio=(u32)w*1000u/(u32)h;if(ratio>=100&&ratio<=10000)n->aspect_milli=(u16)ratio;}
    for(p=begin;p<end&&n->svg_count<FMW_SVG_PATHS;){
        const char*next=find_ci(p,"<path");if(!next||next>=end)break;
        p=next+5;if(!space(*p)&&*p!='>'&&*p!='/')continue;
        const char*stop=p;char quote=0;
        while(stop<end){if(quote){if(*stop==quote)quote=0;}else if(*stop==39||*stop=='"')quote=*stop;else if(*stop=='>')break;stop++;}
        if(stop>=end)break;
        char data[768],fill[96],opacity[16];attr(p,stop,"d",data,sizeof data);attr(p,stop,"fill",fill,sizeof fill);attr(p,stop,"opacity",opacity,sizeof opacity);p=stop+1;
        if(!data[0]||eq(fill,"none")||starts(fill,"url("))continue;
        fmw_svg_path_t shape={0};
        if(!svg_path(&shape,data))continue;
        shape.color=eq(fill,"currentColor")||!fill[0]?n->color:color(fill,0xffffffffu);
        if(shape.color==0xffffffffu)continue;
        shape.opacity=255;
        if(opacity[0]){const char*q=opacity;i32 v;if(svg_num(&q,&v)&&v>=0&&v<=16)shape.opacity=(u8)(v*255/16);}
        n->svg[n->svg_count++]=shape;
    }
}
static bool tag_char(char c){return alpha(c)||(c>='0'&&c<='9')||c=='-'||c==':'||c=='_';}
/* Boolean attributes need not have a value. Skip quoted/unquoted values
 * before considering another attribute, so text cannot spoof hidden. */
static bool attr_present(const char*b,const char*end,const char*key){
    while(b<end){
        while(b<end&&(space(*b)||*b=='/'))b++;
        const char*s=b;while(b<end&&tag_char(*b))b++;
        if(s==b){if(b<end)b++;continue;}
        char name[64];slice(name,sizeof name,s,b);
        bool found=eq(name,key);while(b<end&&space(*b))b++;
        if(b<end&&*b=='='){b++;while(b<end&&space(*b))b++;
            if(b<end&&(*b=='"'||*b==39)){char q=*b++;while(b<end&&*b!=q)b++;if(b<end)b++;}
            else while(b<end&&!space(*b))b++;
        }
        if(found)return true;
    }return false;
}
static bool is_node(const char*t){
    /* Autonomous custom elements participate in DOM ancestry and CSS. */
    if(alpha(*t)){bool dash=false,valid=true;u32 len=0;for(const char*q=t;*q;q++,len++){if(*q=='-')dash=true;if(!tag_char(*q)||*q==':')valid=false;}if(dash&&valid&&len<31)return true;}
    return eq(t,"svg")||eq(t,"span")||eq(t,"strong")||eq(t,"em")||eq(t,"b")||eq(t,"i")||eq(t,"small")||eq(t,"h5")||eq(t,"h6")||eq(t,"figure")||eq(t,"figcaption")||eq(t,"details")||eq(t,"summary")||eq(t,"img")||eq(t,"video")||eq(t,"audio")||eq(t,"iframe")||eq(t,"h1")||eq(t,"h2")||eq(t,"h3")||eq(t,"p")||eq(t,"div")||
           eq(t,"section")||eq(t,"article")||eq(t,"li")||eq(t,"button")||
           eq(t,"a")||eq(t,"blockquote")||eq(t,"label")||eq(t,"h4")||eq(t,"pre")||eq(t,"code")||eq(t,"main")||eq(t,"header")||eq(t,"footer")||eq(t,"nav")||eq(t,"aside")||eq(t,"ul")||eq(t,"ol")||eq(t,"dl")||eq(t,"dt")||eq(t,"dd")||eq(t,"form")||eq(t,"table")||eq(t,"tbody")||eq(t,"thead")||eq(t,"tfoot")||eq(t,"tr")||eq(t,"td")||eq(t,"th");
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
/* Explicit capability boundary: scripts can only mutate these fields. */
bool fmw_dom_set(fmw_page_t*p,u32 i,const char*property,const char*value){
    if(!p||i>=p->count||!property||!value)return false;
    fmw_node_t*n=&p->nodes[i];
    if(eq(property,"textContent")||eq(property,"innerText"))strcopy(n->text,sizeof n->text,value);
    else if(eq(property,"style.color"))n->color=color(value,n->color);
    else if(eq(property,"style.backgroundColor"))n->bg=color(value,n->bg);
    else if(eq(property,"style.display")){n->hidden=eq(value,"none");n->display=eq(value,"flex")?FMW_FLEX:eq(value,"grid")?FMW_GRID:FMW_BLOCK;}
    else if(eq(property,"style.fontSize")){u32 v=number(value,72);if(v<10)return false;n->font_px=(u16)v;}
    else if(eq(property,"style.width")){n->width=(u16)number(value,2560);u32 len=(u32)k_strlen(value);n->width_pct=len&&value[len-1]=='%';if(n->width_pct&&n->width>100)n->width=100;}
    else if(eq(property,"style.height"))n->height=(u16)number(value,2000);
    else if(eq(property,"hidden"))n->hidden=eq(value,"true")||eq(value,"1");
    else return false;
    return true;
}
#ifdef FALCON_QUICKJS_WORKER
/* Safe rendering projection for generated DOM. No executable handlers,
 * links, images, scripts or external requests are synthesized from IPC. */
bool fmw_js_append_render_node(fmw_page_t*p,i32 parent,const char*tag,const char*id,const char*klass,const char*text,bool hidden){
    if(!p||parent<0||parent>=(i32)p->count||p->count>=FJ_NODES||p->count>=FMW_NODES)return false;
    const char*safe="span";
    const char*const tags[]={"span","div","p","b","strong","i","em","small","code","pre","br","ul","ol","li","h1","h2","h3","section","article","label","s","u","mark","blockquote"};
    for(u32 j=0;j<sizeof tags/sizeof tags[0];j++)if(eq(tag,tags[j])){safe=tags[j];break;}
    i32 at=(i32)p->count++;fmw_node_t*n=&p->nodes[at];fmw_node_t*par=&p->nodes[parent];css_node_attrs[at][0]=0;css_inline[at][0]=0;css_hidden_attrs[at]=hidden;
    node_defaults(n,(i16)parent,par->color);
    strcopy(n->tag,sizeof n->tag,safe);strcopy(n->id,sizeof n->id,id);strcopy(n->klass,sizeof n->klass,klass);strcopy(n->text,sizeof n->text,text);
    n->font_px=par->font_px;n->line_height_pct=par->line_height_pct;n->bold=par->bold||eq(safe,"strong")||eq(safe,"b");
    if(eq(safe,"span")||eq(safe,"b")||eq(safe,"strong")||eq(safe,"i")||eq(safe,"em")||eq(safe,"small")||eq(safe,"code")||eq(safe,"s")||eq(safe,"u")||eq(safe,"mark")){n->inline_run=1;n->gap=0;n->padding=0;for(u32 j=0;j<4;j++)n->pad[j]=0;}
    apply_rules(p,n,at);if(hidden)n->hidden=1;
    return true;
}
static fmw_module_resource_fn module_load;static void*module_ctx;static const char*module_base;
void fmw_set_module_loader(fmw_module_resource_fn fn,void*ctx,const char*base){module_load=fn;module_ctx=ctx;module_base=base;}
#endif
static char external_text[FMW_RESOURCE_LIMIT+1u];
static i32 load_resource(fmw_page_t*page,fmw_resource_fn load,void*ctx,const char*ref,bool script){
    if(!load||!ref[0])return -1;
    if(page->resources_loaded+page->resources_failed>=FMW_RESOURCES||page->resource_bytes>=FMW_RESOURCE_TOTAL){
        page->limits_hit++;page->resource_limits++;return -1;
    }
    u32 cap=FMW_RESOURCE_TOTAL-page->resource_bytes+1u;
    if(cap>sizeof external_text)cap=sizeof external_text;
    i32 n=load(ctx,ref,script,external_text,cap);
    if(n<0||(u32)n>=cap){page->resources_failed++;if(script)page->script_failed++;else page->css_failed++;return -1;}
    page->resource_bytes+=(u32)n;
    for(i32 i=0;i<n;i++)if(!external_text[i]){page->resources_failed++;if(script)page->script_failed++;else page->css_failed++;return -1;}
    external_text[n]=0;page->resources_loaded++;return n;
}
bool falco_miniweb_parse_viewport(fmw_page_t*page,const char*html,fmw_resource_fn load,void*ctx,u32 viewport){
    if(!viewport)viewport=1024;
    if(!page||!html)return false;
    k_memset(page,0,sizeof *page);page->page_bg=0xFFFFFFu;page->page_fg=0x273346u;
    rule_count=0;css_pool_used=0;css_pool_full=false;custom_count=0;custom_overflow=false;css_viewport=viewport;css_root_px=16;css_page=page;css_scope=-2;
    k_memset(custom,0,sizeof custom);k_memset(css_inline,0,sizeof css_inline);k_memset(css_hidden_attrs,0,sizeof css_hidden_attrs);css_html_inline[0]=css_body_inline[0]=0;
    k_memset(css_node_attrs,0,sizeof css_node_attrs);css_html_attrs[0]=css_body_attrs[0]=0;
    node_defaults(&css_html,-3,page->page_fg);strcopy(css_html.tag,sizeof css_html.tag,"html");
    node_defaults(&page->root,-1,page->page_fg);strcopy(page->root.tag,sizeof page->root.tag,"body");page->root.margin_top=page->root.margin_bottom=page->root.margin_left=page->root.margin_right=8;
    const char*p=html;
    /* Collect inline and linked CSS in document order. Do not interpret
     * markup hidden inside comments, scripts, or style bodies. */
    for(u32 i=0;p[i]&&i<FMW_HTML_LIMIT-1u;){
        if(!work_ok())return false;
        if(p[i]!='<'){i++;continue;}
        if(starts(p+i,"<!--")){const char*e=find_ci(p+i+4,"-->");if(!e)break;i=(u32)(e-p)+3;continue;}
        const char*name=p+i+1,*b=name;while(tag_char(*b))b++;
        char tag[16];slice(tag,sizeof tag,name,b);
        const char*gt=b;char q=0;
        while(*gt&&(u32)(gt-p)<FMW_HTML_LIMIT){if(q){if(*gt==q)q=0;}else if(*gt==39||*gt=='"')q=*gt;else if(*gt=='>')break;gt++;}
        if(*gt!='>')break;i=(u32)(gt-p)+1;
        if(eq(tag,"html")||eq(tag,"body")){char*raw=eq(tag,"html")?css_html_attrs:css_body_attrs;fmw_node_t*n=eq(tag,"html")?&css_html:&page->root;slice(raw,1024,b,gt);attr(b,gt,"class",n->klass,sizeof n->klass);attr(b,gt,"id",n->id,sizeof n->id);attr(b,gt,"style",eq(tag,"html")?css_html_inline:css_body_inline,512);}
        if(eq(tag,"template")||eq(tag,"noscript")){
            const char*end=find_ci(p+i,eq(tag,"template")?"</template>":"</noscript>");if(!end)break;i=(u32)(end-p)+11u;continue;
        }
        if(eq(tag,"style")||eq(tag,"script")){
            const char*end=find_ci(p+i,eq(tag,"style")?"</style>":"</script>");if(!end)break;
            if(eq(tag,"style"))parse_css(page,p+i,end,viewport,0);
            i=(u32)(end-p)+(eq(tag,"style")?8u:9u);
        }else if(eq(tag,"link")){
            char rel[40],href[1024],media[100];attr(b,gt,"rel",rel,sizeof rel);attr(b,gt,"href",href,sizeof href);attr(b,gt,"media",media,sizeof media);
            if(eq(rel,"stylesheet")&&media_matches(media,viewport)){
                i32 n=load_resource(page,load,ctx,href,false);if(n>=0)parse_css(page,external_text,external_text+n,viewport,0);
            }
        }
    }
    if(!work_ok())return false;
    index_rules();
    apply_rules(page,&css_html,-2);page->root.color=page->root.inherited_color=css_html.color;page->root.font_px=css_html.font_px;page->root.line_height_pct=css_html.line_height_pct;
    if(css_html.bg!=0xffffffffu)page->root.bg=css_html.bg;
    apply_rules(page,&page->root,-1);
    page->page_bg=page->root.bg==0xffffffffu?page->page_bg:page->root.bg;page->page_fg=page->root.color;
    static const char*scripts[FMW_SCRIPTS];static char sources[FMW_SCRIPTS][1024];static u8 modules[FMW_SCRIPTS];
#ifdef FALCON_QUICKJS_WORKER
    static char integrities[FMW_SCRIPTS][256];
    static char current_attrs[FMW_SCRIPTS][FJ_DATA_ATTR];
    static u32 current_parent[FMW_SCRIPTS],current_before[FMW_SCRIPTS];
    static bool current_valid[FMW_SCRIPTS],classic_anonymous[FMW_SCRIPTS];
    static char js_attrs[FJ_NODES][FJ_ATTR],root_attrs[3][FJ_ROOT_ATTR],meta_attrs[FJ_HEAD_META][FJ_META_ATTR];
    const char*import_map=0;u32 import_map_size=0,meta_count=0;
    static const char*data_scripts[FJ_DATA_SCRIPTS];static u32 data_sizes[FJ_DATA_SCRIPTS],data_parents[FJ_DATA_SCRIPTS],data_before[FJ_DATA_SCRIPTS];
    bool in_body=false;static char data_attrs[FJ_DATA_SCRIPTS][FJ_DATA_ATTR];
    u32 data_count=0,data_used=0;
    k_memset(js_attrs,0,sizeof js_attrs);k_memset(root_attrs,0,sizeof root_attrs);
#endif
    u32 sizes[FMW_SCRIPTS],script_count=0;i32 cur=-1;u32 depth=0;
    for(u32 i=0;p[i]&&i<FMW_HTML_LIMIT-1u;){
        if(!work_ok())return false;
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
        const char*name=tag;while(tag_char(*tag))tag++;
        char node_tag[32];slice(node_tag,sizeof node_tag,name,tag);
        const char*gt=tag;char q=0;
        while(*gt&&(u32)(gt-p)<FMW_HTML_LIMIT){
            if(q){if(*gt==q)q=0;}
            else if(*gt==39||*gt=='"')q=*gt;
            else if(*gt=='>')break;
            gt++;
        }
        if(*gt!='>')break;
        i=(u32)(gt-p)+1u;
        #ifdef FALCON_QUICKJS_WORKER
        if(eq(node_tag,"body"))in_body=!closing;
        #endif
        if(!closing&&(eq(node_tag,"template")||eq(node_tag,"noscript"))){
            const char*end=find_ci(p+i,eq(node_tag,"template")?"</template>":"</noscript>");if(!end)break;i=(u32)(end-p)+11u;continue;
        }
        const char*svg_end=0;
        if(!closing&&eq(node_tag,"svg")){svg_end=find_ci(p+i,"</svg>");if(!svg_end)continue;}
        if(!closing&&eq(node_tag,"br")){if(cur>=0){fmw_node_t*n=&page->nodes[cur];u32 len=(u32)k_strlen(n->text);
            /* A heading with child spans already has separate block runs.
             * Do not insert an extra empty parent line before those runs. */
            if(len&&len+1<sizeof n->text){n->text[len]='\n';n->text[len+1]=0;}}continue;}
        if(eq(node_tag,"style")||eq(node_tag,"script")||eq(node_tag,"title")){
            if(!closing){
                char close[22]="</";u32 n=2;
                for(u32 k=0;node_tag[k]&&n+2<sizeof close;k++)close[n++]=node_tag[k];
                close[n++]='>';close[n]=0;
                const char*end=find_ci(p+i,close);if(!end)break;
                if(eq(node_tag,"script")){
                    char src[1024],type[40];attr(tag,gt,"src",src,sizeof src);attr(tag,gt,"type",type,sizeof type);
                    u32 count=(u32)(end-(p+i));
                    bool module=eq(type,"module");
#ifdef FALCON_QUICKJS_WORKER
                    /* Non-executable JSON script nodes remain available to DOM
                     * consumers. Preserve the actual source, never invent client data. */
                    if(!src[0]&&(eq(type,"application/json")||eq(type,"application/ld+json"))){
                        if(data_count<FJ_DATA_SCRIPTS&&count<=FJ_DATA_POOL-data_used){
                            data_scripts[data_count]=p+i;data_sizes[data_count]=count;
                            data_parents[data_count]=cur>=0?(u32)cur+2u:in_body?1u:0u;data_before[data_count]=page->count;
                            slice(data_attrs[data_count],FJ_DATA_ATTR,tag,gt);data_used+=count;data_count++;
                        }else {page->script_limits++;page->limits_hit++;}
                    }
                    /* Only the first document import map, before any module, is registered. */
                    if(eq(type,"importmap")&&!src[0]&&!import_map&&count&&count<FJ_IMPORT_MAP){
                        bool prior_module=false;for(u32 j=0;j<script_count;j++)if(modules[j])prior_module=true;
                        if(!prior_module){import_map=p+i;import_map_size=count;}
                    }
#endif
                    bool executable=!type[0]||eq(type,"text/javascript")||eq(type,"application/javascript")||eq(type,"text/ecmascript")||eq(type,"application/ecmascript");
#ifdef FALCON_QUICKJS_WORKER
                    if(module||(executable&&src[0])){
                        char credentials[40],integrity[256];
                        attr(tag,gt,"crossorigin",credentials,sizeof credentials);attr(tag,gt,"integrity",integrity,sizeof integrity);
                        if(eq(credentials,"use-credentials")||k_strlen(src)>=(i32)sizeof src-1||k_strlen(integrity)>=(i32)sizeof integrity-1){if(module)page->module_scripts++;else page->script_failed++;module=false;executable=false;}
                        else if(!src[0]||module_load)executable=true;
                        else if(module)page->module_scripts++;
                    }
#else
                    if(module)page->module_scripts++;
#endif
                    if(executable){
                        if(script_count>=FMW_SCRIPTS){page->limits_hit++;page->script_limits++;i=(u32)(end-p)+(u32)k_strlen(close);continue;}
                        if(src[0]||count<=FMW_SCRIPT_LIMIT){
                            scripts[script_count]=p+i;sizes[script_count]=count;modules[script_count]=(u8)module;strcopy(sources[script_count],sizeof sources[0],src);
#ifdef FALCON_QUICKJS_WORKER
                            attr(tag,gt,"integrity",integrities[script_count],sizeof integrities[0]);
                            current_valid[script_count]=(u32)(gt-tag)<sizeof current_attrs[0];
                            if(current_valid[script_count])slice(current_attrs[script_count],sizeof current_attrs[0],tag,gt);
                            classic_anonymous[script_count]=!module&&src[0]&&
                                !attr_present(tag,gt,"crossorigin")&&!attr_present(tag,gt,"integrity");
                            current_parent[script_count]=cur>=0?(u32)cur+2u:in_body?1u:0u;
                            current_before[script_count]=page->count;
#endif
                            script_count++;
                        }else{page->limits_hit++;page->script_limits++;}
                    }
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
        #ifdef FALCON_QUICKJS_WORKER
        if(eq(node_tag,"html")||eq(node_tag,"head")||eq(node_tag,"body")){
            u32 r=eq(node_tag,"html")?0u:eq(node_tag,"head")?1u:2u;
            slice(root_attrs[r],sizeof root_attrs[r],tag,gt);
        }
        if(eq(node_tag,"meta")&&meta_count<FJ_HEAD_META){slice(meta_attrs[meta_count],FJ_META_ATTR,tag,gt);meta_count++;}
        #endif
        if(eq(node_tag,"body"))continue;
        if(eq(node_tag,"source")){
            if(cur>=0){fmw_node_t*m=&page->nodes[cur];
                if((eq(m->tag,"video")||eq(m->tag,"audio"))&&!m->href[0]){
                    attr(tag,gt,"src",m->href,sizeof m->href);
                    if(k_strlen(m->href)>=(i32)sizeof m->href-1)m->href[0]=0;
                }
            }
            continue;
        }
        if(eq(node_tag,"br")){if(cur>=0){fmw_node_t*n=&page->nodes[cur];u32 at=(u32)k_strlen(n->text);if(at+1<sizeof n->text){n->text[at]='\n';n->text[at+1]=0;}}continue;}
        if(!is_node(node_tag)||page->count>=FMW_NODES||depth>=FMW_DEPTH){
            if(is_node(node_tag)){
                page->limits_hit++;
                if(page->count>=FMW_NODES)page->node_limits++;else page->depth_limits++;
            }
            if(svg_end)i=(u32)(svg_end-p)+6u;continue;
        }
        i32 parent=cur;cur=(i32)page->count++;depth++;
        fmw_node_t*n=&page->nodes[cur];node_defaults(n,(i16)parent,parent>=0?page->nodes[parent].color:page->page_fg);
        strcopy(n->tag,sizeof n->tag,node_tag);
        slice(css_node_attrs[cur],sizeof css_node_attrs[0],tag,gt);
        strcopy(n->id,sizeof n->id,"");
        if(eq(node_tag,"a"))n->color=0x1767C2u;
        n->line_height_pct=parent>=0?page->nodes[parent].line_height_pct:page->root.line_height_pct;
        if(eq(node_tag,"button")){n->bg=0xE2EDFFu;n->padding=6;for(u32 side=0;side<4;side++)n->pad[side]=6;}
        n->font_px=eq(node_tag,"h1")?34:eq(node_tag,"h2")?26:eq(node_tag,"h3")?22:(parent>=0?page->nodes[parent].font_px:page->root.font_px);
        if(eq(node_tag,"span")||eq(node_tag,"strong")||eq(node_tag,"em")||eq(node_tag,"small")||eq(node_tag,"b")||eq(node_tag,"i")){n->padding=0;n->gap=0;n->inline_run=1;}
        n->bold=eq(node_tag,"h1")||eq(node_tag,"h2")||eq(node_tag,"h3")||eq(node_tag,"strong")||eq(node_tag,"b")||(parent>=0&&page->nodes[parent].bold);
        n->button=eq(node_tag,"button");
        #ifdef FALCON_QUICKJS_WORKER
        if((u32)cur<FJ_NODES)slice(js_attrs[cur],FJ_ATTR,tag,gt);
        #endif
        attr(tag,gt,"id",n->id,sizeof n->id);
        attr(tag,gt,"class",n->klass,sizeof n->klass);
        attr(tag,gt,"onclick",n->onclick,sizeof n->onclick);
        if(eq(node_tag,"a"))attr(tag,gt,"href",n->href,sizeof n->href);
        if(eq(node_tag,"video")||eq(node_tag,"audio")||eq(node_tag,"iframe")){
            attr(tag,gt,"src",n->href,sizeof n->href);
            if(k_strlen(n->href)>=(i32)sizeof n->href-1||(eq(node_tag,"iframe")&&attr_present(tag,gt,"srcdoc")))n->href[0]=0;
            n->onclick[0]=0;n->button=1;n->padding=8;
            for(u32 j=0;j<4;j++)n->pad[j]=8;
            n->bg=0xe2edffu;n->color=0x173b6du;
            strcopy(n->text,sizeof n->text,eq(node_tag,"iframe")?(attr_present(tag,gt,"srcdoc")?"Inline frame unsupported":"Open embedded page (link)"):eq(node_tag,"video")?"Open video in Falcon Media":"Open audio in Falcon Media");
        }
        if(eq(node_tag,"img")){
            char dim[12];attr(tag,gt,"src",n->image_src,sizeof n->image_src);attr(tag,gt,"alt",n->text,sizeof n->text);
            attr(tag,gt,"width",dim,sizeof dim);n->width=(u16)number(dim,2560);
            attr(tag,gt,"height",dim,sizeof dim);n->height=(u16)number(dim,2000);
            n->padding=0;
        }
        attr(tag,gt,"style",css_inline[cur],sizeof css_inline[0]);
        css_hidden_attrs[cur]=attr_present(tag,gt,"hidden");
        apply_rules(page,n,cur);
        if(css_hidden_attrs[cur])n->hidden=1;
        if(eq(node_tag,"details"))n->details_closed=!attr_present(tag,gt,"open");
        if(eq(node_tag,"summary")&&parent>=0&&eq(page->nodes[parent].tag,"details"))n->button=1;
        if(n->button)page->buttons++;
        if(svg_end){svg_read(n,tag,gt,p+i,svg_end);i=(u32)(svg_end-p)+6u;if(!n->svg_count)n->hidden=1;cur=parent;depth--;}
        else if(eq(node_tag,"iframe")){
            const char*end=find_ci(p+i,"</iframe>");
            if(end)i=(u32)(end-p)+9u;
            cur=parent;depth--;
        }else if(eq(node_tag,"img")||(gt>tag&&gt[-1]=='/')){cur=parent;depth--;}
    }
    #ifdef FALCON_QUICKJS_WORKER
    fmw_quickjs_set_document(import_map,import_map_size,&js_attrs[0][0],&root_attrs[0][0],&meta_attrs[0][0],meta_count,viewport);
    fmw_quickjs_set_data_scripts(data_scripts,data_sizes,&data_attrs[0][0],data_parents,data_before,data_count);
    #endif
    for(u32 j=0;j<script_count;j++){
        if(!work_ok()){
#ifdef FALCON_QUICKJS_WORKER
            fmw_quickjs_set_document(0,0,0,0,0,0,0);
#endif
            return false;
        }
        const char*src=scripts[j];u32 n=sizes[j];
#ifdef FALCON_QUICKJS_WORKER
        if(modules[j]&&sources[j][0]&&module_base&&module_load){
            u32 end=j+1;while(end<script_count&&modules[end]&&sources[end][0])end++;
            if(end-j>1){
                if(!fmw_quickjs_graph_batch(page,module_base,sources+j,integrities+j,end-j,module_load,module_ctx))page->module_scripts+=end-j;
                j=end-1;continue;
            }
        }
        if(modules[j]||(module_base&&module_load)){
            fmw_quickjs_set_current_script(!modules[j]&&current_valid[j]?current_attrs[j]:0,current_parent[j],current_before[j]);
            fmw_quickjs_set_classic_script(classic_anonymous[j]);
            /* Native HTTPS inline and external scripts use QuickJS.
             * Non-network legacy documents retain their click-state VM. */
            bool ok=module_base&&module_load?fmw_quickjs_graph(page,module_base,sources[j],src,n,integrities[j],module_load,module_ctx,modules[j]!=0):
                !sources[j][0]&&fmw_quickjs_module(page,src,n);
            fmw_quickjs_set_current_script(0,0,0);fmw_quickjs_set_classic_script(false);
            if(!ok){if(modules[j])page->module_scripts++;else page->js_errors++;
#ifdef FALCON_QEMU_BROWSER_TEST
                const char*tag="\nFALCO:SCRIPT-FAILED index=";while(*tag)outb(0xe9,(u8)*tag++);char number[16];k_itoa((i32)j,number,10);for(u32 k=0;number[k];k++)outb(0xe9,(u8)number[k]);
                tag=sources[j][0]?" external\n":" inline\n";while(*tag)outb(0xe9,(u8)*tag++);
#endif
            }
            continue;
        }
#endif
        if(sources[j][0]){i32 got=load_resource(page,load,ctx,sources[j],true);if(got<0)continue;src=external_text;n=(u32)got;}
#ifdef FALCON_QUICKJS_WORKER
        /* Preserve legacy click state for non-network documents. */
#endif
        page->js_mutations+=fmw_js_run(page,src,n);
    }
    #ifdef FALCON_QUICKJS_WORKER
    fmw_quickjs_set_document(0,0,0,0,0,0,0);
    #endif
    for(u32 j=0;j<page->count;j++){fmw_node_t*n=&page->nodes[j];
        if(n->parent>=0&&page->nodes[n->parent].details_closed&&!eq(n->tag,"summary")&&!n->hidden){n->hidden=1;n->details_suppressed=1;}
    }
    return work_ok()&&page->count>0;
}
const char*fmw_render_inline(const fmw_page_t*p,u32 id){return p==css_page&&id<p->count?css_inline[id]:"";}
bool fmw_render_hidden(const fmw_page_t*p,u32 id){return id<p->count&&(p==css_page?css_hidden_attrs[id]!=0:p->nodes[id].hidden!=0);}
bool fmw_render_update(fmw_page_t*p,u32 id,const char*node_id,const char*klass,bool hidden,const char*style){
    if(!p||id>=p->count)return false;fmw_node_t*n=&p->nodes[id];
    bool changed=!str_same(n->id,node_id,false)||!str_same(n->klass,klass,false)||fmw_render_hidden(p,id)!=hidden||(style&&!str_same(fmw_render_inline(p,id),style,false));
    if(!changed)return false;strcopy(n->id,sizeof n->id,node_id);strcopy(n->klass,sizeof n->klass,klass);
    if(p==css_page){css_hidden_attrs[id]=hidden;if(style)strcopy(css_inline[id],sizeof css_inline[id],style);}else{n->hidden=hidden;if(style)declarations(n,style,(u32)k_strlen(style));}
    return true;
}
bool fmw_render_restyle(fmw_page_t*p){
    if(!p)return false;if(p!=css_page)return true;
    /* Old computed styles must not survive a class/style removal. The
     * markup fields, image payloads and SVG geometry are retained. */
    k_memset(custom,0,sizeof custom);custom_count=0;custom_overflow=false;
    fmw_node_t saved=css_html;node_defaults(&css_html,-3,0x273346u);strcopy(css_html.tag,sizeof css_html.tag,"html");strcopy(css_html.id,sizeof css_html.id,saved.id);strcopy(css_html.klass,sizeof css_html.klass,saved.klass);apply_rules(p,&css_html,-2);
    saved=p->root;node_defaults(&p->root,-1,css_html.color);strcopy(p->root.tag,sizeof p->root.tag,"body");strcopy(p->root.id,sizeof p->root.id,saved.id);strcopy(p->root.klass,sizeof p->root.klass,saved.klass);p->root.font_px=css_html.font_px;p->root.line_height_pct=css_html.line_height_pct;p->root.bg=css_html.bg;p->root.margin_top=p->root.margin_bottom=p->root.margin_left=p->root.margin_right=8;apply_rules(p,&p->root,-1);p->page_bg=p->root.bg==0xffffffffu?0xffffffu:p->root.bg;p->page_fg=p->root.color;
    for(u32 i=0;i<p->count;i++){
        if(!work_ok())return false;fmw_node_t*n=&p->nodes[i];saved=*n;i16 parent=n->parent;const fmw_node_t*par=parent>=0?&p->nodes[parent]:&p->root;
        node_defaults(n,parent,par->color);
        /* All markup fields precede the computed style data. */
        strcopy(n->id,sizeof n->id,saved.id);strcopy(n->klass,sizeof n->klass,saved.klass);strcopy(n->tag,sizeof n->tag,saved.tag);strcopy(n->text,sizeof n->text,saved.text);strcopy(n->onclick,sizeof n->onclick,saved.onclick);strcopy(n->href,sizeof n->href,saved.href);strcopy(n->listener,sizeof n->listener,saved.listener);strcopy(n->image_src,sizeof n->image_src,saved.image_src);
        n->image_slot=saved.image_slot;n->image_width=saved.image_width;n->image_height=saved.image_height;n->svg_count=saved.svg_count;n->svg_width=saved.svg_width;n->svg_height=saved.svg_height;n->svg_x=saved.svg_x;n->svg_y=saved.svg_y;for(u32 k=0;k<FMW_SVG_PATHS;k++)n->svg[k]=saved.svg[k];
        n->font_px=eq(n->tag,"h1")?34:eq(n->tag,"h2")?26:eq(n->tag,"h3")?22:par->font_px;n->line_height_pct=par->line_height_pct;n->bold=par->bold||eq(n->tag,"h1")||eq(n->tag,"h2")||eq(n->tag,"h3")||eq(n->tag,"strong")||eq(n->tag,"b");n->button=saved.button;n->details_closed=saved.details_closed;n->js_removed=saved.js_removed;
        if(eq(n->tag,"a"))n->color=0x1767c2u;
        if(eq(n->tag,"button")||eq(n->tag,"video")||eq(n->tag,"audio")||eq(n->tag,"iframe")){n->bg=0xe2edffu;n->padding=eq(n->tag,"button")?6:8;for(u32 k=0;k<4;k++)n->pad[k]=n->padding;}
        if(eq(n->tag,"span")||eq(n->tag,"strong")||eq(n->tag,"em")||eq(n->tag,"small")||eq(n->tag,"b")||eq(n->tag,"i")||eq(n->tag,"code"))n->inline_run=1;
        if(eq(n->tag,"img")){char dim[12];const char*raw=css_node_attrs[i],*end=raw+k_strlen(raw);attr(raw,end,"width",dim,sizeof dim);n->width=(u16)number(dim,2560);attr(raw,end,"height",dim,sizeof dim);n->height=(u16)number(dim,2000);}
        if(n->svg_width&&n->svg_height){u32 ratio=(u32)n->svg_width*1000u/n->svg_height;if(ratio>=100&&ratio<=10000)n->aspect_milli=(u16)ratio;}
        apply_rules(p,n,(i32)i);
        if(css_hidden_attrs[i]||n->js_removed||(eq(n->tag,"svg")&&!n->svg_count))n->hidden=1;
        if(parent>=0&&p->nodes[parent].details_closed&&!eq(n->tag,"summary")&&!n->hidden){n->hidden=1;n->details_suppressed=1;}
    }
    return !custom_overflow&&work_ok();
}
bool falco_miniweb_parse_with_resources(fmw_page_t*page,const char*html,fmw_resource_fn load,void*ctx){return falco_miniweb_parse_viewport(page,html,load,ctx,1024);}
bool falco_miniweb_parse(fmw_page_t*page,const char*html){return falco_miniweb_parse_with_resources(page,html,0,0);}
bool falco_miniweb_action(fmw_page_t*page,u32 index){
    if(!page||index>=page->count)return false;
    fmw_node_t*n=&page->nodes[index];
    if(eq(n->tag,"summary")&&n->parent>=0&&eq(page->nodes[n->parent].tag,"details")){
        fmw_node_t*d=&page->nodes[n->parent];d->details_closed=!d->details_closed;
        for(u32 j=0;j<page->count;j++){fmw_node_t*x=&page->nodes[j];if(x->parent!=n->parent||eq(x->tag,"summary"))continue;
            if(d->details_closed){if(!x->hidden){x->hidden=1;x->details_suppressed=1;}}
            else if(x->details_suppressed){x->hidden=0;x->details_suppressed=0;}
        }return true;
    }
    return fmw_js_click(page,index);
}
