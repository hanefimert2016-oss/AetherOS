/* Real QuickJS-ng engine and bounded DOM snapshot adapter.
 * This host-side reference target has no quickjs-libc/OS bindings. It is
 * NOT enabled in the physical FalconOS browser until the CPL3 port passes. */
#include "quickjs.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "falco_js_abi.h"
#define MAX_SOURCE FJ_SOURCE_MAX
#define MAX_DOM FJ_NODES
typedef fj_page page;
typedef struct {unsigned remaining;} quota;
static int interrupted(JSContext*rt,void*opaque){(void)rt;quota*q=opaque;return q->remaining?!--q->remaining:1;}
static int prop(JSContext*c,JSValue o,const char*k,const char*v){return JS_SetPropertyStr(c,o,k,JS_NewString(c,v));}
static const char bootstrap[]=
 "(function(nodes){"
 " for(const e of nodes){ Object.defineProperty(e,'innerText',{get(){return this.textContent},set(v){this.textContent=String(v)}}); e.classList=Object.freeze({contains:x=>e.className.split(/\\s+/).includes(String(x))}); e.getAttribute=x=>x==='id'?e.id:x==='class'?e.className:x==='hidden'?(e.hidden?'':null):null; e.hasAttribute=x=>e.getAttribute(x)!==null; }"
 " const matches=(e,q)=>q.startsWith('#')?e.id===q.slice(1):q.startsWith('.')?e.className.split(/\\s+/).includes(q.slice(1)):e.tagName.toLowerCase()===q.toLowerCase();"
 " const doc={readyState:'complete',addEventListener(type,fn){if(type==='DOMContentLoaded'&&typeof fn==='function')Promise.resolve().then(()=>fn({type}))},getElementById(id){return nodes.find(e=>e.id===String(id))??null},"
 " querySelector(q){return nodes.find(e=>matches(e,String(q)))??null},"
 " querySelectorAll(q){return nodes.filter(e=>matches(e,String(q)))}};"
 " Object.defineProperty(globalThis,'document',{value:Object.freeze(doc),writable:false,configurable:false}); Object.defineProperty(globalThis,'window',{value:globalThis,writable:false,configurable:false});"
 "})(globalThis.__falcoNodes); delete globalThis.__falcoNodes;";
/* Return success only after all bounded results are extracted. No JS object
 * or native pointer is passed back to the future privileged DOM consumer. */
