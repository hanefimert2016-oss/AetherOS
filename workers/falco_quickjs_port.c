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
 " const attrs=new WeakMap();const attrMap=s=>{const m=new Map();for(const a of String(s||'').matchAll(/([^\\s=\\/<>]+)(?:\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s>]+)))?/g))m.set(a[1].toLowerCase(),a[2]??a[3]??a[4]??'');return m};"
 " const parent=new WeakMap(),children=new WeakMap();const attach=(e,p)=>{parent.set(e,p);let a=children.get(p);if(!a)children.set(p,a=[]);a.push(e)};"
 " const mk=(tag,a='')=>{const m=attrMap(a),e={tagName:tag,id:m.get('id')||'',className:m.get('class')||'',textContent:'',hidden:m.has('hidden')};attrs.set(e,m);return e};const [ra,ha,ba]=globalThis.__falcoRoots;const root=mk('html',ra),head=mk('head',ha),body=mk('body',ba);const metas=globalThis.__falcoMeta.map(s=>mk('meta',s));attach(head,root);attach(body,root);for(const e of metas)attach(e,head);const all=[root,head,body,...metas,...nodes];"
 " for(let i=0;i<nodes.length;i++){const e=nodes[i],j=e.__parent;attrs.set(e,attrMap(e.__attrs));delete e.__attrs;delete e.__parent;attach(e,j>=0&&j<i?nodes[j]:body)}"
 " const events=new WeakMap();"
 " class EventTarget{addEventListener(type,fn,options){if(typeof fn!=='function'&&!(fn&&typeof fn.handleEvent==='function'))return;type=String(type);let map=events.get(this);if(!map)events.set(this,map=new Map());let list=map.get(type);if(!list)map.set(type,list=[]);if(!list.some(x=>x.fn===fn))list.push({fn,once:!!(options&&options.once)});}"
 " removeEventListener(type,fn){const list=events.get(this)?.get(String(type));if(list){const i=list.findIndex(x=>x.fn===fn);if(i>=0)list.splice(i,1)}}"
 " dispatchEvent(event){if(!(event instanceof Event))throw TypeError('Expected Event');event.target=this;event.currentTarget=this;const list=events.get(this)?.get(event.type);for(const item of (list||[]).slice()){if(item.once)this.removeEventListener(event.type,item.fn);if(typeof item.fn==='function')item.fn.call(this,event);else item.fn.handleEvent(event);if(event.__stop)break;}event.currentTarget=null;return !event.defaultPrevented;}}"
 " class Event{constructor(type,opts={}){this.type=String(type);this.bubbles=!!opts.bubbles;this.cancelable=!!opts.cancelable;this.defaultPrevented=false;this.target=null;this.currentTarget=null;this.__stop=false}preventDefault(){if(this.cancelable)this.defaultPrevented=true}stopImmediatePropagation(){this.__stop=true}stopPropagation(){this.__stop=true}}"
 " class CustomEvent extends Event{constructor(type,opts={}){super(type,opts);this.detail=opts.detail??null}}"
 " const proto=Object.create(EventTarget.prototype);"
 " const parts=e=>String(e.className).trim().split(/\\s+/).filter(Boolean);"
 " const own=(e,s)=>{let m=s.match(/^(\\*|[a-zA-Z][\\w-]*)?/),t=m[0];if(t&&t!=='*'&&e.tagName.toLowerCase()!==t.toLowerCase())return false;s=s.slice(t.length);"
 " while(s){m=s.match(/^([.#])([\\w-]+)/);if(m){if(m[1]==='#'?e.id!==m[2]:!parts(e).includes(m[2]))return false;s=s.slice(m[0].length);continue;}"
 " m=s.match(/^\\[([\\w:-]+)(?:=(?:\"([^\"]*)\"|'([^']*)'|([^\\]\\s]+)))?\\]/);"
 " if(m){const v=e.getAttribute(m[1]);if(v===null||(m[2]!==undefined||m[3]!==undefined||m[4]!==undefined)&&v!==(m[2]??m[3]??m[4]))return false;s=s.slice(m[0].length);continue;}return false;}return true;};"
 " const matches=(element,q)=>String(q).split(',').some(s=>{let e=element;s=s.trim();if(!s)return false;"
 " const a=s.replace(/\\s*>\\s*/g,' > ').split(/\\s+/);let j=a.length-1;if(!own(e,a[j--]))return false;"
 " while(j>=0){if(a[j]==='>'){if(--j<0)return false;e=parent.get(e);if(!e||!own(e,a[j--]))return false;}"
 " else{const k=a[j--];do{e=parent.get(e)}while(e&&!own(e,k));if(!e)return false;}}return true;});"
 " const within=(e,root)=>{for(let p=parent.get(e);p;p=parent.get(p))if(p===root)return true;return false;};"
 " Object.defineProperties(proto,{innerText:{get(){return this.textContent},set(v){this.textContent=String(v)}},"
 " nodeName:{get(){return this.tagName.toUpperCase()}},nodeType:{get(){return 1}},"
 " parentElement:{get(){return parent.get(this)??null}},parentNode:{get(){return parent.get(this)??null}},"
 " children:{get(){return (children.get(this)||[]).slice()}},childElementCount:{get(){return (children.get(this)||[]).length}},"
 " firstElementChild:{get(){return (children.get(this)||[])[0]??null}},lastElementChild:{get(){const a=children.get(this)||[];return a[a.length-1]??null}},"
 " classList:{get(){const a=parts(this);return Object.freeze({contains:x=>a.includes(String(x)),length:a.length,item:i=>a[i]??null})}}});"
 " proto.getAttribute=function(x){x=String(x).toLowerCase();const m=attrs.get(this);return x==='id'?(this.id||m?.get(x)||null):x==='class'?(this.className||m?.get(x)||null):x==='hidden'?(this.hidden?'':null):m?.get(x)??null};"
 " Object.defineProperties(proto,{dataset:{get(){const d=Object.create(null);for(const [k,v] of attrs.get(this)||[])if(k.startsWith('data-'))d[k.slice(5).replace(/-([a-z])/g,(_,x)=>x.toUpperCase())]=v;return d}},content:{get(){return this.getAttribute('content')||''}},name:{get(){return this.getAttribute('name')||''}},href:{get(){return this.getAttribute('href')||''}}});"
 " proto.hasAttribute=function(x){return this.getAttribute(x)!==null};"
 " proto.setAttribute=function(x,v){if(x==='hidden')this.hidden=true;else throw new Error('attribute mutation unsupported')};"
 " proto.removeAttribute=function(x){if(x==='hidden')this.hidden=false;else throw new Error('attribute mutation unsupported')};"
 " proto.matches=function(q){return matches(this,q)};proto.closest=function(q){for(let e=this;e;e=parent.get(e))if(matches(e,q))return e;return null};"
 " proto.contains=function(e){return this===e||within(e,this)};"
 " proto.querySelectorAll=function(q){return all.filter(e=>within(e,this)&&matches(e,q))};proto.querySelector=function(q){return this.querySelectorAll(q)[0]??null};"
 " const setProto=Object.setPrototypeOf;for(const e of all)setProto(e,proto);"
 " const doc={readyState:'complete',documentElement:root,body,head,createElement(tag){const e=mk(String(tag).toLowerCase());setProto(e,proto);return e},getElementsByName(name){return all.filter(e=>e.getAttribute('name')===String(name))},"
 " getElementById(id){return all.find(e=>e.id===String(id))??null},querySelector(q){return all.find(e=>matches(e,q))??null},"
 " querySelectorAll(q){return all.filter(e=>matches(e,q))},getElementsByTagName(q){q=String(q).toLowerCase();return all.filter(e=>q==='*'||e.tagName.toLowerCase()===q)},"
 " getElementsByClassName(q){q=String(q).trim();return q?all.filter(e=>q.split(/\\s+/).every(x=>e.classList.contains(x))):[]}};"
 " setProto(doc,EventTarget.prototype);"
 " const listen=doc.addEventListener;doc.addEventListener=function(type,fn,opts){listen.call(this,type,fn,opts);if(type==='DOMContentLoaded'&&typeof fn==='function')Promise.resolve().then(()=>{fn.call(doc,new Event(type));if(opts&&opts.once)doc.removeEventListener(type,fn)})};"
 " for(const [name,value] of Object.entries({EventTarget,Event,CustomEvent}))Object.defineProperty(globalThis,name,{value,writable:true,configurable:true});"
 " const viewport=globalThis.__falcoViewport;function queryMedia(q){return String(q).split(',').some(part=>{let s=part.trim().toLowerCase();if(s==='all'||s==='screen'||!s)return true;s=s.replace(/^(only\\s+)?(all|screen)\\s+and\\s+/,'');return s.split(/\\s+and\\s+/).every(t=>{const m=t.match(/^\\(\\s*([\\w-]+)\\s*:\\s*([^)]*?)\\s*\\)$/);if(!m)return false;const [_,key,v]=m;return key==='prefers-reduced-motion'?v==='reduce':key==='prefers-color-scheme'?v==='light':key==='prefers-contrast'?v==='no-preference':key==='forced-colors'?v==='none':key==='min-width'&&/^\\d+px$/.test(v)?viewport>=parseInt(v):key==='max-width'&&/^\\d+px$/.test(v)?viewport<=parseInt(v):false})})}"
 " class MediaQueryList extends EventTarget{constructor(q){super();this.media=String(q);this.matches=queryMedia(q);this.onchange=null}addListener(fn){this.addEventListener('change',fn)}removeListener(fn){this.removeEventListener('change',fn)}}Object.defineProperty(globalThis,'matchMedia',{value:q=>new MediaQueryList(q),configurable:true});Object.defineProperty(globalThis,'innerWidth',{value:viewport,configurable:true});"
 " const css={supports(prop,value){if(value===undefined){const m=String(prop).match(/^\\(\\s*([\\w-]+)\\s*:\\s*([\\w-]+)\\s*\\)$/);return m?this.supports(m[1],m[2]):false}return prop==='display'?['block','flex','grid','none'].includes(value):prop==='position'?['relative','absolute','fixed','static'].includes(value):false}};Object.defineProperty(globalThis,'CSS',{value:css,configurable:true});"
 " const windowEvents=new EventTarget();for(const name of ['addEventListener','removeEventListener','dispatchEvent'])Object.defineProperty(globalThis,name,{value:windowEvents[name].bind(windowEvents),writable:true,configurable:true});"
 " Object.defineProperty(globalThis,'document',{value:Object.freeze(doc),writable:false,configurable:false});"
 " Object.defineProperty(globalThis,'window',{value:globalThis,writable:false,configurable:false});"
 " Object.defineProperty(globalThis,'self',{value:globalThis,writable:false,configurable:false});"
 "})(globalThis.__falcoNodes); delete globalThis.__falcoNodes; delete globalThis.__falcoRoots; delete globalThis.__falcoMeta; delete globalThis.__falcoViewport;";
