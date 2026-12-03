/* FalconScript: a deliberately bounded JS language subset for MiniWeb.
 * Real parsing and evaluation, no substring execution. Integer/string/bool
 * values, variables, arithmetic/comparison, zero-argument functions, if/while,
 * DOM references, property writes and named click listeners. No native bridge,
 * file/network/eval, prototype access, floating point, or arbitrary kernel code.
 * Unsupported syntax stops its script; budgets bound loops and recursion.
 */
#include "falco_miniweb.h"
typedef fmw_js_value_t value_t;
typedef struct{fmw_page_t*page;u32 fuel,changes;bool failed;} vm_t;
typedef struct{vm_t*v;const char*p,*end;u32 depth;} parser_t;
typedef struct{char name[32],prop[40];i32 var,node;} ref_t;
static bool eq(const char*a,const char*b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
static void copy(char*d,u32 cap,const char*s){u32 i=0;while(s[i]&&i+1<cap){d[i]=s[i];i++;}d[i]=0;}
static bool alpha(char c){return(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||c=='$';}
static bool digit(char c){return c>='0'&&c<='9';}
static bool identchar(char c){return alpha(c)||digit(c);}
static void bad(parser_t*p){p->v->failed=true;}
static bool charge(parser_t*p){if(!p->v->fuel||p->v->failed){bad(p);return false;}p->v->fuel--;return true;}
static void ws(parser_t*p){
    while(p->p<p->end){
        char c=*p->p;
        if(c==' '||c=='\n'||c=='\t'||c=='\r'){p->p++;continue;}
        if(p->end-p->p>=2&&p->p[0]=='/'&&p->p[1]=='/'){p->p+=2;while(p->p<p->end&&*p->p!='\n')p->p++;continue;}
        if(p->end-p->p>=2&&p->p[0]=='/'&&p->p[1]=='*'){
            p->p+=2;while(p->end-p->p>=2&&!(p->p[0]=='*'&&p->p[1]=='/'))p->p++;
            if(p->end-p->p<2){bad(p);p->p=p->end;return;}p->p+=2;continue;
        }break;
    }
}
static bool token(parser_t*p,const char*s){
    ws(p);u32 n=(u32)k_strlen(s);if(p->end-p->p<(i32)n)return false;
    for(u32 i=0;i<n;i++)if(p->p[i]!=s[i])return false;
    if(n&&identchar(s[n-1])&&p->end-p->p>(i32)n&&identchar(p->p[n]))return false;
    p->p+=n;return true;
}
static bool expect(parser_t*p,const char*s){if(token(p,s))return true;bad(p);return false;}
static bool identifier(parser_t*p,char*out,u32 cap){
    ws(p);if(p->p==p->end||!alpha(*p->p))return false;
    u32 n=0;while(p->p<p->end&&identchar(*p->p)){
        if(n+1>=cap){bad(p);return false;}out[n++]=*p->p++;
    }out[n]=0;return true;
}
static bool quoted(parser_t*p,char*out,u32 cap){
    ws(p);if(p->p==p->end||(*p->p!='"'&&*p->p!=39))return false;
    char q=*p->p++;u32 n=0;
    while(p->p<p->end){
        char c=*p->p++;if(c==q){out[n]=0;return true;}
        if(c=='\\'){if(p->p==p->end)break;c=*p->p++;
            if(c=='n')c='\n';else if(c=='t')c='\t';else if(c=='r')c='\r';
            else if(c!='\\'&&c!='"'&&c!=39){bad(p);return false;}}
        if(!c||n+1>=cap){bad(p);return false;}out[n++]=c;
    }bad(p);return false;
}
static value_t val(u8 type,i32 n){value_t v={0};v.type=type;v.n=n;return v;}
static value_t string(const char*s){value_t v=val(FJS_STRING,0);copy(v.s,sizeof v.s,s);return v;}
static bool truth(value_t v){return v.type==FJS_STRING?v.s[0]!=0:v.type==FJS_NODE?v.n>=0:v.type!=FJS_NULL&&v.n!=0;}
static void decimal(i32 n,char*s){
    u32 x=n<0?(u32)(-(i64)n):(u32)n;char temp[12];u32 i=0,j=0;
    do{temp[i++]=(char)('0'+x%10);x/=10;}while(x);
    if(n<0)s[j++]='-';while(i)s[j++]=temp[--i];s[j]=0;
}
static void tostring(value_t v,char*s){
    if(v.type==FJS_STRING)copy(s,224,v.s);
    else if(v.type==FJS_BOOL)copy(s,224,v.n?"true":"false");
    else if(v.type==FJS_NULL||(v.type==FJS_NODE&&v.n<0))copy(s,224,"null");
    else if(v.type==FJS_NODE)copy(s,224,"[object Element]");
    else decimal(v.n,s);
}
static bool numeric(value_t v,i32*n){if(v.type!=FJS_INT&&v.type!=FJS_BOOL)return false;*n=v.n;return true;}
static i32 find_var(vm_t*v,const char*s){for(u32 i=0;i<v->page->var_count;i++)if(eq(v->page->vars[i].name,s))return(i32)i;return -1;}
static i32 find_func(vm_t*v,const char*s){for(u32 i=0;i<v->page->func_count;i++)if(eq(v->page->funcs[i].name,s))return(i32)i;return -1;}
static bool has_class(const char*classes,const char*name){
    const char*p=classes;while(*p){while(*p==' ')p++;const char*b=p;while(*p&&*p!=' ')p++;u32 n=(u32)(p-b);if(n==(u32)k_strlen(name)){u32 i=0;while(i<n&&b[i]==name[i])i++;if(i==n)return true;}}return false;
}
static i32 lookup(fmw_page_t*p,const char*s,bool css){
    for(u32 i=0;i<p->count;i++){
        fmw_node_t*n=&p->nodes[i];if(css){if(fmw_selector_score(p,(i32)i,s)>=0)return(i32)i;}
        else if(eq(n->id,s))return(i32)i;
    }return -1;
}
static value_t expr(parser_t*p,u32 level);
static bool reference(parser_t*p,ref_t*r,u32 level){
    r->var=r->node=-1;r->prop[0]=0;
    if(level>12||!identifier(p,r->name,sizeof r->name)){bad(p);return false;}
    if(eq(r->name,"document")){
        char method[32];if(!expect(p,".")||!identifier(p,method,sizeof method)||
           (!eq(method,"getElementById")&&!eq(method,"querySelector"))||!expect(p,"("))return bad(p),false;
        value_t s=expr(p,level+1);if(s.type!=FJS_STRING||!expect(p,")"))return bad(p),false;
        r->node=lookup(p->v->page,s.s,eq(method,"querySelector"));
        r->name[0]=0;
    }else r->var=find_var(p->v,r->name);
    if(token(p,".")){
        if(r->var>=0){value_t v=p->v->page->vars[r->var].value;if(v.type!=FJS_NODE){
            if(v.type!=FJS_STRING||!identifier(p,r->prop,sizeof r->prop)||!eq(r->prop,"length"))return bad(p),false;return true;
        }r->node=v.n;}
        if(r->node<0||!identifier(p,r->prop,sizeof r->prop))return bad(p),false;
        if(eq(r->prop,"style")){
            char field[24];if(!expect(p,".")||!identifier(p,field,sizeof field))return bad(p),false;
            u32 i=0;while(field[i]&&i+7<sizeof r->prop){r->prop[6+i]=field[i];i++;}r->prop[5]='.';r->prop[6+i]=0;
        }
    }
    return !p->v->failed;
}
static value_t read_ref(parser_t*p,const ref_t*r){
    if(r->var>=0&&eq(r->prop,"length")&&p->v->page->vars[r->var].value.type==FJS_STRING)return val(FJS_INT,k_strlen(p->v->page->vars[r->var].value.s));
    if(r->prop[0]&&r->node>=0){
        fmw_node_t*n=&p->v->page->nodes[r->node];
        if(eq(r->prop,"textContent")||eq(r->prop,"innerText"))return string(n->text);
        if(eq(r->prop,"hidden"))return val(FJS_BOOL,n->hidden);
        if(eq(r->prop,"id"))return string(n->id);
        if(eq(r->prop,"className"))return string(n->klass);
        if(eq(r->prop,"tagName"))return string(n->tag);
        if(eq(r->prop,"style.display"))return string(n->hidden?"none":n->display==FMW_FLEX?"flex":n->display==FMW_GRID?"grid":"block");
        bad(p);return val(FJS_NULL,0);
    }
    if(r->var>=0)return p->v->page->vars[r->var].value;
    if(!r->name[0])return r->node>=0?val(FJS_NODE,r->node):val(FJS_NULL,0);
    bad(p);return val(FJS_NULL,0);
}
static bool write_ref(parser_t*p,const ref_t*r,value_t v){
    if(r->prop[0]&&r->node>=0){
        char text[224];tostring(v,text);
        if(eq(r->prop,"hidden"))copy(text,sizeof text,truth(v)?"true":"false");
        if(!fmw_dom_set(p->v->page,(u32)r->node,r->prop,text))return bad(p),false;
        p->v->changes++;return true;
    }
    if(r->prop[0]||r->var<0||p->v->page->vars[r->var].constant)return bad(p),false;
    p->v->page->vars[r->var].value=v;return true;
}
static value_t primary(parser_t*p,u32 level){
    if(level>12||!charge(p))return val(FJS_NULL,0);
    if(token(p,"(")){value_t v=expr(p,level+1);expect(p,")");return v;}
    if(token(p,"!"))return val(FJS_BOOL,!truth(primary(p,level+1)));
    if(token(p,"-")){i32 n;if(!numeric(primary(p,level+1),&n))bad(p);return val(FJS_INT,p->v->failed?0:-n);}
    char str[224];if(quoted(p,str,sizeof str))return string(str);
    ws(p);
    if(p->p<p->end&&digit(*p->p)){
        i32 n=0;while(p->p<p->end&&digit(*p->p)){i32 d=*p->p++-'0';if(n>(1000000000-d)/10){bad(p);return val(FJS_NULL,0);}n=n*10+d;}return val(FJS_INT,n);
    }
    if(token(p,"true"))return val(FJS_BOOL,1);
    if(token(p,"false"))return val(FJS_BOOL,0);
    if(token(p,"null"))return val(FJS_NULL,0);
    ref_t r;if(reference(p,&r,level))return read_ref(p,&r);
    return val(FJS_NULL,0);
}
static value_t arith(parser_t*p,value_t a,value_t b,char op){
    if(op=='+'&&(a.type==FJS_STRING||b.type==FJS_STRING)){
        char x[224],y[224];tostring(a,x);tostring(b,y);
        u32 n=(u32)k_strlen(x),m=(u32)k_strlen(y);
        if(n+m>=sizeof x)return bad(p),val(FJS_NULL,0);
        for(u32 i=0;i<=m;i++)x[n+i]=y[i];return string(x);
    }
    i32 x,y;if(!numeric(a,&x)||!numeric(b,&y))return bad(p),val(FJS_NULL,0);
    if((op=='/'||op=='%')&&!y)return bad(p),val(FJS_NULL,0);
    i64 n=op=='+'?(i64)x+y:op=='-'?(i64)x-y:op=='*'?(i64)x*y:op=='/'?x/y:x%y;
    if(n>1000000000||n< -1000000000)return bad(p),val(FJS_NULL,0);
    return val(FJS_INT,(i32)n);
}
static value_t product(parser_t*p,u32 level){
    value_t a=primary(p,level);while(!p->v->failed){char op=token(p,"*")?'*':token(p,"/")?'/':token(p,"%")?'%':0;if(!op)break;a=arith(p,a,primary(p,level),op);}return a;
}
static value_t sum(parser_t*p,u32 level){
    value_t a=product(p,level);while(!p->v->failed){char op=token(p,"+")?'+':token(p,"-")?'-':0;if(!op)break;a=arith(p,a,product(p,level),op);}return a;
}
static bool equal(value_t a,value_t b){if(a.type!=b.type)return false;return a.type==FJS_STRING?eq(a.s,b.s):a.n==b.n;}
static value_t compare(parser_t*p,u32 level){
    value_t a=sum(p,level);
    while(!p->v->failed){
        i32 op=token(p,"===")||token(p,"==")?1:token(p,"!==")||token(p,"!=")?2:token(p,"<=")?3:token(p,">=")?4:token(p,"<")?5:token(p,">")?6:0;
        if(!op)break;value_t b=sum(p,level);i32 x,y;bool yes=false;
        if(op<=2)yes=op==1?equal(a,b):!equal(a,b);
        else if(numeric(a,&x)&&numeric(b,&y))yes=op==3?x<=y:op==4?x>=y:op==5?x<y:x>y;
        else bad(p);a=val(FJS_BOOL,yes);
    }return a;
}
static value_t expr(parser_t*p,u32 level){
    if(level>12){bad(p);return val(FJS_NULL,0);}
    /* Only pure reads in expressions; boolean operands have no side effects. */
    value_t a=compare(p,level);while(!p->v->failed&&token(p,"&&")){value_t b=compare(p,level);a=val(FJS_BOOL,truth(a)&&truth(b));}
    while(!p->v->failed&&token(p,"||")){value_t b=compare(p,level);while(!p->v->failed&&token(p,"&&")){value_t z=compare(p,level);b=val(FJS_BOOL,truth(b)&&truth(z));}a=val(FJS_BOOL,truth(a)||truth(b));}return a;
}
/* Capture a balanced source span. Strings/comments cannot impersonate code. */
static bool span(parser_t*p,char open,char close,const char**begin,const char**end){
    ws(p);if(p->p==p->end||*p->p++!=open)return bad(p),false;*begin=p->p;u32 nesting=1;
    while(p->p<p->end){
        char c=*p->p++;
        if(c==39||c=='"'){char q=c;bool closed=false;while(p->p<p->end){c=*p->p++;if(c=='\\'){if(p->p<p->end)p->p++;}else if(c==q){closed=true;break;}}if(!closed)return bad(p),false;continue;}
        if(c=='/'&&p->p<p->end&&(*p->p=='/'||*p->p=='*')){p->p--;ws(p);continue;}
        if(c==open){if(++nesting>16)return bad(p),false;}
        else if(c==close&&!--nesting){*end=p->p-1;return true;}
    }return bad(p),false;
}
static void execute(vm_t*v,const char*b,const char*e,u32 depth);
static bool call(parser_t*p,const char*name){
    i32 i=find_func(p->v,name);if(i<0||p->depth>=8)return bad(p),false;
    fmw_js_func_t*f=&p->v->page->funcs[i];execute(p->v,f->body,f->body+f->length,p->depth+1);return !p->v->failed;
}
static bool declare(parser_t*p,bool constant){
    char name[32];if(!identifier(p,name,sizeof name)||find_var(p->v,name)>=0||p->v->page->var_count>=FMW_JS_VARS)return bad(p),false;
    value_t v=val(FJS_NULL,0);if(token(p,"="))v=expr(p,0);else if(constant)return bad(p),false;
    if(p->v->failed)return false;
    fmw_js_var_t*x=&p->v->page->vars[p->v->page->var_count++];copy(x->name,sizeof x->name,name);x->value=v;x->constant=constant;return true;
}
static void statement(parser_t*p){
    if(!charge(p))return;
    if(token(p,";"))return;
    if(token(p,"let")||token(p,"var")){declare(p,false);token(p,";");return;}
    if(token(p,"const")){declare(p,true);token(p,";");return;}
    if(token(p,"function")){
        char name[32];const char*b,*e;
        if(!identifier(p,name,sizeof name)||!expect(p,"(")||!expect(p,")")||!span(p,'{','}',&b,&e))return;
        if(e-b>=FMW_JS_CODE||find_func(p->v,name)>=0||p->v->page->func_count>=FMW_JS_FUNCS)return bad(p);
        fmw_js_func_t*f=&p->v->page->funcs[p->v->page->func_count++];copy(f->name,sizeof f->name,name);
        f->length=(u16)(e-b);for(u32 i=0;i<f->length;i++)f->body[i]=b[i];f->body[f->length]=0;return;
    }
    if(token(p,"if")){
        if(!expect(p,"("))return;value_t cond=expr(p,0);if(!expect(p,")"))return;
        const char*b,*e,*ob=0,*oe=0;if(!span(p,'{','}',&b,&e))return;
        if(token(p,"else")&&!span(p,'{','}',&ob,&oe))return;
        if(p->depth>=8)return bad(p);
        if(truth(cond))execute(p->v,b,e,p->depth+1);else if(ob)execute(p->v,ob,oe,p->depth+1);return;
    }
    if(token(p,"for")){
        const char*hb,*he,*b,*e;if(!span(p,'(',')',&hb,&he)||!span(p,'{','}',&b,&e)||p->depth>=8)return bad(p);
        /* Split only top-level semicolons, respecting string literals and
         * nested parentheses. Each iteration uses the existing fuel limit. */
        const char*s1=0,*s2=0;u32 nest=0;char quote=0;
        for(const char*q=hb;q<he;q++){char ch=*q;
            if(quote){if(ch=='\\'&&q+1<he)q++;else if(ch==quote)quote=0;continue;}
            if(ch=='"'||ch==39){quote=ch;continue;}
            if(ch=='(')nest++;else if(ch==')'){if(!nest)return bad(p);nest--;}
            else if(ch==';'&&!nest){if(!s1)s1=q;else if(!s2)s2=q;else return bad(p);}
        }
        if(!s1||!s2||quote||nest)return bad(p);
        execute(p->v,hb,s1,p->depth+1);
        while(charge(p)){
            parser_t cond={p->v,s1+1,s2,p->depth+1};ws(&cond);
            value_t v=cond.p==cond.end?val(FJS_BOOL,1):expr(&cond,0);ws(&cond);
            if(cond.p!=cond.end||p->v->failed)return bad(p);
            if(!truth(v))return;
            execute(p->v,b,e,p->depth+1);execute(p->v,s2+1,he,p->depth+1);
        }return;
    }
    if(token(p,"while")){
        const char*cb,*ce,*b,*e;
        if(!span(p,'(',')',&cb,&ce)||!span(p,'{','}',&b,&e)||p->depth>=8)return bad(p);
        while(charge(p)){
            parser_t cond={p->v,cb,ce,p->depth+1};value_t v=expr(&cond,0);ws(&cond);
            if(cond.p!=cond.end||p->v->failed)return bad(p);
            if(!truth(v))return;
            execute(p->v,b,e,p->depth+1);
        }return;
    }
    ref_t r;if(!reference(p,&r,0))return;
    if(eq(r.prop,"addEventListener")){
        char event[32],fn[32];if(!expect(p,"(")||!quoted(p,event,sizeof event)||!eq(event,"click")||
            !expect(p,",")||!identifier(p,fn,sizeof fn)||!expect(p,")")||find_func(p->v,fn)<0)return bad(p);
        copy(p->v->page->nodes[r.node].listener,32,fn);token(p,";");return;
    }
    if(eq(r.prop,"onclick")){
        char fn[32];if(!expect(p,"=")||!identifier(p,fn,sizeof fn)||find_func(p->v,fn)<0)return bad(p);
        copy(p->v->page->nodes[r.node].listener,32,fn);token(p,";");return;
    }
    if(!r.prop[0]&&r.name[0]&&token(p,"(")){
        if(!expect(p,")"))return;call(p,r.name);token(p,";");return;
    }
    i32 op=token(p,"++")?1:token(p,"--")?2:token(p,"+=")?3:token(p,"-=")?4:token(p,"=")?5:0;
    if(!op)return bad(p);
    value_t v;
    if(op==5)v=expr(p,0);
    else{value_t old=read_ref(p,&r),rhs=op<=2?val(FJS_INT,1):expr(p,0);v=arith(p,old,rhs,(op==1||op==3)?'+':'-');}
    if(!p->v->failed)write_ref(p,&r,v);token(p,";");
}
static void execute(vm_t*v,const char*b,const char*e,u32 depth){
    if(depth>8){v->failed=true;return;}
    parser_t p={v,b,e,depth};
    while(!v->failed){ws(&p);if(p.p>=p.end)break;const char*old=p.p;statement(&p);if(p.p<=old){bad(&p);break;}}
}
u32 fmw_js_run(fmw_page_t*p,const char*code,u32 len){
    if(!p||!code)return 0;
    if(len>FMW_SCRIPT_LIMIT){p->limits_hit++;p->js_errors++;return 0;}
    vm_t v={p,FMW_JS_FUEL,0,false};execute(&v,code,code+len,0);
    if(v.failed)p->js_errors++;return v.changes;
}
bool fmw_js_click(fmw_page_t*p,u32 i){
    if(!p||i>=p->count||p->nodes[i].hidden)return false;
    fmw_node_t*n=&p->nodes[i];if(!n->onclick[0]&&!n->listener[0])return false;
    u32 before=p->js_errors;
    if(n->onclick[0])p->js_mutations+=fmw_js_run(p,n->onclick,(u32)k_strlen(n->onclick));
    if(n->listener[0]){
        vm_t v={p,FMW_JS_FUEL,0,false};i32 fn=find_func(&v,n->listener);
        if(fn>=0){fmw_js_func_t*f=&p->funcs[fn];execute(&v,f->body,f->body+f->length,1);}else v.failed=true;
        if(v.failed)p->js_errors++;p->js_mutations+=v.changes;
    }
    return p->js_errors==before;
}