static int eval_page(page*p,const char*source,size_t size,int module){
 if(!p||p->count>MAX_DOM||!source||size>MAX_SOURCE)return 0;
 JSRuntime*rt=JS_NewRuntime();if(!rt)return 0;
 JS_SetMemoryLimit(rt,5u*1024u*1024u);JS_SetMaxStackSize(rt,128u*1024u);
 quota q={1000};JS_SetInterruptHandler(rt,interrupted,&q);
 JSContext*c=JS_NewContext(rt);if(!c){JS_FreeRuntime(rt);return 0;}
 int ok=0;JSValue global=JS_GetGlobalObject(c),nodes=JS_NewArray(c),result=JS_UNDEFINED;
 static page staged;staged=*p;
 if(JS_IsException(nodes))goto done;
 for(unsigned i=0;i<p->count;i++){
    JSValue e=JS_NewObject(c);
    if(JS_IsException(e)||prop(c,e,"id",p->nodes[i].id)<0||prop(c,e,"className",p->nodes[i].klass)<0||
       prop(c,e,"tagName",p->nodes[i].tag)<0||prop(c,e,"textContent",p->nodes[i].text)<0||JS_SetPropertyStr(c,e,"hidden",JS_NewBool(c,p->nodes[i].hidden))<0){JS_FreeValue(c,e);goto done;}
    if(JS_SetPropertyUint32(c,nodes,i,e)<0)goto done;
 }
 if(JS_SetPropertyStr(c,global,"__falcoNodes",JS_DupValue(c,nodes))<0)goto done;
 result=JS_Eval(c,bootstrap,sizeof bootstrap-1,"falco-dom.js",JS_EVAL_TYPE_GLOBAL);
 if(JS_IsException(result))goto done;
 JS_FreeValue(c,result);
 result=JS_Eval(c,source,size,"page.js",module?JS_EVAL_TYPE_MODULE:JS_EVAL_TYPE_GLOBAL);
 if(JS_IsException(result))goto done;
 JSContext*job_ctx=NULL;int job=0;
 for(unsigned i=0;i<128;i++){job=JS_ExecutePendingJob(rt,&job_ctx);if(job<=0)break;}
 if(job!=0)goto done;
 if(module&&JS_IsPromise(result)&&JS_PromiseState(c,result)!=JS_PROMISE_FULFILLED)goto done;
 for(unsigned i=0;i<p->count;i++){
    JSValue e=JS_GetPropertyUint32(c,nodes,i),v=JS_GetPropertyStr(c,e,"textContent");
    size_t n=0;const char*str=JS_ToCStringLen(c,&n,v);
    if(!str||n>=sizeof staged.nodes[i].text||memchr(str,0,n)){if(str)JS_FreeCString(c,str);JS_FreeValue(c,v);JS_FreeValue(c,e);goto done;}
    memcpy(staged.nodes[i].text,str,n);staged.nodes[i].text[n]=0;
    JSValue hidden=JS_GetPropertyStr(c,e,"hidden");if(JS_IsException(hidden)){JS_FreeCString(c,str);JS_FreeValue(c,v);JS_FreeValue(c,e);JS_FreeValue(c,hidden);goto done;}
    int h=JS_ToBool(c,hidden);JS_FreeValue(c,hidden);if(h<0){JS_FreeCString(c,str);JS_FreeValue(c,v);JS_FreeValue(c,e);goto done;}staged.nodes[i].hidden=(unsigned char)h;
    JS_FreeCString(c,str);JS_FreeValue(c,v);JS_FreeValue(c,e);
 }
 *p=staged;ok=1;
done:
 if(!ok){JSValue exc=JS_GetException(c);JS_FreeValue(c,exc);}
 JS_FreeValue(c,result);JS_FreeValue(c,nodes);JS_FreeValue(c,global);JS_FreeContext(c);JS_FreeRuntime(rt);
 return ok;
}
#ifdef FALCO_JS_NATIVE
__attribute__((section(".text.entry"),used,noreturn)) void falco_js_entry(void){
    const fj_input*in=(const fj_input*)(uintptr_t)(FI_BASE+FI_INPUT);
    fj_output*out=(fj_output*)(uintptr_t)(FI_BASE+FI_OUTPUT);
    out->status=0;
    if(in->size<=FJ_SOURCE_MAX&&in->page.count<=FJ_NODES){
        out->page=in->page;
        if(in->module<=1&&eval_page(&out->page,in->source,in->size,in->module))out->status=FJ_OK;
    }
    __asm__ volatile("mov $2,%%eax; int $0x80; ud2":::"rax","memory");
    __builtin_unreachable();
}
#else
int main(void){
 static page p;p.count=2;
 strcpy(p.nodes[0].id,"status");strcpy(p.nodes[0].klass,"result");strcpy(p.nodes[0].tag,"p");strcpy(p.nodes[0].text,"initial");
 strcpy(p.nodes[1].id,"async");strcpy(p.nodes[1].tag,"p");
 const char js[]=
 "if(typeof require!=='undefined'||typeof fetch!=='undefined'||typeof std!=='undefined'||typeof os!=='undefined')throw Error('host capability');"
 "class Counter { constructor(n){this.n=n} value(){return this.n} }"
 "const a=[1,2,3].map(x=>x*x); const m=new Map([['sum',a.reduce((a,b)=>a+b,0)]]);"
 "const big=2n**64n; const typed=new Uint8Array([4,5]);"
 "const msg=new Counter(m.get('sum')).value()+':'+big+':'+/falco/i.test('FALCO')+':'+typed[1];"
 "document.querySelector('.result').innerText=msg;"
 "Promise.resolve('microtask').then(v=>document.getElementById('async').textContent=v);";
 if(!eval_page(&p,js,sizeof js-1,0)||strcmp(p.nodes[0].text,"14:18446744073709551616:true:5")||strcmp(p.nodes[1].text,"microtask"))return 1;
 puts("PASS real QuickJS-ng ECMAScript: classes, closures, arrays, Map, BigInt, regex, typed arrays, promises and DOM snapshot");
 const char loop[]="while(true){}";
 if(eval_page(&p,loop,sizeof loop-1,0))return 1;
 const char bad[]="document.getElementById('status').textContent='changed';throw new Error('fail');";
 if(eval_page(&p,bad,sizeof bad-1,0)||strcmp(p.nodes[0].text,"14:18446744073709551616:true:5"))return 1;
 puts("PASS QuickJS interrupt quota, atomic snapshot rejection, no host OS module");
 const char module[]="const a=await Promise.resolve([1,2,3].map(x=>x*x)); document.getElementById('status').textContent=String(a.reduce((x,y)=>x+y,0)); document.getElementById('async').hidden=true;";
 if(!eval_page(&p,module,sizeof module-1,1)||strcmp(p.nodes[0].text,"14")||!p.nodes[1].hidden)return 1;
 const char rejected[]="await Promise.reject(Error('fail'));";if(eval_page(&p,rejected,sizeof rejected-1,1))return 1;
 const char imported[]="import x from 'https://example.com/x.js';";if(eval_page(&p,imported,sizeof imported-1,1))return 1;
 puts("PASS inline ECMAScript module, top-level await, hidden DOM and rejected imports");
 return 0;
}

#endif