/* Return success only after all bounded results are extracted. No JS object
 * or native pointer is passed back to the future privileged DOM consumer. */
/* URL-only module namespace; the privileged consumer revalidates
 * every missing name before any network access. */
static int https_name(const char*s){
 if(strncmp(s,"https://",8))return 0;
 const char*p=s+8;unsigned host=0;
 for(;*p&&*p!='/';p++){
  char x=*p;if(!((x>='a'&&x<='z')||(x>='0'&&x<='9')||x=='.'||x=='-')||++host>200)return 0;
 }
 if(!host||*p!='/')return 0;
 for(;*p;p++)if((unsigned char)*p<33||(unsigned char)*p>126||*p=='\\'||*p=='#')return 0;
 return strlen(s)<FJ_MODULE_URL;
}
static int normalize_url(const char*base,const char*ref,char*out){
 char buf[FJ_MODULE_URL];size_t base_len=strlen(base),n=strlen(ref),prefix=0;
 if(!n||n>=sizeof buf||base_len>=sizeof buf)return 0;
 if(!strncmp(ref,"https://",8)){memcpy(buf,ref,n+1);}
 else if(!strncmp(ref,"//",2)){
  if(n+6>=sizeof buf)return 0;memcpy(buf,"https:",6);memcpy(buf+6,ref,n+1);
 }else{
  if(!https_name(base))return 0;
  const char*host_end=strchr(base+8,'/');
  if(ref[0]=='/')prefix=(size_t)(host_end-base);
  else if(ref[0]=='?'){const char*q=strchr(host_end,'?');prefix=q?(size_t)(q-base):base_len;}
  else if(!strncmp(ref,"./",2)||!strncmp(ref,"../",3)){
   const char*q=strchr(host_end,'?');if(!q)q=base+base_len;
   while(q>host_end&&q[-1]!='/')q--;prefix=(size_t)(q-base);
  }else return 0;
  if(prefix+n>=sizeof buf)return 0;memcpy(buf,base,prefix);memcpy(buf+prefix,ref,n+1);
 }
 if(!https_name(buf))return 0;
 const char*path=strchr(buf+8,'/');size_t origin=(size_t)(path-buf),at=origin;
 memcpy(out,buf,origin);out[at++]='/';
 const char*p=path+1;
 while(*p&&*p!='?'){
  const char*b=p;while(*p&&*p!='/'&&*p!='?')p++;size_t k=(size_t)(p-b);
  if(k==2&&b[0]=='.'&&b[1]=='.'){if(at>origin+1){if(out[at-1]=='/')at--;while(at>origin+1&&out[at-1]!='/')at--;}}
  else if(k&&!(k==1&&b[0]=='.')){if(out[at-1]!='/')out[at++]='/';if(at+k>=FJ_MODULE_URL)return 0;memcpy(out+at,b,k);at+=k;}
  if(*p=='/'){p++;if(!*p&&out[at-1]!='/')out[at++]='/';}else break;
 }
 if(*p=='?'){size_t q=strlen(p);if(at+q>=FJ_MODULE_URL)return 0;memcpy(out+at,p,q);at+=q;}
 out[at]=0;return 1;
}
typedef struct {const fj_input*in;fj_output*out;JSValue map;} graph_ctx;
static int map_resolve(JSContext*c,JSValueConst imports,const char*name,const char*doc,char*out){
 if(!JS_IsObject(imports))return 0;
 JSPropertyEnum*list=NULL;uint32_t count=0;
 if(JS_GetOwnPropertyNames(c,&list,&count,imports,JS_GPN_STRING_MASK|JS_GPN_ENUM_ONLY)<0)return -1;
 size_t best=0;JSAtom chosen=JS_ATOM_NULL;int prefix=0;
 for(uint32_t i=0;i<count;i++){
  const char*k=JS_AtomToCString(c,list[i].atom);if(!k)continue;size_t n=strlen(k);
  int exact=!strcmp(k,name),pre=n&&k[n-1]=='/'&&!strncmp(k,name,n);
  if((exact||pre)&&(chosen==JS_ATOM_NULL||n>best)){best=n;chosen=list[i].atom;prefix=!exact;}
  JS_FreeCString(c,k);
 }
 int r=0;
 if(chosen!=JS_ATOM_NULL){
  r=-1;JSValue v=JS_GetProperty(c,imports,chosen);
  if(JS_IsString(v)){
   const char*t=JS_ToCString(c,v);
   if(t){
    char mapped[FJ_MODULE_URL],combined[FJ_MODULE_URL];size_t n;
    if(normalize_url(doc,t,mapped)){
     n=strlen(mapped);
     if(!prefix){strcpy(out,mapped);r=1;}
     else if(n&&mapped[n-1]=='/'&&n+strlen(name+best)<sizeof combined){
      strcpy(combined,mapped);strcat(combined,name+best);
      if(normalize_url(doc,combined,out)&&!strncmp(out,mapped,n))r=1;
     }
    }
    JS_FreeCString(c,t);
   }
  }
  JS_FreeValue(c,v);
 }
 for(uint32_t i=0;i<count;i++)JS_FreeAtom(c,list[i].atom);
 js_free(c,list);return r;
}
static int map_lookup(JSContext*c,graph_ctx*g,const char*base,const char*name,char*out){
 if(!g||!g->in||!JS_IsObject(g->map))return 0;
 const char*doc=g->in->document_url[0]?g->in->document_url:g->in->root;
 JSValue scopes=JS_GetPropertyStr(c,g->map,"scopes");
 int r=0;
 if(JS_IsObject(scopes)){
  JSPropertyEnum*list=NULL;uint32_t count=0;
  if(JS_GetOwnPropertyNames(c,&list,&count,scopes,JS_GPN_STRING_MASK|JS_GPN_ENUM_ONLY)==0){
   size_t best=0;JSAtom chosen=JS_ATOM_NULL;
   for(uint32_t i=0;i<count;i++){
    const char*k=JS_AtomToCString(c,list[i].atom);char scope[FJ_MODULE_URL];
    if(k){if(normalize_url(doc,k,scope)){size_t n=strlen(scope);if(n>best&&(!strcmp(scope,base)||(scope[n-1]=='/'&&!strncmp(scope,base,n)))){best=n;chosen=list[i].atom;}}JS_FreeCString(c,k);}
   }
   if(chosen!=JS_ATOM_NULL){JSValue map=JS_GetProperty(c,scopes,chosen);r=map_resolve(c,map,name,doc,out);JS_FreeValue(c,map);}
   for(uint32_t i=0;i<count;i++)JS_FreeAtom(c,list[i].atom);js_free(c,list);
  }
 }
 JS_FreeValue(c,scopes);
 if(r)return r;
 JSValue imports=JS_GetPropertyStr(c,g->map,"imports");r=map_resolve(c,imports,name,doc,out);JS_FreeValue(c,imports);return r;
}
static char* normalize_module(JSContext*c,const char*base,const char*name,void*opaque){
 graph_ctx*g=opaque;char url[FJ_MODULE_URL];
 int mapped=map_lookup(c,g,base,name,url);
 if(mapped<0||(!mapped&&!normalize_url(base,name,url))){JS_ThrowReferenceError(c,"Unsupported module specifier: %.180s",name);return NULL;}
 return js_strdup(c,url);
}
static void set_meta(JSContext*c,JSModuleDef*m,const char*name){
 JSValue meta=JS_GetImportMeta(c,m);
 if(!JS_IsException(meta))JS_SetPropertyStr(c,meta,"url",JS_NewString(c,name));
 JS_FreeValue(c,meta);
}
static JSModuleDef* load_module(JSContext*c,const char*name,void*opaque){
 graph_ctx*g=opaque;
 if(!g||!g->in||!https_name(name)){JS_ThrowReferenceError(c,"Module unavailable");return NULL;}
 const fj_input*in=g->in;
 for(unsigned j=0;j<in->module_count;j++){
  const fj_module*m=&in->modules[j];
  if(strcmp(m->url,name))continue;
  if(m->offset>in->pool_used||m->size>in->pool_used-m->offset||!m->size)break;
  JSValue v=JS_Eval(c,in->pool+m->offset,m->size,name,JS_EVAL_TYPE_MODULE|JS_EVAL_FLAG_COMPILE_ONLY);
  if(JS_IsException(v))return NULL;
  JSModuleDef*def=JS_VALUE_GET_PTR(v);set_meta(c,def,name);JS_FreeValue(c,v);return def;
 }
 if(g->out&&!g->out->missing[0]){size_t n=strlen(name);if(n<sizeof g->out->missing)memcpy(g->out->missing,name,n+1);}
 JS_ThrowReferenceError(c,"Module not in verified input");return NULL;
}
/* Diagnostics remain bounded and are never used as native pointers. */
static void failure_detail(JSContext*c,fj_output*out,JSValueConst value){
 if(!out)return;size_t len=0;const char*s=JS_ToCStringLen(c,&len,value);
 if(!s)return;if(len>=sizeof out->detail)len=sizeof out->detail-1;
 for(size_t i=0;i<len;i++){unsigned char x=(unsigned char)s[i];out->detail[i]=(x>=32&&x<127)?(char)x:' ';}
 out->detail[len]=0;JS_FreeCString(c,s);
}
static int eval_graph(page*p,const char*source,size_t size,int module,const char*name,const fj_input*in,fj_output*out){
 if(!p||p->count>MAX_DOM||!source||size>(in?FJ_MODULE_POOL:MAX_SOURCE))return 0;
 if(out){out->failure=1;out->detail[0]=0;}
 JSRuntime*rt=JS_NewRuntime();if(!rt)return 0;
 JS_SetMemoryLimit(rt,12u*1024u*1024u);JS_SetMaxStackSize(rt,384u*1024u);
 quota q={1000};JS_SetInterruptHandler(rt,interrupted,&q);
 JSContext*c=JS_NewContext(rt);if(!c){JS_FreeRuntime(rt);return 0;}
 graph_ctx graph={in,out,JS_UNDEFINED};
 int ok=0;JSValue global=JS_UNDEFINED,nodes=JS_UNDEFINED,result=JS_UNDEFINED,compiled=JS_UNDEFINED;
 static page staged;
 if(out)out->failure=4;
 if(in&&in->import_map_size){if(in->import_map_size>=FJ_IMPORT_MAP)goto done;graph.map=JS_ParseJSON(c,in->import_map,in->import_map_size,"importmap.json");if(JS_IsException(graph.map))goto done;}
 if(module||in)JS_SetModuleLoaderFunc(rt,normalize_module,load_module,&graph);
 /* Static import discovery precedes the costly DOM snapshot. */
 if(module){compiled=JS_Eval(c,source,size,name,JS_EVAL_TYPE_MODULE|JS_EVAL_FLAG_COMPILE_ONLY);if(JS_IsException(compiled))goto done;set_meta(c,JS_VALUE_GET_PTR(compiled),name);}
 if(out)out->failure=2;
 global=JS_GetGlobalObject(c);nodes=JS_NewArray(c);staged=*p;
 if(JS_IsException(nodes))goto done;
 for(unsigned i=0;i<p->count;i++){
    JSValue e=JS_NewObject(c);
    if(JS_IsException(e)||prop(c,e,"id",p->nodes[i].id)<0||prop(c,e,"className",p->nodes[i].klass)<0||
       prop(c,e,"tagName",p->nodes[i].tag)<0||prop(c,e,"textContent",p->nodes[i].text)<0||prop(c,e,"__attrs",in?in->attrs[i]:"")<0||JS_SetPropertyStr(c,e,"hidden",JS_NewBool(c,p->nodes[i].hidden))<0||JS_SetPropertyStr(c,e,"__parent",JS_NewInt32(c,p->nodes[i].parent))<0){JS_FreeValue(c,e);goto done;}
    if(JS_SetPropertyUint32(c,nodes,i,e)<0)goto done;
 }
 if(JS_SetPropertyStr(c,global,"__falcoNodes",JS_DupValue(c,nodes))<0)goto done;
 JSValue meta=JS_NewArray(c),roots=JS_NewArray(c);
 if(JS_IsException(meta)||JS_IsException(roots)){JS_FreeValue(c,meta);JS_FreeValue(c,roots);goto done;}
 for(unsigned i=0;i<3;i++)JS_SetPropertyUint32(c,roots,i,JS_NewString(c,in?in->root_attrs[i]:""));
 if(in&&in->meta_count<=FJ_HEAD_META)for(unsigned i=0;i<in->meta_count;i++)JS_SetPropertyUint32(c,meta,i,JS_NewString(c,in->meta_attrs[i]));
 if(JS_SetPropertyStr(c,global,"__falcoRoots",roots)<0){JS_FreeValue(c,meta);goto done;}
 if(JS_SetPropertyStr(c,global,"__falcoMeta",meta)<0||JS_SetPropertyStr(c,global,"__falcoViewport",JS_NewInt32(c,in&&in->viewport?in->viewport:1024))<0)goto done;
 if(out)out->failure=3;
 result=JS_Eval(c,bootstrap,sizeof bootstrap-1,"falco-dom.js",JS_EVAL_TYPE_GLOBAL);
 if(JS_IsException(result))goto done;
 JS_FreeValue(c,result);
 if(out)out->failure=4;
 if(module){
  if(out)out->failure=5;
  result=JS_EvalFunction(c,compiled);compiled=JS_UNDEFINED;
 }else result=JS_Eval(c,source,size,name,JS_EVAL_TYPE_GLOBAL);
 if(JS_IsException(result))goto done;
 if(out)out->failure=6;
 JSContext*job_ctx=NULL;int job=0;
 /* Drain real microtasks until the queue is empty; preserve a separate
  * finite safety ceiling and the engine interrupt/isolated CPU guards. */
 for(unsigned i=0;i<8192u;i++){job=JS_ExecutePendingJob(rt,&job_ctx);if(job<=0)break;}
 if(job<0){JSValue exc=JS_GetException(job_ctx?job_ctx:c);failure_detail(job_ctx?job_ctx:c,out,exc);JS_FreeValue(job_ctx?job_ctx:c,exc);goto done;}
 if(job>0){if(out)strcpy(out->detail,"Microtask safety ceiling reached");goto done;}
 if(module&&JS_IsPromise(result)){
  JSPromiseStateEnum state=JS_PromiseState(c,result);
  if(state==JS_PROMISE_REJECTED){JSValue reason=JS_PromiseResult(c,result);failure_detail(c,out,reason);JS_FreeValue(c,reason);goto done;}
  if(state!=JS_PROMISE_FULFILLED){if(out)strcpy(out->detail,"Module pending: asynchronous host event unavailable");goto done;}
 }
 if(out)out->failure=7;
 for(unsigned i=0;i<p->count;i++){
    JSValue e=JS_GetPropertyUint32(c,nodes,i),v=JS_GetPropertyStr(c,e,"textContent");
    size_t n=0;const char*str=JS_ToCStringLen(c,&n,v);
    if(!str||n>=sizeof staged.nodes[i].text||memchr(str,0,n)){if(str)JS_FreeCString(c,str);JS_FreeValue(c,v);JS_FreeValue(c,e);goto done;}
    memcpy(staged.nodes[i].text,str,n);staged.nodes[i].text[n]=0;
    JSValue hidden=JS_GetPropertyStr(c,e,"hidden");if(JS_IsException(hidden)){JS_FreeCString(c,str);JS_FreeValue(c,v);JS_FreeValue(c,e);JS_FreeValue(c,hidden);goto done;}
    int h=JS_ToBool(c,hidden);JS_FreeValue(c,hidden);if(h<0){JS_FreeCString(c,str);JS_FreeValue(c,v);JS_FreeValue(c,e);goto done;}staged.nodes[i].hidden=(unsigned char)h;
    JS_FreeCString(c,str);JS_FreeValue(c,v);JS_FreeValue(c,e);
 }
 if(out&&out->missing[0])goto done;
 *p=staged;ok=1;if(out)out->failure=0;
done:
 if(!ok){JSValue exc=JS_GetException(c);if(out&&!out->detail[0]&&!JS_IsNull(exc)&&!JS_IsUndefined(exc))failure_detail(c,out,exc);JS_FreeValue(c,exc);}
 JS_FreeValue(c,compiled);JS_FreeValue(c,graph.map);JS_FreeValue(c,result);JS_FreeValue(c,nodes);JS_FreeValue(c,global);JS_FreeContext(c);JS_FreeRuntime(rt);
 return ok;
}
#ifndef FALCO_JS_NATIVE
static int eval_page(page*p,const char*s,size_t n,int module){return eval_graph(p,s,n,module,"https://falco.invalid/page.js",NULL,NULL);}
#endif
#ifdef FALCO_JS_NATIVE
__attribute__((section(".text.entry"),used,noreturn)) void falco_js_entry(void){
    const fj_input*in=(const fj_input*)(uintptr_t)(FI_BASE+FJ_INPUT);
    fj_output*out=(fj_output*)(uintptr_t)(FI_BASE+FJ_OUTPUT);
    out->status=0;out->failure=0;out->missing[0]=0;out->detail[0]=0;
    if(in->size<=FJ_SOURCE_MAX&&in->page.count<=FJ_NODES&&in->module_count<=FJ_MODULES&&in->pool_used<=FJ_MODULE_POOL&&in->external_root<=1u&&in->module<=1u){
        out->page=in->page;const char*s=in->source;size_t n=in->size;
        if(in->external_root&&in->module_count&&in->modules[0].offset==0&&in->modules[0].size<=in->pool_used){s=in->pool;n=in->modules[0].size;}
        else if(in->external_root)n=0;
        if(n&&eval_graph(&out->page,s,n,in->module,in->root[0]?in->root:"https://falco.invalid/page.js",in,out))out->status=FJ_OK;
        else if(out->missing[0])out->status=FJ_NEED_MODULE;
        else if(out->failure>=1&&out->failure<=7)out->status=FJ_FAILED;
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
 const char chain[]="let n=0;let p=Promise.resolve();for(let i=0;i<512;i++)p=p.then(()=>++n);await p;document.getElementById('status').textContent=String(n);";
 if(!eval_page(&p,chain,sizeof chain-1,1)||strcmp(p.nodes[0].text,"512"))return 1;
 const char event[]="const e=document.getElementById('status');let n=0;function fn(ev){n+=ev.detail;ev.preventDefault()}e.addEventListener('probe',fn,{once:true});if(e.dispatchEvent(new CustomEvent('probe',{detail:7,cancelable:true}))||!e.dispatchEvent(new CustomEvent('probe',{detail:7,cancelable:true})))throw Error('dispatch');e.textContent=String(n);";
 if(!eval_page(&p,event,sizeof event-1,0)||strcmp(p.nodes[0].text,"7"))return 1;
 puts("PASS 512-microtask chain and real DOM event delivery/once/cancellation");
 static fj_input in;static fj_output out;strcpy(in.root,"https://cdn.example/app/main.js");
 const char root[]="import {answer} from './sub/../dep.js'; document.getElementById('status').textContent=String(answer);";
 const char dep[]="export const answer=42;";
 const char reject_detail[]="await Promise.reject(new Error('Falco diagnostic regression'));";
 if(eval_graph(&p,reject_detail,sizeof reject_detail-1,1,in.root,&in,&out)||!strstr(out.detail,"Falco diagnostic regression"))return 1;
 if(eval_graph(&p,root,sizeof root-1,1,in.root,&in,&out)||strcmp(out.missing,"https://cdn.example/app/dep.js"))return 1;
 out.missing[0]=0;strcpy(in.modules[0].url,"https://cdn.example/app/dep.js");in.modules[0].size=sizeof dep-1;in.pool_used=sizeof dep-1;in.module_count=1;memcpy(in.pool,dep,sizeof dep);
 if(!eval_graph(&p,root,sizeof root-1,1,in.root,&in,&out)||strcmp(p.nodes[0].text,"42")||out.missing[0])return 1;
 puts("PASS bounded external module graph, relative URL normalization and missing-module IPC");
 strcpy(in.document_url,"https://example.com/page");in.viewport=960;
 strcpy(in.import_map,"{\"imports\":{\"@falco/\":\"https://cdn.example/app/\",\"probe\":\"https://cdn.example/app/dep.js\"}}");in.import_map_size=strlen(in.import_map);
 strcpy(in.root_attrs[0],"data-theme='light'");strcpy(in.meta_attrs[0],"name='falco-test' content='actual metadata'");in.meta_count=1;
 const char bare[]="import {answer} from 'probe';import {answer as other} from '@falco/dep.js';if(answer!==other||document.documentElement.dataset.theme!=='light'||document.querySelector('meta[name=falco-test]').content!=='actual metadata'||!matchMedia('(min-width: 800px)').matches||matchMedia('(prefers-contrast: more)').matches||!CSS.supports('display','grid'))throw Error('web API');document.getElementById('status').textContent=String(answer);";
 if(!eval_graph(&p,bare,sizeof bare-1,1,in.root,&in,&out)||strcmp(p.nodes[0].text,"42")){fprintf(stderr,"import map/DOM failed: %u %s\n",out.failure,out.detail);return 1;}
 puts("PASS HTML import-map exact and prefix resolution, real document metadata, viewport media queries and CSS feature checks");
 static page heavy;heavy.count=MAX_DOM;
 for(unsigned i=0;i<heavy.count;i++){strcpy(heavy.nodes[i].tag,"div");strcpy(heavy.nodes[i].klass,"content item");snprintf(heavy.nodes[i].id,sizeof heavy.nodes[i].id,"node-%u",i);strcpy(heavy.nodes[i].text,"old");heavy.nodes[i].parent=i?0:-1;}
 const char modern[]="const nodes=document.getElementsByClassName('content item'); if(nodes.length!==2048)throw Error('count'); const e=document.getElementById('node-2047'); if(!e.classList.contains('item')||e.nodeType!==1||e.nodeName!=='DIV')throw Error('DOM'); if(e.parentElement!==document.getElementById('node-0')||!e.matches('div.content.item')||e.closest('#node-0')!==e.parentElement||e.parentElement.querySelector('div#node-2047')!==e)throw Error('tree'); e.setAttribute('hidden','');e.removeAttribute('hidden');e.innerText='heavy page ready';";
 if(!eval_graph(&heavy,modern,sizeof modern-1,1,in.root,&in,&out)||strcmp(heavy.nodes[MAX_DOM-1].text,"heavy page ready")){fprintf(stderr,"heavy DOM graph failed at stage %u\n",out.failure);return 1;}
 puts("PASS 2048-node DOM module, shared prototype, class and tag queries");
 return 0;
}

#endif
