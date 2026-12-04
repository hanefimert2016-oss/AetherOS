#include "falco_miniweb.h"
#ifdef FALCON_QUICKJS_WORKER
#include "../workers/falco_js_abi.h"
#include "falco_http.h"
static fj_input job;
static fj_output result;
static char media_origin[FJ_MODULE_URL];
static u8 staged_video[FJ_MEDIA_TRACK],staged_audio[FJ_MEDIA_TRACK];
static u32 staged_vn,staged_an;
void fmw_quickjs_clear_media(void){staged_vn=staged_an=0;media_origin[0]=0;}
bool fmw_quickjs_media(const char*url,const u8**v,u32*vn,const u8**a,u32*an){
    if(!url||!v||!vn||!a||!an||!staged_vn||!staged_an||k_strcmp(url,media_origin))return false;
    *v=staged_video;*vn=staged_vn;*a=staged_audio;*an=staged_an;return true;
}
static const char *doc_map,*doc_attrs,*doc_roots,*doc_meta;
static u32 doc_map_size,doc_meta_count,doc_viewport,doc_data_count;
static const char*const*doc_data;static const u32*doc_data_sizes,*doc_data_parents,*doc_data_before;static const char*doc_data_attrs;
static char doc_cookie[FJ_COOKIE];
static const char *doc_current_script;
static fmw_classic_resource_fn classic_loader;
static bool doc_classic_anonymous;
void fmw_quickjs_set_classic_loader(fmw_classic_resource_fn fn){classic_loader=fn;}
void fmw_quickjs_set_classic_script(bool allowed){doc_classic_anonymous=allowed;}
static u32 doc_current_parent,doc_current_before;
void fmw_quickjs_set_current_script(const char*attrs,u32 parent,u32 before){
    doc_current_script=attrs;doc_current_parent=parent;doc_current_before=before;
}
static u32 doc_viewport_height;
static fmw_box_t snapshot_boxes[FMW_NODES];
void fmw_quickjs_set_viewport_height(u32 height){doc_viewport_height=height;}
void fmw_quickjs_set_data_scripts(const char*const*data,const u32*sizes,const char*attrs,const u32*parents,const u32*before,u32 count){doc_data=data;doc_data_sizes=sizes;doc_data_attrs=attrs;doc_data_parents=parents;doc_data_before=before;doc_data_count=count;}
void fmw_quickjs_set_document(const char*map,u32 size,const char*attrs,const char*roots,const char*meta,u32 count,u32 viewport){
    if(attrs)fmw_quickjs_clear_media();
    doc_map=map;doc_map_size=size;doc_attrs=attrs;doc_roots=roots;doc_meta=meta;doc_meta_count=count;doc_viewport=viewport;
    fmw_quickjs_set_data_scripts(0,0,0,0,0,0);fmw_quickjs_set_current_script(0,0,0);doc_classic_anonymous=false;doc_cookie[0]=0;
}
extern bool falco_quickjs_isolated(const fj_input*,fj_output*);
static u64 epoch(void){
    rtc_time_t t;rtc_now(&t);u64 days=0;const u8 md[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(t.year<1970||t.year>2099||t.month<1||t.month>12||t.day<1||t.day>31||t.hour>23||t.min>59||t.sec>59)return 0;
    for(u32 y=1970;y<t.year;y++)days+=365+(y%4==0&&(y%100!=0||y%400==0));
    for(u32 m=1;m<t.month;m++)days+=md[m-1]+(m==2&&t.year%4==0&&(t.year%100!=0||t.year%400==0));
    return (days+t.day-1)*86400u+(u64)t.hour*3600u+(u64)t.min*60u+t.sec;
}
static void bounded(char*d,u32 n,const char*s){u32 i=0;while(i+1<n&&s[i]){d[i]=s[i];i++;}d[i]=0;}
static bool prepare(fmw_page_t*p,const char*source,u32 size,bool module){
    if(!p||size>FJ_SOURCE_MAX||p->count>FJ_NODES||(!source&&size))return false;
    k_memset(&job,0,(u32)__builtin_offsetof(fj_input,pool));k_memset(&result,0,sizeof result);
    job.size=size;job.module=module;job.epoch_seconds=epoch();job.uptime_ms=(u64)g_ticks*10u;job.page.count=p->count;
    if(size)k_memcpy(job.source,source,size);
    bounded(job.root,sizeof job.root,"https://falco.invalid/page.js");
    bounded(job.document_url,sizeof job.document_url,job.root);
    job.viewport=doc_viewport?doc_viewport:1024;
    job.viewport_height=doc_viewport_height?doc_viewport_height:768;
    if(doc_map&&doc_map_size&&doc_map_size<FJ_IMPORT_MAP){job.import_map_size=doc_map_size;k_memcpy(job.import_map,doc_map,doc_map_size);}
    if(doc_attrs)k_memcpy(job.attrs,doc_attrs,p->count*FJ_ATTR);
    if(doc_roots)k_memcpy(job.root_attrs,doc_roots,sizeof job.root_attrs);
    if(doc_meta&&doc_meta_count<=FJ_HEAD_META){job.meta_count=doc_meta_count;k_memcpy(job.meta_attrs,doc_meta,doc_meta_count*FJ_META_ATTR);}
    if(doc_data&&doc_data_sizes&&doc_data_attrs&&doc_data_count<=FJ_DATA_SCRIPTS){
        for(u32 i=0;i<doc_data_count;i++){
            u32 n=doc_data_sizes[i];if(n>FJ_DATA_POOL-job.data_used)return false;
            fj_data_script*d=&job.data_scripts[job.data_count++];
            d->offset=job.data_used;d->size=n;d->parent_ref=doc_data_parents[i];d->before=doc_data_before[i];
            bounded(d->attrs,sizeof d->attrs,doc_data_attrs+i*FJ_DATA_ATTR);
            k_memcpy(job.data_pool+job.data_used,doc_data[i],n);job.data_used+=n;
        }
    }
    if(!module&&doc_current_script&&job.data_count<FJ_DATA_SCRIPTS&&
       doc_current_parent<=p->count+1u&&doc_current_before<=p->count){
        fj_data_script*d=&job.data_scripts[job.data_count++];
        d->offset=job.data_used;d->size=0;d->parent_ref=doc_current_parent;d->before=doc_current_before;
        bounded(d->attrs,sizeof d->attrs,doc_current_script);
        job.current_script=job.data_count;
    }
    bounded(job.cookie,sizeof job.cookie,doc_cookie);
    /* Native initial layout, once per graph, not per missing-module retry. */
    k_memset(snapshot_boxes,0,sizeof snapshot_boxes);
    if(p->count)fmw_layout_viewport(p,(i32)job.viewport,(i32)job.viewport_height,snapshot_boxes);
    for(u32 i=0;i<p->count;i++){
        fmw_box_t*b=&snapshot_boxes[i];fj_rect*g=&job.rects[i];
        if(b->valid){g->x=b->x;g->y=b->y;g->w=b->w;g->h=b->h;g->valid=1;g->clip=p->nodes[i].clip!=0;}
        fj_node*n=&job.page.nodes[i];fmw_node_t*m=&p->nodes[i];
        g->pad_top=m->pad[0];g->pad_right=m->pad[1];g->pad_bottom=m->pad[2];g->pad_left=m->pad[3];
        g->color=m->color;g->bg=m->bg;g->font_px=m->font_px;g->opacity=m->opacity;g->display=m->display;g->position=m->pos;g->inline_run=m->inline_run;
        bounded(n->id,sizeof n->id,m->id);bounded(n->klass,sizeof n->klass,m->klass);
        bounded(n->tag,sizeof n->tag,m->tag);bounded(n->text,sizeof n->text,m->text);n->hidden=fmw_render_hidden(p,i);bounded(job.inline_styles[i],sizeof job.inline_styles[i],fmw_render_inline(p,i));n->removed=m->js_removed!=0;n->parent=m->parent;
    }
    return true;
}
static bool apply(fmw_page_t*p){
    if(result.status!=FJ_OK||result.page.count<p->count||result.page.count>FJ_NODES||result.page.count>FMW_NODES)return false;
    const u32 old_count=p->count;
    /* Validate the entire transaction before modifying the native tree. */
    for(u32 i=0;i<old_count;i++){
        const fj_node*n=&result.page.nodes[i];
        if(n->parent!=p->nodes[i].parent||n->removed>1||n->hidden>1||(p->nodes[i].js_removed&&!n->removed))return false;
    }
    for(u32 i=old_count;i<result.page.count;i++){
        const fj_node*n=&result.page.nodes[i];
        if(n->parent<0||n->parent>=(i32)i||n->removed||result.page.nodes[n->parent].removed)return false;
        u32 depth=0;for(i32 j=n->parent;j>=0;j=result.page.nodes[j].parent)if(++depth>=FMW_DEPTH)return false;
    }
    bounded(doc_cookie,sizeof doc_cookie,result.cookie);
    bool restyle=false;
    for(u32 i=0;i<old_count;i++){
        if(result.page.nodes[i].removed){if(!p->nodes[i].js_removed){p->js_mutations++;restyle=true;}p->nodes[i].js_removed=1;p->nodes[i].hidden=1;continue;}
        if(k_strcmp(p->nodes[i].text,result.page.nodes[i].text)){bounded(p->nodes[i].text,sizeof p->nodes[i].text,result.page.nodes[i].text);p->js_mutations++;}
        const fj_node*n=&result.page.nodes[i];
        const char*style=result.style_off[i]?result.style_pool+result.style_off[i]-1u:0;
        if(fmw_render_update(p,i,n->id,n->klass,n->hidden!=0,style)){p->js_mutations++;restyle=true;}
    }
    for(u32 i=old_count;i<result.page.count;i++){
        const fj_node*n=&result.page.nodes[i];
        if(!fmw_js_append_render_node(p,n->parent,n->tag,n->id,n->klass,n->text,n->hidden!=0))return false;
        const char*style=result.style_off[i]?result.style_pool+result.style_off[i]-1u:0;
        if(style)fmw_render_update(p,i,n->id,n->klass,n->hidden!=0,style);
        p->js_mutations++;restyle=true;
    }
    if(restyle&&!fmw_render_restyle(p))return false;
    if(result.media_video_size&&result.media_audio_size&&result.media_video_size<=FJ_MEDIA_TRACK&&result.media_audio_size<=FJ_MEDIA_TRACK){
        k_memcpy(staged_video,result.media_video,result.media_video_size);k_memcpy(staged_audio,result.media_audio,result.media_audio_size);
        staged_vn=result.media_video_size;staged_an=result.media_audio_size;bounded(media_origin,sizeof media_origin,job.document_url);
    }
    return true;
}
static bool run(fmw_page_t*p,const char*s,u32 n,bool module){
    return prepare(p,s,n,module)&&falco_quickjs_isolated(&job,&result)&&apply(p);
}
bool fmw_quickjs_run(fmw_page_t*p,const char*s,u32 n){return run(p,s,n,false);}
bool fmw_quickjs_module(fmw_page_t*p,const char*s,u32 n){return run(p,s,n,true);}
static u32 sri_algorithm(const char*s,u32 n,u32*prefix){
    if(n>7&&!k_strncmp(s,"sha256-",7)){*prefix=7;return 256;}
#ifdef FALCON_BEARSSL
    if(n>7&&!k_strncmp(s,"sha384-",7)){*prefix=7;return 384;}
    if(n>7&&!k_strncmp(s,"sha512-",7)){*prefix=7;return 512;}
#endif
    return 0;
}
static bool sri_matches(const char*integrity,const char*src,u32 n){
    if(!integrity||!integrity[0])return true;
    u32 strongest=0,prefix=0;
    for(const char*s=integrity;*s;){
        while(*s==' '||*s=='\t'||*s=='\n'||*s=='\r')s++;
        const char*b=s;while(*s&&*s!=' '&&*s!='\t'&&*s!='\n'&&*s!='\r')s++;
        u32 a=sri_algorithm(b,(u32)(s-b),&prefix);if(a>strongest)strongest=a;
    }
    if(!strongest)return false;
    u8 digest[64];u32 bytes=strongest/8u;
    if(strongest==256)sha256_hash((const u8*)src,n,digest);
#ifdef FALCON_BEARSSL
    else if(strongest==384||strongest==512){if(!native_https_sri_hash(strongest,src,n,digest))return false;}
#endif
    else return false;
    static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char encoded[89];u32 at=0;
    for(u32 i=0;i<bytes;i+=3){
        u32 v=(u32)digest[i]<<16;if(i+1<bytes)v|=(u32)digest[i+1]<<8;if(i+2<bytes)v|=digest[i+2];
        encoded[at++]=alphabet[(v>>18)&63];encoded[at++]=alphabet[(v>>12)&63];
        encoded[at++]=i+1<bytes?alphabet[(v>>6)&63]:'=';encoded[at++]=i+2<bytes?alphabet[v&63]:'=';
    }
    encoded[at]=0;
    for(const char*s=integrity;*s;){
        while(*s==' '||*s=='\t'||*s=='\n'||*s=='\r')s++;
        const char*b=s;while(*s&&*s!=' '&&*s!='\t'&&*s!='\n'&&*s!='\r')s++;
        u32 len=(u32)(s-b),pfx=0;
        if(sri_algorithm(b,len,&pfx)==strongest&&len==pfx+at&&!k_strncmp(b+pfx,encoded,(i32)at))return true;
    }
    return false;
}
static void module_detail(const char*label,const char*detail){
#ifdef FALCON_QEMU_BROWSER_TEST
    const char*tag="\nFALCO:MODULE-DETAIL ";while(*tag)outb(0xe9,(u8)*tag++);while(*label)outb(0xe9,(u8)*label++);outb(0xe9,' ');
    for(u32 i=0;detail&&detail[i]&&i<FJ_DETAIL-1u;i++){u8 ch=(u8)detail[i];outb(0xe9,ch>=32u&&ch<127u?ch:' ');}outb(0xe9,'\n');
#else
    (void)label;(void)detail;
#endif
}
static bool module_fail(const char*reason){
#ifdef FALCON_QEMU_BROWSER_TEST
    const char*tag="\nFALCO:MODULE-FAIL ";while(*tag)outb(0xe9,(u8)*tag++);
    while(*reason)outb(0xe9,(u8)*reason++);outb(0xe9,'\n');
#else
    (void)reason;
#endif
    return false;
}
static bool add_module_mode(fmw_page_t*p,const char*url,const char*integrity,fmw_module_resource_fn load,void*ctx,bool classic){
    if(!load||!url||job.module_count>=FJ_MODULES||job.pool_used>=FJ_MODULE_POOL-1u)return module_fail("graph capacity");
    for(u32 j=0;j<job.module_count;j++)if(!k_strcmp(job.modules[j].url,url))return false;
    if(p->resources_loaded+p->resources_failed>=FMW_RESOURCES||p->resource_bytes>=FMW_RESOURCE_TOTAL)return false;
    u32 cap=FJ_MODULE_POOL-job.pool_used,remaining=FMW_RESOURCE_TOTAL-p->resource_bytes+1u;
    if(cap>remaining)cap=remaining;
    char*dst=job.pool+job.pool_used;
    char actual[FH_URL];actual[0]=0;i32 n=-2;
    if(classic&&classic_loader&&(!integrity||!integrity[0]))
        n=classic_loader(ctx,url,dst,cap,actual,sizeof actual);
    if(n==-2){actual[0]=0;n=load(ctx,url,dst,cap);}
    const char*identity=actual[0]?actual:url;
    if(n<=0||(u32)n>=cap){p->resources_failed++;return module_fail("HTTPS MIME CORS or transfer");}
    for(i32 k=0;k<n;k++)if(!dst[k]){p->resources_failed++;return module_fail("NUL in script");}
    if(!sri_matches(integrity,dst,(u32)n)){p->resources_failed++;return module_fail("integrity");}
    dst[n]=0;
    fj_module*m=&job.modules[job.module_count++];m->offset=job.pool_used;m->size=(u32)n;
    bounded(m->url,sizeof m->url,identity);job.pool_used+=(u32)n+1u;
    if(classic&&actual[0])bounded(job.root,sizeof job.root,actual);
    p->resources_loaded++;p->resource_bytes+=(u32)n;return true;
}
static bool add_module(fmw_page_t*p,const char*url,const char*integrity,fmw_module_resource_fn load,void*ctx){
    return add_module_mode(p,url,integrity,load,ctx,false);
}
/* Only replay GET, never a state-changing method. Failed interim
 * snapshots are not applied. Transport errors are recorded, not forged. */
static bool add_fetch(fmw_page_t*p,const char*base,const char*requested){
    if(job.fetch_count>=FJ_FETCH_MAX)return false;
    char url[FH_URL],origin[201],host[201],path[FH_PATH],origin_path[FH_PATH];
    if(!fh_resolve(base,requested,url,sizeof url)||k_strcmp(url,requested)||
       !fh_split(base,origin,origin_path)||!fh_split(url,host,path)||k_strcmp(origin,host))return false;
    for(u32 i=0;i<job.fetch_count;i++)if(!k_strcmp(job.fetches[i].url,url))return false;
    fj_fetch*f=&job.fetches[job.fetch_count++];bounded(f->url,sizeof f->url,url);
    f->offset=job.fetch_used;f->size=0;f->status=0;f->content_type[0]=0;
#ifdef FALCON_BEARSSL
    if(p->resources_loaded+p->resources_failed<FMW_RESOURCES&&p->resource_bytes<FMW_RESOURCE_TOTAL){
        static char body[FH_FETCH_RAW];u32 status=0;char type[FJ_CONTENT_TYPE];
        if(native_https_fetch_get(base,url,body,sizeof body,&status,type)){
            u32 n=native_https_response_size();
            if(n<=FJ_FETCH_POOL-job.fetch_used&&n<=FMW_RESOURCE_TOTAL-p->resource_bytes){
                f->status=status;f->size=n;bounded(f->content_type,sizeof f->content_type,type);
                k_memcpy(job.fetch_pool+job.fetch_used,body,n);job.fetch_used+=n;
                p->resources_loaded++;p->resource_bytes+=n;
            }
        }
        if(!f->status){p->resources_failed++;module_detail("fetch transport",native_https_status());}
        else{char diag[64],num[16];k_strcpy(diag,"status=");k_itoa((i32)f->status,num,10);k_strcat(diag,num);k_strcat(diag," bytes=");k_itoa((i32)f->size,num,10);k_strcat(diag,num);module_detail("fetch response",diag);}
    }
#endif
    return true;
}
static bool replay_graph(fmw_page_t*p,const char*base,fmw_module_resource_fn load,void*ctx,u32 roots,u32 external_roots);
bool fmw_quickjs_graph(fmw_page_t*p,const char*base,const char*ref,const char*source,u32 size,const char*integrity,fmw_module_resource_fn load,void*ctx,bool module){
    bool external=ref&&ref[0];
    if(!base||!prepare(p,external?0:source,external?0:size,module))return module_fail("DOM or source capacity");
    char url[FH_URL];
    if(!fh_resolve(base,external?ref:base,url,sizeof url))return false;
    for(char*s=url;*s;s++)if(*s=='#'){*s=0;break;}
    bounded(job.root,sizeof job.root,url);
    bounded(job.document_url,sizeof job.document_url,base);
    /* Root name without query/fragment: test-only diagnostics, not credentials. */
    char safe_url[FJ_MODULE_URL];bounded(safe_url,sizeof safe_url,url);for(char*s=safe_url;*s;s++)if(*s=='?'||*s=='#'){*s=0;break;}module_detail("root",safe_url);
    if(external){job.external_root=1;if(!add_module_mode(p,url,integrity,load,ctx,!module&&doc_classic_anonymous))return false;}
    return replay_graph(p,base,load,ctx,external&&module?1u:0u,external?1u:0u);
}
/* Adjacent external module roots share one actual ECMAScript module graph.
 * Load and check each root integrity before evaluating any module. */
bool fmw_quickjs_graph_batch(fmw_page_t*p,const char*base,const char (*refs)[1024],const char (*integrities)[256],u32 count,fmw_module_resource_fn load,void*ctx){
    if(!base||!refs||!integrities||!count||count>FMW_SCRIPTS||!prepare(p,0,0,true))return module_fail("batch capacity");
    bounded(job.root,sizeof job.root,base);bounded(job.document_url,sizeof job.document_url,base);
    for(u32 i=0;i<count;i++){
        char url[FH_URL];if(!fh_resolve(base,refs[i],url,sizeof url))return module_fail("root URL");
        for(char*q=url;*q;q++){if(*q=='#'){*q=0;break;}if((u8)*q<32u||*q=='"'||*q=='\\')return module_fail("root URL quoting");}
        bool already=false;for(u32 j=0;j<job.module_count;j++)if(!k_strcmp(job.modules[j].url,url)){already=true;fj_module*m=&job.modules[j];if(!sri_matches(integrities[i],job.pool+m->offset,m->size))return module_fail("root integrity");break;}
        if(!already&&!add_module(p,url,integrities[i],load,ctx))return false;
        u32 n=(u32)k_strlen(url);if(job.size+n+12u>=FJ_SOURCE_MAX)return module_fail("root list capacity");
        k_memcpy(job.source+job.size,"import \"",8);job.size+=8;k_memcpy(job.source+job.size,url,n);job.size+=n;
        k_memcpy(job.source+job.size,"\";\n",3);job.size+=3;job.source[job.size]=0;
    }
    u32 roots=job.module_count;return replay_graph(p,base,load,ctx,count,roots);
}
static bool replay_graph(fmw_page_t*p,const char*base,fmw_module_resource_fn load,void*ctx,u32 roots,u32 external_roots){
    char url[FH_URL];
    for(u32 attempt=0;attempt<=FJ_MODULES+FJ_FETCH_MAX;attempt++){
        k_memset(&result,0,sizeof result);
        if(!falco_quickjs_isolated(&job,&result))return module_fail("sandbox or budget");
        if(result.status==FJ_FAILED){
            const char*stages[]={"unknown","runtime memory","DOM objects","DOM bootstrap","module compile/import","module evaluation","promise jobs","DOM extraction"};
            char diag[60],number[16];k_strcpy(diag,"modules=");k_itoa((i32)job.module_count,number,10);k_strcat(diag,number);k_strcat(diag," source_bytes=");k_itoa((i32)job.pool_used,number,10);k_strcat(diag,number);module_detail("graph",diag);module_detail("exception",result.detail);return module_fail(stages[result.failure<=7u?result.failure:0u]);
        }
        if(result.status==FJ_OK){
            if(!apply(p))return module_fail("DOM output validation");
            p->module_loaded+=roots;
            p->module_dependencies+=job.module_count-external_roots;
            return true;
        }
        if(result.status==FJ_NEED_FETCH){if(!add_fetch(p,base,result.missing))return module_fail("fetch origin or budget");continue;}
        if(result.status!=FJ_NEED_MODULE||!result.missing[0]||k_strncmp(result.missing,"https://",8)!=0)return module_fail("worker result or module URL");
        if(!fh_resolve(base,result.missing,url,sizeof url)||k_strcmp(url,result.missing))return module_fail("module URL canonicalization");
        if(!add_module(p,url,0,load,ctx))return false;
    }
    return module_fail("module replay ceiling");
}
#ifdef FALCON_QEMU_SANDBOX_SELFTEST
bool falco_quickjs_selftest(void){
    static fmw_page_t p;k_memset(&p,0,sizeof p);p.count=1;p.nodes[0].parent=-1;
    bounded(p.nodes[0].id,sizeof p.nodes[0].id,"status");
    bounded(p.nodes[0].tag,sizeof p.nodes[0].tag,"p");
    const char js[]="class C{constructor(n){this.n=n}} const sum=[1,2,3].map(x=>x*x).reduce((a,b)=>a+b,0); Promise.resolve(new C(sum).n+':'+(2n**64n)).then(x=>document.getElementById('status').textContent=x);";
    if(!fmw_quickjs_run(&p,js,sizeof js-1)||k_strcmp(p.nodes[0].text,"14:18446744073709551616"))return false;
    const char loop[]="while(true){}";
    return !fmw_quickjs_run(&p,loop,sizeof loop-1)&&!k_strcmp(p.nodes[0].text,"14:18446744073709551616");
}
#endif
#endif
