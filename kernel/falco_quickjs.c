#include "falco_miniweb.h"
#ifdef FALCON_QUICKJS_WORKER
#include "../workers/falco_js_abi.h"
static fj_input job;
static fj_output result;
extern bool falco_quickjs_isolated(const fj_input*,fj_output*);
static u64 epoch(void){
    rtc_time_t t;rtc_now(&t);u64 days=0;const u8 md[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(t.year<1970||t.year>2099||t.month<1||t.month>12||t.day<1||t.day>31||t.hour>23||t.min>59||t.sec>59)return 0;
    for(u32 y=1970;y<t.year;y++)days+=365+(y%4==0&&(y%100!=0||y%400==0));
    for(u32 m=1;m<t.month;m++)days+=md[m-1]+(m==2&&t.year%4==0&&(t.year%100!=0||t.year%400==0));
    return (days+t.day-1)*86400u+(u64)t.hour*3600u+(u64)t.min*60u+t.sec;
}
static void bounded(char*d,u32 n,const char*s){u32 i=0;while(i+1<n&&s[i]){d[i]=s[i];i++;}d[i]=0;}
static bool run(fmw_page_t*p,const char*source,u32 size,bool module){
    if(!p||!source||size>FJ_SOURCE_MAX||p->count>FJ_NODES)return false;
    k_memset(&job,0,sizeof job);k_memset(&result,0,sizeof result);
    job.size=size;job.module=module;job.epoch_seconds=epoch();job.uptime_ms=(u64)g_ticks*10u;job.page.count=p->count;
    k_memcpy(job.source,source,size);
    for(u32 i=0;i<p->count;i++){
        fj_node*n=&job.page.nodes[i];fmw_node_t*m=&p->nodes[i];
        bounded(n->id,sizeof n->id,m->id);bounded(n->klass,sizeof n->klass,m->klass);
        bounded(n->tag,sizeof n->tag,m->tag);bounded(n->text,sizeof n->text,m->text);n->hidden=m->hidden!=0;
    }
    if(!falco_quickjs_isolated(&job,&result)||result.page.count!=p->count)return false;
    for(u32 i=0;i<p->count;i++){
        if(k_strcmp(p->nodes[i].text,result.page.nodes[i].text)){bounded(p->nodes[i].text,sizeof p->nodes[i].text,result.page.nodes[i].text);p->js_mutations++;}
        if(p->nodes[i].hidden!=result.page.nodes[i].hidden){p->nodes[i].hidden=result.page.nodes[i].hidden;p->js_mutations++;}
    }
    return true;
}
bool fmw_quickjs_run(fmw_page_t*p,const char*s,u32 n){return run(p,s,n,false);}
bool fmw_quickjs_module(fmw_page_t*p,const char*s,u32 n){return run(p,s,n,true);}
#ifdef FALCON_QEMU_SANDBOX_SELFTEST
bool falco_quickjs_selftest(void){
    static fmw_page_t p;k_memset(&p,0,sizeof p);p.count=1;
    bounded(p.nodes[0].id,sizeof p.nodes[0].id,"status");
    bounded(p.nodes[0].tag,sizeof p.nodes[0].tag,"p");
    const char js[]="class C{constructor(n){this.n=n}} const sum=[1,2,3].map(x=>x*x).reduce((a,b)=>a+b,0); Promise.resolve(new C(sum).n+':'+(2n**64n)).then(x=>document.getElementById('status').textContent=x);";
    if(!fmw_quickjs_run(&p,js,sizeof js-1)||k_strcmp(p.nodes[0].text,"14:18446744073709551616"))return false;
    const char loop[]="while(true){}";
    return !fmw_quickjs_run(&p,loop,sizeof loop-1)&&!k_strcmp(p.nodes[0].text,"14:18446744073709551616");
}
#endif
#endif
