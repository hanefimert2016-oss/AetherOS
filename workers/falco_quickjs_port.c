/* Real QuickJS-ng engine and bounded DOM snapshot adapter.
 * This host-side reference target has no quickjs-libc/OS bindings. It is
 * NOT enabled in the physical FalconOS browser until the CPL3 port passes. */
#include "quickjs.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "falco_js_abi.h"
#define MAX_SOURCE FJ_SOURCE_MAX
#define MAX_DOM FJ_NODES
typedef fj_page page;
typedef struct {unsigned remaining;} quota;
static int interrupted(JSContext*rt,void*opaque){(void)rt;quota*q=opaque;return q->remaining?!--q->remaining:1;}
static int prop(JSContext*c,JSValue o,const char*k,const char*v){return JS_SetPropertyStr(c,o,k,JS_NewString(c,v));}
/* Only the initial isolated script lifetime is supported. Use a real
 * monotonic clock for bounded timer delivery; never simulate elapsed time. */
static uint64_t monotonic_ms(void){
 struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return 0;
 return (uint64_t)t.tv_sec*1000u+(uint64_t)t.tv_nsec/1000000u;
}
static void timer_wait(unsigned ms){
#ifdef FALCO_JS_NATIVE
 uint64_t end=monotonic_ms()+ms;
 while(monotonic_ms()<end)__asm__ volatile("pause");
#else
 struct timespec t={(time_t)(ms/1000u),(long)(ms%1000u)*1000000L};
 nanosleep(&t,0);
#endif
}
static const char bootstrap[]=
 "(function(nodes){"
 " const attrs=new WeakMap();const attrMap=s=>{const m=new Map();for(const a of String(s||'').matchAll(/([^\\s=\\/<>]+)(?:\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s>]+)))?/g))m.set(a[1].toLowerCase(),a[2]??a[3]??a[4]??'');return m};"
 " const parent=new WeakMap(),children=new WeakMap();const attach=(e,p)=>{parent.set(e,p);let a=children.get(p);if(!a)children.set(p,a=[]);a.push(e)};"
 " const mk=(tag,a='')=>{const m=attrMap(a),e={tagName:tag,id:m.get('id')||'',className:m.get('class')||'',textContent:'',hidden:m.has('hidden')};attrs.set(e,m);return e};const [ra,ha,ba]=globalThis.__falcoRoots;const root=mk('html',ra),head=mk('head',ha),body=mk('body',ba);const metas=globalThis.__falcoMeta.map(s=>mk('meta',s));attach(head,root);attach(body,root);for(const e of metas)attach(e,head);const dataScripts=globalThis.__falcoDataScripts.map(([a,t])=>{const e=mk('script',a);e.textContent=t;attach(e,head);return e});const all=[root,head,body,...metas,...dataScripts,...nodes];"
 " for(let i=0;i<nodes.length;i++){const e=nodes[i],j=e.__parent;attrs.set(e,attrMap(e.__attrs));delete e.__attrs;delete e.__parent;attach(e,j>=0&&j<i?nodes[j]:body)}"
 " const events=new WeakMap();const abortState=new WeakMap();const secret=Object.freeze({});const captureOf=o=>typeof o==='boolean'?o:!!o?.capture;function removeEntry(target,type,entry){const list=events.get(target)?.get(type);if(!list)return;const i=list.indexOf(entry);if(i>=0)list.splice(i,1);if(entry.signal&&entry.hook)abortState.get(entry.signal)?.hooks.delete(entry.hook)}"
 " class EventTarget{addEventListener(type,fn,options){if(typeof fn!=='function'&&!(fn&&typeof fn.handleEvent==='function'))return;type=String(type);const capture=captureOf(options),signal=options&&typeof options==='object'?options.signal:null;if(signal!=null&&!(signal instanceof AbortSignal))throw TypeError('Invalid abort signal');if(signal?.aborted)return;let map=events.get(this);if(!map)events.set(this,map=new Map());let list=map.get(type);if(!list)map.set(type,list=[]);if(list.some(x=>x.fn===fn&&x.capture===capture))return;const entry={fn,capture,once:!!(options&&options.once),signal,hook:null};if(signal){entry.hook=()=>removeEntry(this,type,entry);abortState.get(signal).hooks.add(entry.hook)}list.push(entry)}removeEventListener(type,fn,opts){type=String(type);const entry=events.get(this)?.get(type)?.find(x=>x.fn===fn&&x.capture===captureOf(opts));if(entry)removeEntry(this,type,entry)}dispatchEvent(event){if(!(event instanceof Event)||event.__dispatch)throw TypeError('Invalid event');event.__dispatch=true;event.__stop=false;event.target=this;event.currentTarget=this;try{const list=events.get(this)?.get(event.type)||[];for(const entry of list.slice()){if(!list.includes(entry))continue;if(entry.once)removeEntry(this,event.type,entry);if(typeof entry.fn==='function')entry.fn.call(this,event);else entry.fn.handleEvent(event);if(event.__stop)break}if(!event.__stop&&typeof this['on'+event.type]==='function')this['on'+event.type].call(this,event);return !event.defaultPrevented}finally{event.currentTarget=null;event.__dispatch=false}}}"
 " class Event{constructor(type,opts={}){this.type=String(type);this.bubbles=!!opts.bubbles;this.cancelable=!!opts.cancelable;this.defaultPrevented=false;this.target=null;this.currentTarget=null;this.__stop=false;this.__dispatch=false}preventDefault(){if(this.cancelable)this.defaultPrevented=true}stopImmediatePropagation(){this.__stop=true}stopPropagation(){this.__propagationStopped=true}}class CustomEvent extends Event{constructor(type,opts={}){super(type,opts);this.detail=opts.detail??null}}"
 " const legacyCodes={IndexSizeError:1,HierarchyRequestError:3,WrongDocumentError:4,InvalidCharacterError:5,NoModificationAllowedError:7,NotFoundError:8,NotSupportedError:9,InvalidStateError:11,SyntaxError:12,InvalidModificationError:13,NamespaceError:14,InvalidAccessError:15,TypeMismatchError:17,SecurityError:18,NetworkError:19,AbortError:20,URLMismatchError:21,QuotaExceededError:22,TimeoutError:23,InvalidNodeTypeError:24,DataCloneError:25};class DOMException extends Error{constructor(message='',name='Error'){super(String(message));Object.defineProperty(this,'name',{value:String(name),configurable:true});}get code(){return legacyCodes[this.name]||0}}function abort(signal,reason){const state=abortState.get(signal);if(!state||state.aborted)return;state.aborted=true;state.reason=reason===undefined?new DOMException('The operation was aborted','AbortError'):reason;const hooks=[...state.hooks];state.hooks.clear();for(const fn of hooks)fn();signal.dispatchEvent(new Event('abort'))}"
 " class AbortSignal extends EventTarget{constructor(key){super();if(key!==secret)throw TypeError('Illegal constructor');abortState.set(this,{aborted:false,reason:undefined,hooks:new Set()});this.onabort=null}get aborted(){return abortState.get(this).aborted}get reason(){return abortState.get(this).reason}throwIfAborted(){if(this.aborted)throw this.reason}static abort(reason){const signal=new AbortSignal(secret);abort(signal,reason);return signal}static timeout(ms){ms=Number(ms);if(!Number.isFinite(ms)||ms<0||ms>2147483647)throw RangeError('Invalid timeout');const signal=new AbortSignal(secret);setTimeout(()=>abort(signal,new DOMException('The operation timed out','TimeoutError')),Math.trunc(ms));return signal}static any(signals){const list=[...signals];for(const s of list)if(!(s instanceof AbortSignal))throw TypeError('Invalid abort signal');const result=new AbortSignal(secret);for(const s of list){if(s.aborted){abort(result,s.reason);return result}}const links=[];for(const s of new Set(list)){const fn=()=>abort(result,s.reason);abortState.get(s).hooks.add(fn);links.push([s,fn])}abortState.get(result).hooks.add(()=>{for(const [s,fn] of links)abortState.get(s).hooks.delete(fn)});return result}}class AbortController{#signal=new AbortSignal(secret);get signal(){return this.#signal}abort(reason){abort(this.#signal,reason)}}"
 " class Node extends EventTarget{} class Element extends Node{} class HTMLElement extends Element{} class Document extends Node{} class DocumentFragment extends Node{} const proto=HTMLElement.prototype;"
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
 " classList:{get(){return new DOMTokenList(this)}},childNodes:{get(){return (children.get(this)||[]).slice()}},firstChild:{get(){return this.firstElementChild}},lastChild:{get(){return this.lastElementChild}},previousElementSibling:{get(){const a=children.get(parent.get(this))||[],i=a.indexOf(this);return i>0?a[i-1]:null}},nextElementSibling:{get(){const a=children.get(parent.get(this))||[],i=a.indexOf(this);return i>=0?a[i+1]??null:null}},previousSibling:{get(){return this.previousElementSibling}},nextSibling:{get(){return this.nextElementSibling}},isConnected:{get(){return this===root||within(this,root)}},ownerDocument:{get(){return doc}}});"
 " const token=x=>{x=String(x);if(!x||/\\s/.test(x))throw new TypeError('Invalid class token');return x};class DOMTokenList{constructor(e){this.e=e}get length(){return parts(this.e).length}get value(){return this.e.className}set value(v){this.e.className=String(v)}item(i){return parts(this.e)[i]??null}contains(x){return parts(this.e).includes(token(x))}add(...xs){xs=xs.map(token);this.e.className=[...new Set([...parts(this.e),...xs])].join(' ')}remove(...xs){xs=xs.map(token);this.e.className=parts(this.e).filter(x=>!xs.includes(x)).join(' ')}toggle(x,force){x=token(x);const yes=force===undefined?!this.contains(x):!!force;if(yes)this.add(x);else this.remove(x);return yes}replace(a,b){a=token(a);b=token(b);const xs=parts(this.e);if(!xs.includes(a))return false;this.e.className=[...new Set(xs.map(x=>x===a?b:x))].join(' ');return true}[Symbol.iterator](){return parts(this.e)[Symbol.iterator]()}forEach(fn,thisArg){parts(this.e).forEach(fn,thisArg)}toString(){return this.value}}"
 " proto.getAttribute=function(x){x=String(x).toLowerCase();const m=attrs.get(this);return x==='id'?(this.id|| (m?.has(x)?'':null)):x==='class'?(this.className||(m?.has(x)?'':null)):x==='hidden'?(this.hidden?'':null):m?.get(x)??null};"
 " Object.defineProperties(proto,{dataset:{get(){const d=Object.create(null);for(const [k,v] of attrs.get(this)||[])if(k.startsWith('data-'))d[k.slice(5).replace(/-([a-z])/g,(_,x)=>x.toUpperCase())]=v;return d}},content:{get(){return this.getAttribute('content')||''}},name:{get(){return this.getAttribute('name')||''}},href:{get(){return this.getAttribute('href')||''}}});"
 " proto.hasAttribute=function(x){return this.getAttribute(x)!==null};"
 " const styles=new WeakMap();const cssName=x=>String(x).startsWith('--')?String(x):String(x).toLowerCase();class CSSStyleDeclaration{constructor(e){this.element=e;this.values=new Map();for(const item of (e.getAttribute('style')||'').split(';')){const i=item.indexOf(':');if(i>0){const k=cssName(item.slice(0,i).trim());let v=item.slice(i+1).trim(),priority='';if(/\\s*!important$/i.test(v)){v=v.replace(/\\s*!important$/i,'');priority='important'}if(k&&v)this.values.set(k,{v,priority})}}}get length(){return this.values.size}item(i){return [...this.values.keys()][i]??''}get cssText(){return [...this.values].map(([k,x])=>k+': '+x.v+(x.priority?' !important':'')+';').join(' ')}set cssText(v){const tmp={getAttribute:()=>String(v)};this.values=new CSSStyleDeclaration(tmp).values;this.sync()}sync(){this.element.setAttribute('style',this.cssText)}getPropertyValue(k){return this.values.get(cssName(k))?.v??''}getPropertyPriority(k){return this.values.get(cssName(k))?.priority??''}setProperty(k,v,p=''){k=cssName(k);v=String(v);p=String(p).toLowerCase();if(p&&p!=='important')return;if(!v){this.removeProperty(k);return}if(!/^--[\\w-]+$|^[a-z-]+$/.test(k))return;this.values.set(k,{v,priority:p});this.sync()}removeProperty(k){k=cssName(k);const v=this.getPropertyValue(k);this.values.delete(k);this.sync();return v}}const cssProps=['display','position','width','height','minWidth','minHeight','maxWidth','maxHeight','color','background','backgroundColor','opacity','margin','padding','border','borderRadius','fontSize','fontWeight','lineHeight','textAlign','flex','flexDirection','flexWrap','justifyContent','alignItems','gridTemplateColumns','gap','animation','animationName','animationDuration','transform','visibility','overflow','zIndex','top','left','right','bottom'];for(const p of cssProps){const k=p.replace(/[A-Z]/g,c=>'-'+c.toLowerCase());Object.defineProperty(CSSStyleDeclaration.prototype,p,{get(){return this.getPropertyValue(k)},set(v){this.setProperty(k,v)},configurable:true,enumerable:true})}Object.defineProperties(proto,{style:{get(){let s=styles.get(this);if(!s)styles.set(this,s=new CSSStyleDeclaration(this));return s}},innerHTML:{get(){return this.tagName==='script'?this.textContent:String(this.textContent).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;')}}});Object.defineProperty(globalThis,'CSSStyleDeclaration',{value:CSSStyleDeclaration,configurable:true,writable:true});"
 " proto.setAttribute=function(x,v){x=String(x).toLowerCase();v=String(v);if(!/^[^\\s=\\/<>]+$/.test(x)||x.length>128||v.length>4096)throw TypeError('Attribute limit');let m=attrs.get(this);if(!m)attrs.set(this,m=new Map());if(!m.has(x)&&m.size>=128)throw RangeError('Attribute capacity');m.set(x,v);if(x==='hidden')this.hidden=true;else if(x==='id')this.id=v;else if(x==='class')this.className=v};"
 " proto.removeAttribute=function(x){x=String(x).toLowerCase();attrs.get(this)?.delete(x);if(x==='hidden')this.hidden=false;else if(x==='id')this.id='';else if(x==='class')this.className=''};proto.toggleAttribute=function(x,force){const on=force===undefined?!this.hasAttribute(x):!!force;if(on)this.setAttribute(x,'');else this.removeAttribute(x);return on};proto.getAttributeNames=function(){return Array.from(attrs.get(this)?.keys()||[])};"
 " proto.matches=function(q){return matches(this,q)};proto.closest=function(q){for(let e=this;e;e=parent.get(e))if(matches(e,q))return e;return null};"
 " proto.contains=function(e){return this===e||within(e,this)};"
 " const list=a=>{Object.defineProperty(a,'item',{value:i=>a[i]??null});return a};const descendants=e=>{const a=[],q=(children.get(e)||[]).slice().reverse();while(q.length){const n=q.pop();a.push(n);const cs=children.get(n)||[];for(let i=cs.length-1;i>=0;i--)q.push(cs[i])}return a};proto.querySelectorAll=function(q){return list(descendants(this).filter(e=>matches(e,q)))};proto.querySelector=function(q){return this.querySelectorAll(q)[0]??null};proto.getElementsByTagName=function(q){q=String(q).toLowerCase();return list(descendants(this).filter(e=>q==='*'||e.tagName===q))};proto.getElementsByClassName=function(q){const names=String(q).trim().split(/\\s+/).filter(Boolean);return list(descendants(this).filter(e=>names.length&&names.every(x=>e.classList.contains(x))))};"
 " const setProto=Object.setPrototypeOf;for(const e of all)setProto(e,proto);const detached=new WeakSet();let created=0;const registry=new Map();const pending=new Map();class CustomElementRegistry{define(name,ctor){name=String(name);if(!/^[a-z][a-z0-9._-]*-[a-z0-9._-]+$/.test(name)||typeof ctor!=='function'||registry.has(name)||[...registry.values()].includes(ctor))throw TypeError('Invalid custom element definition');registry.set(name,ctor);const p=pending.get(name);if(p){p.resolve(ctor);pending.delete(name)}}get(name){return registry.get(String(name))}getName(ctor){for(const [name,c] of registry)if(c===ctor)return name;return null}whenDefined(name){name=String(name);const c=registry.get(name);if(c)return Promise.resolve(c);let p=pending.get(name);if(!p){if(pending.size>=128)throw RangeError('Custom element capacity');let resolve;const promise=new Promise(r=>resolve=r);p={promise,resolve};pending.set(name,p)}return p.promise}}const customElements=new CustomElementRegistry();"
 " function create(tag){if(++created>2048)throw RangeError('Detached DOM capacity');tag=String(tag).toLowerCase();if(!/^[a-z][\\w:-]*$/.test(tag))throw TypeError('Invalid element name');let e;const ctor=registry.get(tag);if(ctor){e=new ctor();if(!(e instanceof HTMLElement))throw TypeError('Invalid custom element');e.tagName=tag;e.id=e.id||'';e.className=e.className||'';e.textContent=e.textContent||'';e.hidden=!!e.hidden;if(!attrs.has(e))attrs.set(e,new Map())}else{e=mk(tag);setProto(e,proto)}detached.add(e);return e}const unlink=e=>{const p=parent.get(e);if(p){const a=children.get(p),i=a.indexOf(e);if(i>=0)a.splice(i,1);parent.delete(e)}};proto.appendChild=function(e){if(!(e instanceof Node)||e===this||within(this,e)||!detached.has(e))throw TypeError('Only detached snapshot elements may be attached');unlink(e);attach(e,this);if(e.isConnected&&typeof e.connectedCallback==='function')e.connectedCallback();return e};proto.removeChild=function(e){if(parent.get(e)!==this||!detached.has(e))throw TypeError('Only detached snapshot elements may be removed');const connected=e.isConnected;unlink(e);if(connected&&typeof e.disconnectedCallback==='function')e.disconnectedCallback();return e};proto.remove=function(){const p=parent.get(this);if(p)p.removeChild(this)};proto.append=function(...es){for(const e of es){if(!(e instanceof Node))throw TypeError('Text node creation unsupported');this.appendChild(e)}};"
 " function decodeForm(s){s=String(s).replace(/\\+/g,' ');try{return decodeURIComponent(s)}catch{return s.replace(/%([0-7][0-9a-f])/gi,(_,h)=>String.fromCharCode(parseInt(h,16)))}}const encodeForm=s=>encodeURIComponent(String(s)).replace(/%20/g,'+').replace(/[!'()~]/g,c=>'%'+c.charCodeAt(0).toString(16).toUpperCase());class URLSearchParams{constructor(value=''){this.pairs=[];this.update=null;if(value instanceof URLSearchParams)this.pairs=value.pairs.map(x=>x.slice());else if(typeof value==='string'){for(const p of value.replace(/^\\?/,'').split('&')){if(!p)continue;const i=p.indexOf('=');this.pairs.push([decodeForm(i<0?p:p.slice(0,i)),decodeForm(i<0?'':p.slice(i+1))])}}else if(value&&typeof value[Symbol.iterator]==='function'){for(const p of value){const a=[...p];if(a.length!==2)throw TypeError('Expected name/value pair');this.pairs.push(a.map(String))}}else if(value&&typeof value==='object'){this.pairs=Object.entries(value).map(([k,v])=>[k,String(v)])}}get size(){return this.pairs.length}get(k){k=String(k);return this.pairs.find(x=>x[0]===k)?.[1]??null}getAll(k){k=String(k);return this.pairs.filter(x=>x[0]===k).map(x=>x[1])}has(k,v){k=String(k);return this.pairs.some(x=>x[0]===k&&(v===undefined||x[1]===String(v)))}append(k,v){this.pairs.push([String(k),String(v)]);this.update?.()}set(k,v){k=String(k);v=String(v);const i=this.pairs.findIndex(x=>x[0]===k);if(i<0)this.pairs.push([k,v]);else this.pairs=this.pairs.filter((x,j)=>x[0]!==k||j===i).map((x,j)=>j===i?[k,v]:x);this.update?.()}delete(k,v){k=String(k);this.pairs=this.pairs.filter(x=>x[0]!==k||v!==undefined&&x[1]!==String(v));this.update?.()}sort(){this.pairs.sort((a,b)=>a[0]<b[0]?-1:a[0]>b[0]?1:0);this.update?.()}toString(){return this.pairs.map(([k,v])=>encodeForm(k)+'='+encodeForm(v)).join('&')}*entries(){yield* this.pairs}*keys(){for(const [k] of this.pairs)yield k}*values(){for(const [,v] of this.pairs)yield v}[Symbol.iterator](){return this.entries()}forEach(fn,ctx){for(const [k,v] of this.pairs)fn.call(ctx,v,k,this)}}"
 " const cleanPath=s=>{const out=[];const a=s.split('/');for(let i=0;i<a.length;i++){const x=a[i],dot=x.replace(/%2e/ig,'.');if(dot==='.'){if(i===a.length-1)out.push('')}else if(dot==='..'){if(out.length>1)out.pop();if(i===a.length-1)out.push('')}else out.push(x)}return out.join('/')||'/'};const urlEsc=s=>String(s).replace(/[\\u0000-\\u0020\\u007f-\\uffff]/gu,c=>encodeURIComponent(c));function parseURL(input,base){let s=String(input).trim().replace(/[\\t\\r\\n]/g,'');let scheme=s.match(/^([a-z][a-z0-9+.-]*):/i);if(!scheme){if(base===undefined)throw TypeError('Invalid URL');const b=new URL(base);if(!/^https?:$/.test(b.protocol))throw TypeError('Relative URL requires HTTP base');s=s.replace(/\\\\/g,'/');if(s.startsWith('//'))s=b.protocol+s;else if(s.startsWith('/'))s=b.origin+s;else if(s.startsWith('?'))s=b.origin+b.pathname+s;else if(s.startsWith('#'))s=b.href.split('#')[0]+s;else if(!s)s=b.href.split('#')[0];else s=b.origin+b.pathname.slice(0,b.pathname.lastIndexOf('/')+1)+s;scheme=s.match(/^([a-z][a-z0-9+.-]*):/i)}if(!scheme)throw TypeError('Invalid URL');const protocol=scheme[1].toLowerCase()+':';let rest=s.slice(scheme[0].length),hash='',search='';const h=rest.indexOf('#');if(h>=0){hash='#'+urlEsc(rest.slice(h+1));rest=rest.slice(0,h)}const q=rest.indexOf('?');if(q>=0){search='?'+urlEsc(rest.slice(q+1));rest=rest.slice(0,q)}if(!/^https?:$/.test(protocol))return {protocol,username:'',password:'',hostname:'',port:'',pathname:urlEsc(rest),search,hash,opaque:true};rest=rest.replace(/\\\\/g,'/');const match=rest.match(/^\\/\\/([^/]+)(\\/.*)?$/);if(!match)throw TypeError('Invalid HTTP URL');let authority=match[1],username='',password='';const at=authority.lastIndexOf('@');if(at>=0){const user=authority.slice(0,at),colon=user.indexOf(':');username=urlEsc(colon<0?user:user.slice(0,colon));password=colon<0?'':urlEsc(user.slice(colon+1));authority=authority.slice(at+1)}const hm=authority.match(/^(\\[[0-9a-f:.]+\\]|[a-z0-9.-]+)(?::([0-9]*))?$/i);if(!hm)throw TypeError('Unsupported host');const hostname=hm[1].toLowerCase();let port=hm[2]||'';if(port){if(+port>65535)throw TypeError('Invalid port');port=String(+port);if(protocol==='https:'&&port==='443'||protocol==='http:'&&port==='80')port=''}return {protocol,username,password,hostname,port,pathname:cleanPath(urlEsc(match[2]||'/')),search,hash,opaque:false}}"
 " class URL{constructor(input,base){this.parts=parseURL(input,base);this.params=new URLSearchParams(this.parts.search);this.params.update=()=>{const q=this.params.toString();this.parts.search=q?'?'+q:''}}static canParse(input,base){try{new URL(input,base);return true}catch{return false}}static parse(input,base){try{return new URL(input,base)}catch{return null}}get protocol(){return this.parts.protocol}get username(){return this.parts.username}get password(){return this.parts.password}get hostname(){return this.parts.hostname}get port(){return this.parts.port}get host(){return this.hostname+(this.port?':'+this.port:'')}get origin(){return this.parts.opaque?'null':this.protocol+'//'+this.host}get pathname(){return this.parts.pathname}set pathname(v){if(!this.parts.opaque)this.parts.pathname=cleanPath(urlEsc('/'+String(v).replace(/^\\/+/,'')))}get search(){return this.parts.search==='?'?'':this.parts.search}set search(v){v=String(v);this.parts.search=v?'?'+urlEsc(v.replace(/^\\?/,'')):'';this.params.pairs=new URLSearchParams(this.parts.search).pairs}get hash(){return this.parts.hash==='#'?'':this.parts.hash}set hash(v){v=String(v);this.parts.hash=v?'#'+urlEsc(v.replace(/^#/,'')):''}get searchParams(){return this.params}get href(){const p=this.parts;return p.protocol+(p.opaque?'':'//'+(p.username||p.password?p.username+(p.password?':'+p.password:'')+'@':'')+this.host)+p.pathname+p.search+p.hash}set href(v){const p=parseURL(v);this.parts=p;this.params.pairs=new URLSearchParams(p.search).pairs}toString(){return this.href}toJSON(){return this.href}}Object.defineProperties(globalThis,{URL:{value:URL,configurable:true,writable:true},URLSearchParams:{value:URLSearchParams,configurable:true,writable:true}});const locationURL=new URL(globalThis.__falcoDocumentURL);const location=Object.freeze({get href(){return locationURL.href},get origin(){return locationURL.origin},get protocol(){return locationURL.protocol},get host(){return locationURL.host},get hostname(){return locationURL.hostname},get port(){return locationURL.port},get pathname(){return locationURL.pathname},get search(){return locationURL.search},get hash(){return locationURL.hash},toString(){return locationURL.href}});Object.defineProperty(globalThis,'location',{value:location,configurable:true});"
 " const cookieJar=new Map();for(const part of globalThis.__falcoCookie.split(';')){const i=part.indexOf('=');if(i>0)cookieJar.set(part.slice(0,i).trim(),part.slice(i+1).trim())}function cookies(){return [...cookieJar].map(([k,v])=>k+'='+v).join('; ')}function setCookie(raw){const fields=String(raw).split(';');const v=fields.shift();const eq=v.indexOf('=');if(eq<1)return;const name=v.slice(0,eq).trim(),value=v.slice(eq+1).trim();if(!/^[!#$%&'*+.^_\\x60|~0-9A-Za-z-]+$/.test(name)||!/^[\\x21-\\x3A\\x3C-\\x7E]*$/.test(value))return;let remove=false,maxAge=null,expires=null;for(const f of fields){const i=f.indexOf('='),k=(i<0?f:f.slice(0,i)).trim().toLowerCase(),val=i<0?'':f.slice(i+1).trim();if(k==='domain'&&val.replace(/^\\./,'').toLowerCase()!==location.hostname)return;if(k==='path'&&val.startsWith('/')&&location.pathname!==val&&!location.pathname.startsWith(val.endsWith('/')?val:val+'/'))return;if(k==='secure'&&location.protocol!=='https:')return;if(k==='httponly')return;if(k==='max-age'&&/^-?\\d+$/.test(val))maxAge=Number(val);if(k==='expires')expires=Date.parse(val)}remove=maxAge!==null?maxAge<=0:expires!==null&&expires<=Date.now();if(remove){cookieJar.delete(name);return}const old=cookieJar.get(name);cookieJar.set(name,value);if(cookies().length>=4096){if(old===undefined)cookieJar.delete(name);else cookieJar.set(name,old)}}"
 " const doc={readyState:'complete',documentElement:root,body,head,location,URL:location.href,documentURI:location.href,baseURI:location.href,get cookie(){return cookies()},set cookie(v){setCookie(v)},createElement(tag){return create(tag)},getElementsByName(name){return list(descendants(root).filter(e=>e.getAttribute('name')===String(name)))},"
 " getElementById(id){return [root,...descendants(root)].find(e=>e.id===String(id))??null},querySelector(q){return this.querySelectorAll(q)[0]??null},"
 " querySelectorAll(q){return list([root,...descendants(root)].filter(e=>matches(e,q)))},getElementsByTagName(q){q=String(q).toLowerCase();return list([root,...descendants(root)].filter(e=>q==='*'||e.tagName.toLowerCase()===q))},"
 " getElementsByClassName(q){q=String(q).trim();return list(q?[root,...descendants(root)].filter(e=>q.split(/\\s+/).every(x=>e.classList.contains(x))):[])}};"
 " setProto(doc,Document.prototype);"
 " const listen=doc.addEventListener;doc.addEventListener=function(type,fn,opts){listen.call(this,type,fn,opts);if(type==='DOMContentLoaded'&&typeof fn==='function')Promise.resolve().then(()=>{fn.call(doc,new Event(type));if(opts&&opts.once)doc.removeEventListener(type,fn)})};"
 " for(const [name,value] of Object.entries({EventTarget,Event,CustomEvent,Node,Element,HTMLElement,Document,DocumentFragment,DOMTokenList,CustomElementRegistry,customElements,DOMException,AbortSignal,AbortController}))Object.defineProperty(globalThis,name,{value,writable:true,configurable:true});"
 " const viewport=globalThis.__falcoViewport;function queryMedia(q){return String(q).split(',').some(part=>{let s=part.trim().toLowerCase();if(s==='all'||s==='screen'||!s)return true;s=s.replace(/^(only\\s+)?(all|screen)\\s+and\\s+/,'');return s.split(/\\s+and\\s+/).every(t=>{const m=t.match(/^\\(\\s*([\\w-]+)\\s*:\\s*([^)]*?)\\s*\\)$/);if(!m)return false;const [_,key,v]=m;return key==='prefers-reduced-motion'?v==='reduce':key==='prefers-color-scheme'?v==='light':key==='prefers-contrast'?v==='no-preference':key==='forced-colors'?v==='none':key==='min-width'&&/^\\d+px$/.test(v)?viewport>=parseInt(v):key==='max-width'&&/^\\d+px$/.test(v)?viewport<=parseInt(v):false})})}"
 " class MediaQueryList extends EventTarget{constructor(q){super();this.media=String(q);this.matches=queryMedia(q);this.onchange=null}addListener(fn){this.addEventListener('change',fn)}removeListener(fn){this.removeEventListener('change',fn)}}Object.defineProperty(globalThis,'matchMedia',{value:q=>new MediaQueryList(q),configurable:true});Object.defineProperty(globalThis,'innerWidth',{value:viewport,configurable:true});"
 " const css={supports(prop,value){if(value===undefined){const m=String(prop).match(/^\\(\\s*([\\w-]+)\\s*:\\s*([\\w-]+)\\s*\\)$/);return m?this.supports(m[1],m[2]):false}return prop==='display'?['block','flex','grid','none'].includes(value):prop==='position'?['relative','absolute','fixed','static'].includes(value):false}};Object.defineProperty(globalThis,'CSS',{value:css,configurable:true});"
 " Object.defineProperty(globalThis,'queueMicrotask',{value:fn=>{if(typeof fn!=='function')throw TypeError('Callback required');Promise.resolve().then(fn)},configurable:true});"
 " const nativePerformance=globalThis.performance;const nativeNow=typeof nativePerformance?.now==='function'?nativePerformance.now.bind(nativePerformance):()=>Date.now();const initial=nativeNow();const origin=Date.now();const entries=[];let sequence=0;function stamp(){return Math.max(0,nativeNow()-initial)}class PerformanceEntry{constructor(name,type,start,duration,detail=null){this.name=name;this.entryType=type;this.startTime=start;this.duration=duration;this.detail=detail}toJSON(){return {name:this.name,entryType:this.entryType,startTime:this.startTime,duration:this.duration,detail:this.detail}}}class PerformanceMark extends PerformanceEntry{constructor(name,opts={}){const start=opts.startTime===undefined?stamp():Number(opts.startTime);if(!Number.isFinite(start)||start<0)throw TypeError('Invalid mark timestamp');super(String(name),'mark',start,0,opts.detail??null)}}class PerformanceMeasure extends PerformanceEntry{constructor(name,start,end,detail=null){super(String(name),'measure',start,end-start,detail)}}const record=e=>{if(entries.length>=2048)throw RangeError('Performance timeline capacity');entries.push({entry:e,seq:sequence++});return e};const select=(name,type)=>entries.filter(x=>(name===undefined||x.entry.name===String(name))&&(type===undefined||x.entry.entryType===String(type))).sort((a,b)=>a.entry.startTime-b.entry.startTime||a.seq-b.seq).map(x=>x.entry);const point=v=>{if(typeof v==='number'){if(!Number.isFinite(v)||v<0)throw TypeError('Invalid timestamp');return v}const a=entries.filter(x=>x.entry.entryType==='mark'&&x.entry.name===String(v));if(!a.length)throw Error('Unknown performance mark: '+v);return a[a.length-1].entry.startTime};const clear=(type,name)=>{for(let i=entries.length-1;i>=0;i--)if(entries[i].entry.entryType===type&&(name===undefined||entries[i].entry.name===String(name)))entries.splice(i,1)};"
 " class Performance extends EventTarget{get timeOrigin(){return origin}now(){return stamp()}mark(name,opts){if(arguments.length===0)throw TypeError('Name required');return record(new PerformanceMark(name,opts))}measure(name,startOrOptions,endMark){if(arguments.length===0)throw TypeError('Name required');let start=0,end=stamp(),detail=null;if(startOrOptions!==null&&typeof startOrOptions==='object'){const o=startOrOptions;detail=o.detail??null;const hasStart=o.start!==undefined,hasEnd=o.end!==undefined,hasDuration=o.duration!==undefined;if(endMark!==undefined||hasStart&&hasEnd&&hasDuration||hasDuration&&!hasStart&&!hasEnd)throw TypeError('Invalid measure options');if(hasStart)start=point(o.start);if(hasEnd)end=point(o.end);if(hasDuration){const duration=Number(o.duration);if(!Number.isFinite(duration)||duration<0)throw TypeError('Invalid duration');if(hasStart)end=start+duration;else start=end-duration}}else{if(startOrOptions!==undefined)start=point(startOrOptions);if(endMark!==undefined)end=point(endMark)}return record(new PerformanceMeasure(name,start,end,detail))}getEntries(){return select()}getEntriesByName(name,type){return select(name,type)}getEntriesByType(type){return select(undefined,type)}clearMarks(name){clear('mark',name)}clearMeasures(name){clear('measure',name)}}Object.defineProperty(globalThis,'performance',{value:new Performance(),configurable:true,writable:true});for(const [name,value] of Object.entries({Performance,PerformanceEntry,PerformanceMark,PerformanceMeasure}))Object.defineProperty(globalThis,name,{value,writable:true,configurable:true});"
 " const timers=new Map();let nextTimer=1;function schedule(fn,delay,args,repeat){if(typeof fn!=='function')throw TypeError('Timer callback must be a function');if(timers.size>=512)throw new DOMException('Too many timers','QuotaExceededError');delay=Number(delay);delay=Number.isFinite(delay)?Math.min(2147483647,Math.max(0,Math.trunc(delay))):0;if(repeat)delay=Math.max(4,delay);const id=nextTimer++;timers.set(id,{id,fn,args,repeat,delay,due:stamp()+delay});return id}const clearTimer=id=>timers.delete(Number(id));Object.defineProperties(globalThis,{setTimeout:{value:(fn,ms=0,...args)=>schedule(fn,ms,args,false),writable:true,configurable:true},clearTimeout:{value:clearTimer,writable:true,configurable:true},setInterval:{value:(fn,ms=0,...args)=>schedule(fn,ms,args,true),writable:true,configurable:true},clearInterval:{value:clearTimer,writable:true,configurable:true},requestAnimationFrame:{value:fn=>{if(typeof fn!=='function')throw TypeError('Callback required');return schedule(()=>fn(stamp()),16,[],false)},writable:true,configurable:true},cancelAnimationFrame:{value:clearTimer,writable:true,configurable:true}});function pumpTimers(){let first=null;for(const t of timers.values())if(!first||t.due<first.due||t.due===first.due&&t.id<first.id)first=t;if(!first)return -1;const now=stamp();if(first.due>now)return Math.ceil(first.due-now);if(first.repeat)first.due=now+first.delay;else timers.delete(first.id);first.fn.apply(globalThis,first.args);return 0}Object.defineProperty(globalThis,'__falcoPumpTimers',{value:pumpTimers,configurable:true});"
 " /* TextEncoder implements scalar-value UTF-8, including lone surrogate replacement. */ const scalarAt=(s,i)=>{let cp=s.charCodeAt(i),n=1;if(cp>=0xd800&&cp<=0xdbff){const lo=s.charCodeAt(i+1);if(lo>=0xdc00&&lo<=0xdfff){cp=0x10000+((cp-0xd800)<<10)+(lo-0xdc00);n=2}else cp=0xfffd}else if(cp>=0xdc00&&cp<=0xdfff)cp=0xfffd;return [cp,n]};function utf8Size(cp){return cp<0x80?1:cp<0x800?2:cp<0x10000?3:4}function putUTF8(dest,j,cp,n){if(n===1)dest[j]=cp;else if(n===2){dest[j]=0xc0|(cp>>6);dest[j+1]=0x80|(cp&63)}else if(n===3){dest[j]=0xe0|(cp>>12);dest[j+1]=0x80|((cp>>6)&63);dest[j+2]=0x80|(cp&63)}else{dest[j]=0xf0|(cp>>18);dest[j+1]=0x80|((cp>>12)&63);dest[j+2]=0x80|((cp>>6)&63);dest[j+3]=0x80|(cp&63)}}class TextEncoder{get encoding(){return 'utf-8'}encode(source=''){const s=String(source);let n=0;for(let i=0;i<s.length;){const [cp,len]=scalarAt(s,i);n+=utf8Size(cp);i+=len}const bytes=new Uint8Array(n);this.encodeInto(s,bytes);return bytes}encodeInto(source,dest){if(!(dest instanceof Uint8Array))throw TypeError('Destination must be a Uint8Array');const s=String(source);let read=0,written=0;while(read<s.length){const [cp,len]=scalarAt(s,read),n=utf8Size(cp);if(written+n>dest.length)break;putUTF8(dest,written,cp,n);read+=len;written+=n}return {read,written}}}"
 " function bytesOf(input){if(input===undefined)return new Uint8Array(0);if(input instanceof ArrayBuffer)return new Uint8Array(input);if(ArrayBuffer.isView(input))return new Uint8Array(input.buffer,input.byteOffset,input.byteLength);throw TypeError('Expected BufferSource')}class TextDecoder{#fatal;#ignoreBOM;#remaining=0;#code=0;#low=0x80;#high=0xbf;#bomSeen=false;constructor(label='utf-8',options={}){label=String(label).trim().toLowerCase();if(!['utf-8','utf8','unicode-1-1-utf-8','unicode11utf8','unicode20utf8','x-unicode20utf8'].includes(label))throw RangeError('Unsupported encoding: '+label);this.#fatal=!!options?.fatal;this.#ignoreBOM=!!options?.ignoreBOM}get encoding(){return 'utf-8'}get fatal(){return this.#fatal}get ignoreBOM(){return this.#ignoreBOM}#resetSequence(){this.#remaining=0;this.#code=0;this.#low=0x80;this.#high=0xbf}decode(input,options={}){const bytes=bytesOf(input),stream=!!options?.stream;let chunk=[],parts=[];const emit=cp=>{if(!this.#bomSeen){this.#bomSeen=true;if(!this.#ignoreBOM&&cp===0xfeff)return}if(cp<0x10000)chunk.push(cp);else{cp-=0x10000;chunk.push(0xd800+(cp>>10),0xdc00+(cp&1023))}if(chunk.length>=2048){parts.push(String.fromCharCode(...chunk));chunk=[]}};const error=()=>{this.#resetSequence();if(this.#fatal){this.#bomSeen=false;throw TypeError('Invalid UTF-8 data')}emit(0xfffd)};for(let i=0;i<bytes.length;){const b=bytes[i];if(!this.#remaining){i++;if(b<=0x7f){emit(b);continue}if(b>=0xc2&&b<=0xdf){this.#remaining=1;this.#code=b&31}else if(b>=0xe0&&b<=0xef){this.#remaining=2;this.#code=b&15;if(b===0xe0)this.#low=0xa0;if(b===0xed)this.#high=0x9f}else if(b>=0xf0&&b<=0xf4){this.#remaining=3;this.#code=b&7;if(b===0xf0)this.#low=0x90;if(b===0xf4)this.#high=0x8f}else error();continue}if(b<this.#low||b>this.#high){error();continue}i++;this.#low=0x80;this.#high=0xbf;this.#code=(this.#code<<6)|(b&63);if(--this.#remaining===0){const cp=this.#code;this.#resetSequence();emit(cp)}}if(!stream){if(this.#remaining)error();this.#resetSequence();this.#bomSeen=false}if(chunk.length)parts.push(String.fromCharCode(...chunk));return parts.join('')}}Object.defineProperties(globalThis,{TextEncoder:{value:TextEncoder,writable:true,configurable:true},TextDecoder:{value:TextDecoder,writable:true,configurable:true}});"
 " const b64='ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';function btoa(input){const s=String(input),out=[];for(let i=0;i<s.length;i+=3){const a=s.charCodeAt(i),b=i+1<s.length?s.charCodeAt(i+1):0,c=i+2<s.length?s.charCodeAt(i+2):0;if(a>255||b>255||c>255)throw new DOMException('String contains non-Latin-1 characters','InvalidCharacterError');out.push(b64[a>>2]+b64[((a&3)<<4)|(b>>4)]+(i+1<s.length?b64[((b&15)<<2)|(c>>6)]:'=')+(i+2<s.length?b64[c&63]:'='))}return out.join('')}function atob(input){let s=String(input).replace(/[\\t\\n\\f\\r ]/g,'');if(s.length%4===0)s=s.replace(/={1,2}$/,'');if(s.length%4===1||/[^A-Za-z0-9+/]/.test(s))throw new DOMException('Invalid base64','InvalidCharacterError');let chunk=[],out=[],acc=0,bits=0;for(const c of s){acc=(acc<<6)|b64.indexOf(c);bits+=6;if(bits>=8){bits-=8;chunk.push((acc>>bits)&255);acc&=(1<<bits)-1;if(chunk.length>=2048){out.push(String.fromCharCode(...chunk));chunk=[]}}}if(chunk.length)out.push(String.fromCharCode(...chunk));return out.join('')}Object.defineProperties(globalThis,{btoa:{value:btoa,writable:true,configurable:true},atob:{value:atob,writable:true,configurable:true}});"
 " const fetchBroker=globalThis.__falcoFetch;delete globalThis.__falcoFetch;const headerToken=/^[!#$%&'*+.^_\\x60|~0-9a-z-]+$/i;const headerName=n=>{n=String(n).toLowerCase();if(!headerToken.test(n))throw TypeError('Invalid header name');return n};const headerValue=v=>{v=String(v).replace(/^[\\t ]+|[\\t ]+$/g,'');if(/[\\0\\r\\n]/.test(v)||[...v].some(c=>c.charCodeAt(0)>255))throw TypeError('Invalid header value');return v};class Headers{#map=new Map();constructor(init){if(init instanceof Headers||init&&typeof init[Symbol.iterator]==='function'){for(const pair of init){const a=[...pair];if(a.length!==2)throw TypeError('Invalid header pair');this.append(a[0],a[1])}}else if(init!=null){for(const [k,v] of Object.entries(init))this.append(k,v)}}append(n,v){n=headerName(n);v=headerValue(v);const prev=this.#map.get(n);this.#map.set(n,prev===undefined?v:prev+', '+v)}set(n,v){this.#map.set(headerName(n),headerValue(v))}get(n){return this.#map.get(headerName(n))??null}has(n){return this.#map.has(headerName(n))}delete(n){this.#map.delete(headerName(n))}*entries(){yield* [...this.#map.entries()].sort((a,b)=>a[0]<b[0]?-1:a[0]>b[0]?1:0)}*keys(){for(const [k] of this.entries())yield k}*values(){for(const [,v] of this.entries())yield v}[Symbol.iterator](){return this.entries()}forEach(fn,ctx){for(const [k,v] of this.entries())fn.call(ctx,v,k,this)}}"
 " const requestState=new WeakMap(),responseState=new WeakMap();const bodyBytes=x=>x==null?null:typeof x==='string'?new TextEncoder().encode(x):x instanceof URLSearchParams?new TextEncoder().encode(x.toString()):bytesOf(x).slice();const useBody=(map,obj)=>{const s=map.get(obj);if(s.used)throw TypeError('Body already consumed');if(s.bytes===null)return new Uint8Array(0);s.used=true;return s.bytes.slice()};class Request{constructor(input,init={}){const prior=input instanceof Request?requestState.get(input):null;if(prior?.used&&init.body===undefined)throw TypeError('Body already consumed');const u=new URL(prior?prior.url:input,location.href);if(u.username||u.password)throw TypeError('URL credentials forbidden');u.hash='';let method=String(init.method??prior?.method??'GET').toUpperCase();if(!headerToken.test(method)||['CONNECT','TRACE','TRACK'].includes(method))throw TypeError('Invalid request method');const headers=new Headers(init.headers??prior?.headers);const signal=init.signal??prior?.signal??new AbortController().signal;if(!(signal instanceof AbortSignal))throw TypeError('Invalid abort signal');const bytes=init.body!==undefined?bodyBytes(init.body):prior?.bytes?.slice()??null;if((method==='GET'||method==='HEAD')&&bytes!==null)throw TypeError('GET/HEAD cannot have a body');const mode=String(init.mode??prior?.mode??'cors'),credentials=String(init.credentials??prior?.credentials??'same-origin'),redirect=String(init.redirect??prior?.redirect??'follow');if(!['cors','same-origin','no-cors'].includes(mode)||!['omit','same-origin','include'].includes(credentials)||!['follow','error','manual'].includes(redirect))throw TypeError('Invalid request option');requestState.set(this,{url:u.href,method,headers,signal,bytes,used:false,mode,credentials,redirect})}get url(){return requestState.get(this).url}get method(){return requestState.get(this).method}get headers(){return requestState.get(this).headers}get signal(){return requestState.get(this).signal}get mode(){return requestState.get(this).mode}get credentials(){return requestState.get(this).credentials}get redirect(){return requestState.get(this).redirect}get bodyUsed(){return requestState.get(this).used}get body(){return null}async arrayBuffer(){return useBody(requestState,this).buffer}async text(){return new TextDecoder().decode(useBody(requestState,this))}async json(){return JSON.parse(await this.text())}clone(){return new Request(this)}}"
 " class Response{constructor(body=null,init={}){const status=Number(init.status??200),statusText=String(init.statusText??'');if(!Number.isInteger(status)||status<200||status>599)throw RangeError('Invalid HTTP status');if(/[\\r\\n]/.test(statusText))throw TypeError('Invalid status text');const bytes=bodyBytes(body);if([204,205,304].includes(status)&&bytes!==null)throw TypeError('Status cannot contain a body');const headers=new Headers(init.headers);if(typeof body==='string'&&!headers.has('content-type'))headers.set('content-type','text/plain;charset=UTF-8');responseState.set(this,{status,statusText,headers,bytes,used:false,url:'',type:'default'})}get status(){return responseState.get(this).status}get statusText(){return responseState.get(this).statusText}get headers(){return responseState.get(this).headers}get ok(){return this.status>=200&&this.status<300}get url(){return responseState.get(this).url}get type(){return responseState.get(this).type}get redirected(){return false}get bodyUsed(){return responseState.get(this).used}get body(){return null}async arrayBuffer(){return useBody(responseState,this).buffer}async bytes(){return useBody(responseState,this)}async text(){return new TextDecoder().decode(useBody(responseState,this))}async json(){return JSON.parse(await this.text())}clone(){const s=responseState.get(this);if(s.used)throw TypeError('Body already consumed');const r=new Response(s.bytes,{status:s.status,statusText:s.statusText,headers:s.headers});Object.assign(responseState.get(r),{url:s.url,type:s.type});return r}static json(data,init={}){const h=new Headers(init.headers);if(!h.has('content-type'))h.set('content-type','application/json');return new Response(JSON.stringify(data),{...init,headers:h})}static error(){const r=new Response();Object.assign(responseState.get(r),{status:0,type:'error'});return r}static redirect(url,status=302){if(![301,302,303,307,308].includes(status))throw RangeError('Invalid redirect status');return new Response(null,{status,headers:{location:new URL(url,location.href).href}})}}async function fetch(input,init={}){const req=new Request(input,init);req.signal.throwIfAborted();const u=new URL(req.url);if(u.protocol!=='https:'||u.origin!==location.origin||req.method!=='GET'||req.credentials==='include'||[...req.headers].length||req.redirect==='manual')throw TypeError('Falco supports anonymous same-origin HTTPS GET without custom headers or redirects');const value=fetchBroker(req.url);req.signal.throwIfAborted();const headers=new Headers();if(value.contentType)headers.set('content-type',value.contentType);const bytes=new Uint8Array(value.bytes);headers.set('content-length',String(bytes.length));const res=new Response([204,205,304].includes(value.status)?null:bytes,{status:value.status,headers});Object.assign(responseState.get(res),{url:req.url,type:'basic'});return res}Object.defineProperties(globalThis,{Headers:{value:Headers,writable:true,configurable:true},Request:{value:Request,writable:true,configurable:true},Response:{value:Response,writable:true,configurable:true},fetch:{value:fetch,writable:true,configurable:true}});"
 " const navigator=Object.freeze({userAgent:'Falco/2.0 (FalconOS; x86_64)',appName:'Netscape',appVersion:'2.0',platform:'FalconOS x86_64',vendor:'FalconOS',product:'Falco',cookieEnabled:true,language:'en-US',languages:Object.freeze(['en-US','en'])});Object.defineProperty(globalThis,'navigator',{value:navigator,configurable:true});"
 " const windowEvents=new EventTarget();for(const name of ['addEventListener','removeEventListener','dispatchEvent'])Object.defineProperty(globalThis,name,{value:windowEvents[name].bind(windowEvents),writable:true,configurable:true});"
 " Object.defineProperty(globalThis,'document',{value:Object.freeze(doc),writable:false,configurable:false});"
 " Object.defineProperty(globalThis,'window',{value:globalThis,writable:false,configurable:false});"
 " Object.defineProperty(globalThis,'self',{value:globalThis,writable:false,configurable:false});"
 "})(globalThis.__falcoNodes); delete globalThis.__falcoNodes; delete globalThis.__falcoRoots; delete globalThis.__falcoMeta; delete globalThis.__falcoViewport; delete globalThis.__falcoDataScripts; delete globalThis.__falcoDocumentURL; delete globalThis.__falcoCookie;";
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
static JSValue cached_fetch(JSContext*c,JSValueConst self,int argc,JSValueConst*argv){
 (void)self;graph_ctx*g=JS_GetContextOpaque(c);
 if(argc!=1||!g||!g->in||!g->out)return JS_ThrowTypeError(c,"Network unavailable in this context");
 const char*url=JS_ToCString(c,argv[0]);if(!url)return JS_EXCEPTION;
 const fj_input*in=g->in;size_t n=strlen(url);
 if(n>=FJ_MODULE_URL||!https_name(url)){JS_FreeCString(c,url);return JS_ThrowTypeError(c,"Unsupported HTTPS URL");}
 for(unsigned i=0;i<in->fetch_count&&i<FJ_FETCH_MAX;i++){
    const fj_fetch*f=&in->fetches[i];if(strcmp(url,f->url))continue;
    JS_FreeCString(c,url);
    if(f->status<200||f->status>599||f->offset>in->fetch_used||f->size>in->fetch_used-f->offset)return JS_ThrowTypeError(c,"HTTPS request failed");
    JSValue obj=JS_NewObject(c);if(JS_IsException(obj))return obj;
    if(JS_SetPropertyStr(c,obj,"status",JS_NewInt32(c,f->status))<0||prop(c,obj,"contentType",f->content_type)<0||
       JS_SetPropertyStr(c,obj,"bytes",JS_NewArrayBufferCopy(c,in->fetch_pool+f->offset,f->size))<0){JS_FreeValue(c,obj);return JS_EXCEPTION;}
    return obj;
 }
 if(!g->out->missing[0]){memcpy(g->out->missing,url,n+1);g->out->fetch_pending=1;}
 JS_FreeCString(c,url);return JS_ThrowTypeError(c,"HTTPS response not yet available");
}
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
static size_t detail_append(JSContext*c,fj_output*out,size_t at,JSValueConst value){
 size_t len=0;const char*s=JS_ToCStringLen(c,&len,value);
 if(!s)return at;if(len>=sizeof out->detail-at)len=sizeof out->detail-at-1;
 for(size_t i=0;i<len;i++){unsigned char x=(unsigned char)s[i];out->detail[at+i]=(x>=32&&x<127)?(char)x:' ';}
 out->detail[at+len]=0;JS_FreeCString(c,s);return at+len;
}
static void failure_detail(JSContext*c,fj_output*out,JSValueConst value){
 if(!out)return;
 size_t at=detail_append(c,out,0,value);
 if(JS_IsObject(value)&&at+3<sizeof out->detail){
  JSValue stack=JS_GetPropertyStr(c,value,"stack");
  if(JS_IsString(stack)){out->detail[at++]=' ';out->detail[at++]='|';out->detail[at++]=' ';out->detail[at]=0;detail_append(c,out,at,stack);}
  JS_FreeValue(c,stack);
 }
}
static int eval_graph(page*p,const char*source,size_t size,int module,const char*name,const fj_input*in,fj_output*out){
 if(!p||p->count>MAX_DOM||!source||size>(in?FJ_MODULE_POOL:MAX_SOURCE))return 0;
 if(out){out->failure=1;out->detail[0]=0;out->missing[0]=0;out->fetch_pending=0;}
 JSRuntime*rt=JS_NewRuntime();if(!rt)return 0;
 JS_SetMemoryLimit(rt,44u*1024u*1024u);JS_SetMaxStackSize(rt,512u*1024u);
 quota q={1500};JS_SetInterruptHandler(rt,interrupted,&q);
 JSContext*c=JS_NewContext(rt);if(!c){JS_FreeRuntime(rt);return 0;}
 graph_ctx graph={in,out,JS_UNDEFINED};JS_SetContextOpaque(c,&graph);
 int ok=0;JSValue global=JS_UNDEFINED,nodes=JS_UNDEFINED,result=JS_UNDEFINED,compiled=JS_UNDEFINED,timer_pump=JS_UNDEFINED;
 static page staged;
 if(out)out->failure=4;
 if(in&&in->import_map_size){if(in->import_map_size>=FJ_IMPORT_MAP)goto done;graph.map=JS_ParseJSON(c,in->import_map,in->import_map_size,"importmap.json");if(JS_IsException(graph.map))goto done;}
 if(module||in)JS_SetModuleLoaderFunc(rt,normalize_module,load_module,&graph);
 /* Static import discovery precedes the costly DOM snapshot. */
 if(module){compiled=JS_Eval(c,source,size,name,JS_EVAL_TYPE_MODULE|JS_EVAL_FLAG_COMPILE_ONLY);if(JS_IsException(compiled))goto done;set_meta(c,JS_VALUE_GET_PTR(compiled),name);}
 if(out)out->failure=2;
 global=JS_GetGlobalObject(c);nodes=JS_NewArray(c);staged=*p;
 if(JS_SetPropertyStr(c,global,"__falcoFetch",JS_NewCFunction(c,cached_fetch,"fetchBroker",1))<0)goto done;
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
 JSValue data=JS_NewArray(c);
 if(JS_IsException(data))goto done;
 if(in){
    if(in->data_count>FJ_DATA_SCRIPTS||in->data_used>FJ_DATA_POOL){JS_FreeValue(c,data);goto done;}
    for(unsigned i=0;i<in->data_count;i++){
        const fj_data_script*d=&in->data_scripts[i];
        if(d->offset>in->data_used||d->size>in->data_used-d->offset||!memchr(d->attrs,0,sizeof d->attrs)){JS_FreeValue(c,data);goto done;}
        JSValue pair=JS_NewArray(c);
        if(JS_IsException(pair)){JS_FreeValue(c,data);goto done;}
        if(JS_SetPropertyUint32(c,pair,0,JS_NewString(c,d->attrs))<0||JS_SetPropertyUint32(c,pair,1,JS_NewStringLen(c,in->data_pool+d->offset,d->size))<0){JS_FreeValue(c,pair);JS_FreeValue(c,data);goto done;}
        if(JS_SetPropertyUint32(c,data,i,pair)<0){JS_FreeValue(c,data);goto done;}
    }
 }
 if(JS_SetPropertyStr(c,global,"__falcoDataScripts",data)<0||prop(c,global,"__falcoDocumentURL",in&&in->document_url[0]?in->document_url:name)<0||prop(c,global,"__falcoCookie",in?in->cookie:"")<0)goto done;
 if(out)out->failure=3;
 result=JS_Eval(c,bootstrap,sizeof bootstrap-1,"falco-dom.js",JS_EVAL_TYPE_GLOBAL);
 if(JS_IsException(result))goto done;
 JS_FreeValue(c,result);result=JS_UNDEFINED;
 timer_pump=JS_GetPropertyStr(c,global,"__falcoPumpTimers");
 if(!JS_IsFunction(c,timer_pump))goto done;
 JSAtom pump_atom=JS_NewAtom(c,"__falcoPumpTimers");JS_DeleteProperty(c,global,pump_atom,0);JS_FreeAtom(c,pump_atom);
 if(out)out->failure=4;
 if(module){
  if(out)out->failure=5;
  result=JS_EvalFunction(c,compiled);compiled=JS_UNDEFINED;
 }else result=JS_Eval(c,source,size,name,JS_EVAL_TYPE_GLOBAL);
 if(JS_IsException(result))goto done;
 if(out)out->failure=6;
 JSContext*job_ctx=NULL;int job=0;unsigned jobs=0,timer_steps=0;
 /* Drain promise jobs between tasks. The real initial-navigation window
  * is bounded; pending top-level await still fails rather than passing. */
 const uint64_t timer_start=monotonic_ms();
 for(;;){
  do{
   if(jobs>=8192u){if(out)strcpy(out->detail,"Microtask safety ceiling reached");goto done;}
   job=JS_ExecutePendingJob(rt,&job_ctx);
   if(job>0)jobs++;
  }while(job>0);
  if(job<0){JSValue exc=JS_GetException(job_ctx?job_ctx:c);failure_detail(job_ctx?job_ctx:c,out,exc);JS_FreeValue(job_ctx?job_ctx:c,exc);goto done;}
  int pending=module&&JS_IsPromise(result)&&JS_PromiseState(c,result)==JS_PROMISE_PENDING;
  if(module&&JS_IsPromise(result)&&JS_PromiseState(c,result)==JS_PROMISE_REJECTED)break;
  uint64_t elapsed=monotonic_ms()-timer_start,limit=pending?500u:100u;
  if(elapsed>=limit||timer_steps>=256u)break;
  JSValue wait=JS_Call(c,timer_pump,JS_UNDEFINED,0,NULL);
  if(JS_IsException(wait)){JS_FreeValue(c,wait);goto done;}
  int32_t ms=0;int converted=JS_ToInt32(c,&ms,wait);JS_FreeValue(c,wait);
  if(converted<0)goto done;
  if(ms<0)break;
  if(!ms){timer_steps++;continue;}
  if((uint64_t)ms>limit-elapsed)break;
  timer_wait((unsigned)(ms>10?10:ms));
 }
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
 if(out){
    JSValue d=JS_GetPropertyStr(c,global,"document"),v=JS_GetPropertyStr(c,d,"cookie");size_t n=0;const char*s=JS_ToCStringLen(c,&n,v);
    if(!s||n>=sizeof out->cookie||memchr(s,0,n)){if(s)JS_FreeCString(c,s);JS_FreeValue(c,v);JS_FreeValue(c,d);goto done;}
    memcpy(out->cookie,s,n);out->cookie[n]=0;JS_FreeCString(c,s);JS_FreeValue(c,v);JS_FreeValue(c,d);
 }
 *p=staged;ok=1;if(out)out->failure=0;
done:
 if(!ok){JSValue exc=JS_GetException(c);if(out&&!out->detail[0]&&!JS_IsNull(exc)&&!JS_IsUndefined(exc))failure_detail(c,out,exc);JS_FreeValue(c,exc);}
 JS_FreeValue(c,timer_pump);JS_FreeValue(c,compiled);JS_FreeValue(c,graph.map);JS_FreeValue(c,result);JS_FreeValue(c,nodes);JS_FreeValue(c,global);JS_FreeContext(c);JS_FreeRuntime(rt);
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
        else if(out->missing[0])out->status=out->fetch_pending?FJ_NEED_FETCH:FJ_NEED_MODULE;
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
 "if(typeof require!=='undefined'||typeof std!=='undefined'||typeof os!=='undefined')throw Error('host capability');"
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
 const char dom[]="const e=document.getElementById('status');if(!(e instanceof HTMLElement)||!(e instanceof Node))throw Error('prototype');e.classList.add('added','other');if(!e.classList.toggle('active')||e.classList.toggle('active')||!e.classList.replace('other','new')||!e.matches('.added.new'))throw Error('token list');e.setAttribute('data-test','actual');if(e.dataset.test!=='actual'||!e.toggleAttribute('hidden')||e.toggleAttribute('hidden'))throw Error('attributes');let called=0;class Probe extends HTMLElement{connectedCallback(){called++}disconnectedCallback(){called++}}customElements.define('falco-probe',Probe);const child=document.createElement('falco-probe');child.setAttribute('id','created');document.body.appendChild(child);if(!(child instanceof Probe)||!child.isConnected||document.querySelectorAll('#created').item(0)!==child||called!==1)throw Error('custom element');document.body.removeChild(child);if(child.isConnected||called!==2)throw Error('remove');await customElements.whenDefined('falco-probe');queueMicrotask(()=>e.textContent='DOM methods passed');";
 if(!eval_page(&p,dom,sizeof dom-1,1)||strcmp(p.nodes[0].text,"DOM methods passed"))return 1;
 puts("PASS DOM prototypes, token mutations, real attribute state, detached custom-element lifecycle and microtasks");
 const char perf[]="const begin=performance.now();const a=performance.mark('js-parse-end:test.js',{startTime:2,detail:{actual:1}});const b=performance.mark('end',{startTime:9});const m=performance.measure('parse','js-parse-end:test.js','end');if(!(a instanceof PerformanceMark)||m.duration!==7||m.startTime!==2||a.detail.actual!==1||performance.getEntriesByType('mark').length!==2||performance.getEntriesByName('parse','measure')[0]!==m||performance.now()<begin||!Number.isFinite(performance.timeOrigin))throw Error('Performance timeline');performance.clearMarks('end');performance.clearMeasures();if(performance.getEntries().length!==1)throw Error('clear');let rejected=false;try{performance.measure('bad','missing')}catch(e){rejected=true}if(!rejected)throw Error('missing mark');document.getElementById('status').textContent='Performance API passed';";
 if(!eval_page(&p,perf,sizeof perf-1,1)||strcmp(p.nodes[0].text,"Performance API passed"))return 1;
 puts("PASS real Performance.mark/measure/now, named entries, timing detail and clearing");
 static fj_input in;static fj_output out;strcpy(in.root,"https://cdn.example/app/main.js");
 const char root[]="import {answer} from './sub/../dep.js'; document.getElementById('status').textContent=String(answer);";
 const char dep[]="export const answer=42;";
 const char reject_detail[]="await Promise.reject(new Error('Falco diagnostic regression'));";
 if(eval_graph(&p,reject_detail,sizeof reject_detail-1,1,in.root,&in,&out)||!strstr(out.detail,"Falco diagnostic regression")||!strstr(out.detail,"https://cdn.example/app/main.js"))return 1;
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
 const char json[]="{\"login\":\"sample\",\"enabled\":true}";in.data_count=1;in.data_used=sizeof json-1;in.data_scripts[0].offset=0;in.data_scripts[0].size=sizeof json-1;strcpy(in.data_scripts[0].attrs,"id='client-env' type='application/json'");memcpy(in.data_pool,json,sizeof json-1);
 const char webapi[]="const el=document.querySelector('script#client-env[type=\"application/json\"]');const env=JSON.parse(el.textContent);if(env.login!=='sample'||env.enabled!==true)throw Error('JSON DOM');const url=new URL('./sub/../main.js?x=1&x=2#ok',import.meta.url);if(url.href!=='https://cdn.example/app/main.js?x=1&x=2#ok'||url.searchParams.getAll('x').join(',')!=='1,2')throw Error('URL');url.searchParams.set('x','a b');if(url.search!=='?x=a+b'||new URL('?query=z',url).pathname!=='/app/main.js'||URL.canParse('https://bad host/'))throw Error('URL params');const style=document.createElement('div').style;if(!('animation' in style))throw Error('CSSOM');style.setProperty('color','red','important');style.width='12px';if(style.color!=='red'||style.getPropertyPriority('color')!=='important'||style.getPropertyValue('width')!=='12px'||style.removeProperty('color')!=='red'||style.color!=='')throw Error('CSSOM state');if(document.cookie!=='')throw Error('initial cookie');document.cookie='probe=yes; path=/; secure';document.cookie='blocked=yes; domain=unrelated.test';if(document.cookie!=='probe=yes'||!document.cookie.match(/probe=yes/))throw Error('cookie');document.getElementById('status').textContent='Web API passed';";
 if(!eval_graph(&p,webapi,sizeof webapi-1,1,in.root,&in,&out)||strcmp(p.nodes[0].text,"Web API passed")||strcmp(out.cookie,"probe=yes")){fprintf(stderr,"web API failed: %u %s\n",out.failure,out.detail);return 1;}
 strcpy(in.cookie,out.cookie);const char cookie_next[]="if(document.cookie!=='probe=yes')throw Error('cookie transfer');document.cookie='probe=; Max-Age=0';if(document.cookie!=='')throw Error('cookie deletion');";
 if(!eval_graph(&p,cookie_next,sizeof cookie_next-1,1,in.root,&in,&out)||out.cookie[0])return 1;
 puts("PASS actual JSON script DOM, URL and search params, CSS declaration state and navigation-scoped cookie transfer");
 const char cancel[]="const a=new AbortController();const b=new AbortController();const any=AbortSignal.any([a.signal,b.signal]);let calls=0,removed=0;const target=document.getElementById('status');target.addEventListener('probe',()=>removed++,{signal:a.signal});a.signal.addEventListener('abort',()=>calls++);a.signal.onabort=()=>calls++;a.abort('reason');a.abort('ignored');target.dispatchEvent(new Event('probe'));if(!any.aborted||any.reason!=='reason'||calls!==2||removed!==0)throw Error('abort state');let threw=false;try{any.throwIfAborted()}catch(e){threw=e==='reason'}if(!threw||AbortSignal.abort().reason.name!=='AbortError'||AbortSignal.abort().reason.code!==20)throw Error('abort reason');const s=AbortSignal.timeout(20);let timer=0;const canceled=setTimeout(()=>timer=99,0);clearTimeout(canceled);const started=performance.now();await new Promise((resolve,reject)=>{s.addEventListener('abort',()=>{if(!s.aborted||s.reason.name!=='TimeoutError'||performance.now()-started<10){reject(Error('timeout state'));return}resolve()},{once:true})});await new Promise(resolve=>setTimeout(()=>{timer=7;resolve()},10));if(timer!==7)throw Error('timer delivery');target.textContent='Abort API passed';";
 if(!eval_graph(&p,cancel,sizeof cancel-1,1,in.root,&in,&out)||strcmp(p.nodes[0].text,"Abort API passed")){fprintf(stderr,"abort/timer failed: %u %s\n",out.failure,out.detail);return 1;}
 puts("PASS real AbortSignal/AbortController, reason propagation, listener cancellation and timed task delivery");
 const char encoding[]="const enc=new TextEncoder(),dec=new TextDecoder();const str='A\\u0130\\u015f\\u00e7\\u011f\\u00fc\\u00f6\\ud83e\\udd85';const data=enc.encode(str);if(enc.encoding!=='utf-8'||data.length!==17||dec.decode(data)!==str)throw Error('UTF8 roundtrip');const invalid=enc.encode('\\ud800Z\\udc00');if([...invalid].join(',')!=='239,191,189,90,239,191,189')throw Error('Surrogate handling');const small=new Uint8Array(3);let partial=enc.encodeInto('\\ud83e\\udd85',small);if(partial.read||partial.written)throw Error('Partial scalar');const larger=new Uint8Array(5);partial=enc.encodeInto('A\\ud83e\\udd85Z',larger);if(partial.read!==3||partial.written!==5||dec.decode(larger)!=='A\\ud83e\\udd85')throw Error('encodeInto counts');const stream=new TextDecoder();if(stream.decode(Uint8Array.of(0xef,0xbb),{stream:true})!==''||stream.decode(Uint8Array.of(0xbf,0xf0,0x9f),{stream:true})!==''||stream.decode(Uint8Array.of(0xa6,0x85))!=='\\ud83e\\udd85')throw Error('Streaming BOM/UTF8');if(dec.decode(Uint8Array.of(0xe0,0x80,0x80,65))!=='\\ufffd\\ufffd\\ufffdA'||dec.decode(Uint8Array.of(0xe2,0x82,65))!=='\\ufffdA'||dec.decode(Uint8Array.of(0xc2))!=='\\ufffd')throw Error('Malformed UTF8');let fatal=false;try{new TextDecoder('UTF-8',{fatal:true}).decode(Uint8Array.of(0xff))}catch(e){fatal=e instanceof TypeError}if(!fatal||new TextDecoder('utf8',{ignoreBOM:true}).decode(Uint8Array.of(0xef,0xbb,0xbf))!=='\\ufeff')throw Error('Decoder options');if(btoa('\\x00\\xffA')!=='AP9B'||atob(' A P 9 B\\n')!=='\\x00\\xffA'||atob('YQ')!=='a')throw Error('Base64');let rejected=false;try{atob('a===')}catch(e){rejected=e.name==='InvalidCharacterError'}if(!rejected)throw Error('Base64 validation');document.getElementById('status').textContent='Encoding passed';";
 if(!eval_graph(&p,encoding,sizeof encoding-1,1,in.root,&in,&out)||strcmp(p.nodes[0].text,"Encoding passed")){fprintf(stderr,"encoding failed: %u %s\n",out.failure,out.detail);return 1;}
 puts("PASS real UTF-8 TextEncoder/TextDecoder, streaming, invalid input, encodeInto and Base64");
 const char request_probe[]="await fetch(\"/api\",{credentials:\"omit\"});";
 if(eval_graph(&p,request_probe,sizeof request_probe-1,1,in.root,&in,&out)||!out.fetch_pending||strcmp(out.missing,"https://example.com/api"))return 1;
 const char fetch_body[]="{\"error\":\"missing\"}";in.fetch_count=1;in.fetch_used=sizeof fetch_body-1;in.fetches[0].size=in.fetch_used;in.fetches[0].status=404;strcpy(in.fetches[0].url,"https://example.com/api");strcpy(in.fetches[0].content_type,"application/json");memcpy(in.fetch_pool,fetch_body,in.fetch_used);
 const char fetch_probe[]="const r=await fetch('/api',{credentials:'omit'});if(r.status!==404||r.ok||r.url!=='https://example.com/api'||r.headers.get('Content-Type')!=='application/json')throw Error('HTTP status');const copy=r.clone();if((await copy.json()).error!=='missing'||(await r.text())!=='{\"error\":\"missing\"}'||!r.bodyUsed)throw Error('body');let consumed=false,blocked=false;try{await r.text()}catch(e){consumed=e instanceof TypeError}try{await fetch('https://other.example/api')}catch(e){blocked=e instanceof TypeError}if(!consumed||!blocked)throw Error('fetch policy');const c=new AbortController();c.abort('stopped');try{await fetch('/api',{signal:c.signal});throw Error('abort ignored')}catch(e){if(e!=='stopped')throw e}const h=new Headers({A:'1'});h.append('a','2');if(h.get('A')!=='1, 2')throw Error('headers');const local=Response.json({a:42});if((await local.json()).a!==42)throw Error('response json');let post=false;try{await fetch('/api',{method:'POST',body:'a'})}catch(e){post=e instanceof TypeError}if(!post)throw Error('POST should be blocked');document.getElementById('status').textContent='Fetch APIs passed';";
 if(!eval_graph(&p,fetch_probe,sizeof fetch_probe-1,1,in.root,&in,&out)||strcmp(p.nodes[0].text,"Fetch APIs passed")){fprintf(stderr,"fetch test failed: %u %s\n",out.failure,out.detail);return 1;}
 puts("PASS fetch replay IPC, HTTP status and body, origin policy and abort");
 static page heavy;heavy.count=MAX_DOM;
 for(unsigned i=0;i<heavy.count;i++){strcpy(heavy.nodes[i].tag,"div");strcpy(heavy.nodes[i].klass,"content item");snprintf(heavy.nodes[i].id,sizeof heavy.nodes[i].id,"node-%u",i);strcpy(heavy.nodes[i].text,"old");heavy.nodes[i].parent=i?0:-1;}
 const char modern[]="const nodes=document.getElementsByClassName('content item'); if(nodes.length!==2048)throw Error('count'); const e=document.getElementById('node-2047'); if(!e.classList.contains('item')||e.nodeType!==1||e.nodeName!=='DIV')throw Error('DOM'); if(e.parentElement!==document.getElementById('node-0')||!e.matches('div.content.item')||e.closest('#node-0')!==e.parentElement||e.parentElement.querySelector('div#node-2047')!==e)throw Error('tree'); e.setAttribute('hidden','');e.removeAttribute('hidden');e.innerText='heavy page ready';";
 if(!eval_graph(&heavy,modern,sizeof modern-1,1,in.root,&in,&out)||strcmp(heavy.nodes[MAX_DOM-1].text,"heavy page ready")){fprintf(stderr,"heavy DOM graph failed at stage %u\n",out.failure);return 1;}
 puts("PASS 2048-node DOM module, shared prototype, class and tag queries");
 return 0;
}

#endif
