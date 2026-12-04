/* Fixed review relay: never forwards a caller-selected URL, repository,
 * credential or arbitrary issue body. Submitted packages are never executed. */
const REPO="hanefimert2016-oss/FalconOS-Marketplace";
const CODE=/^fp_[0-9a-f]{32}$/;
const SHORT_ALPHABET="123456789abcdefghjkmnpqrstuvwxyz";
const SHORT=/^[1-9a-hjkmnp-z]{10}$/;
function shortCode(){return Array.from(crypto.getRandomValues(new Uint8Array(10)),x=>SHORT_ALPHABET[x&31]).join("");}
async function codeHash(env,code){return sha(SHORT.test(code)?env.IP_HASH_SECRET+"\0short-code\0"+code:code);}
const COMMANDS=new Set(["echo","date","uname","uptime","whoami","pwd","ls","help","cal","hwinfo","free","df","clear","doctor","isostudio","storagecenter","themecreator","codedium","update","ver","version","lscpu","ssdinfo","vmdinfo","batteryinfo","hdainfo","audioinfo","netcards","lspci"]);
// Daily limits are UTC-based and existing counters remain intact.
const LIMITS=Object.freeze({verificationAttempts:300,approvals:100,approvalsGlobal:10000,reviewAttempts:300,shortAttemptsGlobal:10000,reviews:50,reviewsGlobal:5000});
function limitResponse(error,scope,limit){
  const next=new Date();
  next.setUTCHours(24,0,0,0);
  return json(429,{error,scope,limit,reset_at:next.toISOString()});
}
const HEADERS={"cache-control":"no-store","x-content-type-options":"nosniff","referrer-policy":"no-referrer","x-falcon-publish-revision":"publish-limits-v5"};
function json(status,body){return new Response(JSON.stringify(body),{status,headers:{...HEADERS,"content-type":"application/json; charset=utf-8"}});}
function hex(bytes){return [...new Uint8Array(bytes)].map(b=>b.toString(16).padStart(2,"0")).join("");}
async function sha(data){return hex(await crypto.subtle.digest("SHA-256",typeof data==="string"?new TextEncoder().encode(data):data));}
const SDK_BINARY=new Set(["let","add","sub","mul","div","mod","min","max"]);
const SDK_UNARY=new Set(["abs","neg","inc","dec"]);
const SDK_MUTATION=new Set([...SDK_BINARY,...SDK_UNARY,"clamp","swap"]);
const SDK_COMPARE=new Set(["eq","ne","lt","le","gt","ge"]);
const SDK_NAME=/^[a-z][a-z0-9_]{0,15}$/;
function sdkInteger(s){return typeof s==="string"&&/^-?[0-9]+$/.test(s)&&Number(s)>=-2147483648&&Number(s)<=2147483647;}
function sdkOperand(s){return sdkInteger(s)||typeof s==="string"&&s.startsWith("@")&&SDK_NAME.test(s.slice(1));}
function sdkSimple(w){
  if(SDK_BINARY.has(w[0]))return w.length===3&&SDK_NAME.test(w[1])&&sdkOperand(w[2]);
  if(SDK_UNARY.has(w[0])||w[0]==="unsetvar")return w.length===2&&SDK_NAME.test(w[1]);
  if(w[0]==="clamp")return w.length===4&&SDK_NAME.test(w[1])&&sdkOperand(w[2])&&sdkOperand(w[3]);
  if(w[0]==="swap")return w.length===3&&SDK_NAME.test(w[1])&&SDK_NAME.test(w[2]);
  if(["showtext","cleartext"].includes(w[0]))return w.length===2&&SDK_NAME.test(w[1]);
  if(w[0]==="textlen")return w.length===3&&SDK_NAME.test(w[1])&&SDK_NAME.test(w[2]);
  if(w[0]==="show")return w.length===2&&sdkOperand(w[1]);
  return ["vars","resetvars","sdkhelp"].includes(w[0])&&w.length===1;
}
function allowed(line){
  if(!line||line.length>180||/[^\x20-\x7e]|[;|<>$\\\x60&]/.test(line))return false;
  const [cmd,...args]=line.trimEnd().split(/ +/);
  if(cmd==="repeat")return args.length>=3&&sdkInteger(args[0])&&Number(args[0])>=1&&Number(args[0])<=64&&SDK_MUTATION.has(args[1])&&sdkSimple(args.slice(1));
  if(cmd==="when")return args.length>=5&&sdkOperand(args[0])&&SDK_COMPARE.has(args[1])&&sdkOperand(args[2])&&(SDK_MUTATION.has(args[3])||args[3]==="show"||args[3]==="unsetvar")&&sdkSimple(args.slice(3));
  if(COMMANDS.has(cmd))return cmd==="echo"||cmd==="update"&&(args.length===0||args.length===1&&args[0]==="status")||args.length===0;
  return sdkSimple([cmd,...args]);
}
function field(s,n){return s.length>0&&s.length<n&&!/[|<>&$]/.test(s);}
function modernUI(line,seen){
  const eq=line.indexOf("=");if(eq<0)return false;
  const key=line.slice(4,eq),v=line.slice(eq+1);
  const choices={theme:["system","midnight","light"],accent:["blue","teal","violet","amber","rose"],layout:["grid","stack"]};
  if(Object.hasOwn(choices,key)||key==="badge"){
    if(seen.has(key))return false;seen.add(key);
    return key==="badge"?field(v,30):choices[key].includes(v);
  }
  if(["rect","line","circle"].includes(key)){
    const count=[...seen].filter(k=>k.startsWith("shape-")).length,p=v.split("|");
    if(!seen.has("canvas")||count>=24||p.length!==(key==="circle"?4:5)||!/^#[0-9a-fA-F]{6}$/.test(p.at(-1)))return false;
    if(!p.slice(0,-1).every(a=>sdkInteger(a)&&Number(a)>=0&&Number(a)<=1000))return false;
    const [x,y,a,b]=p.slice(0,-1).map(Number);
    if(key==="rect"&&(!a||!b||x+a>1000||y+b>1000))return false;
    if(key==="circle"&&(!a||x<a||y<a||x+a>1000||y+a>1000))return false;
    seen.add("shape-"+count);return true;
  }
  if(!["card","progress","note","input","canvas"].includes(key))return false;
  const count=[...seen].filter(k=>k.startsWith("widget-")).length;
  if(count>=8)return false;seen.add("widget-"+count);
  if(key==="canvas"){if(seen.has("canvas"))return false;seen.add("canvas");return field(v,65);}
  if(key==="note")return field(v,65);
  const p=v.split("|");
  if(key==="input"){
    if(p.length!==2||!field(p[0],65)||!SDK_NAME.test(p[1]))return false;
    const name="input-"+p[1];if(seen.has(name)||[...seen].filter(k=>k.startsWith("input-")).length>=4)return false;
    seen.add(name);return true;
  }
  return p.length===(key==="card"?2:3)&&field(p[0],65)&&p[1].length<19&&sdkOperand(p[1])&&(key==="card"||sdkInteger(p[2])&&Number(p[2])>0);
}
export function validPackage(s){
  if(typeof s!=="string"||s.length<70||s.length>8191||/[^\x20-\x7e\n]/.test(s)||!s.endsWith("\n"))return null;
  const l=s.split("\n");
  if(l[0]!=="FAPP/1"||!/^id=[a-z][a-z0-9-]{1,31}$/.test(l[1])||!/^name=.{1,40}$/.test(l[2])||!/^version=.{1,24}$/.test(l[3])||!/^summary=.{1,75}$/.test(l[4])||l[5]!=="")return null;
  const v=l[3].slice(8);
  if(!/^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(?:-[a-z0-9-]+(?:\.[a-z0-9-]+)*)?$/.test(v))return null;
  const [main,pre]=v.split(/-(.*)/s);
  if(main.split(".").some(x=>Number(x)>4294967295)||pre&&pre.split(".").some(x=>/^0\d+$/.test(x)))return null;
  let title=0,desc=0,buttons=0,commands=0;const modernSeen=new Set();
  for(const line of l.slice(6,-1)){
    if(line.length>182)return null;
    if(line.startsWith("#ui:")){
      if(line.startsWith("#ui:title=")){if(title++||!field(line.slice(10),70))return null;}
      else if(line.startsWith("#ui:text=")){if(desc++||!field(line.slice(9),164))return null;}
      else if(line.startsWith("#ui:button=")){const i=line.indexOf("|",11);if(++buttons>12||i<0||!field(line.slice(11,i),30)||!allowed(line.slice(i+1)))return null;}
      else if(!modernUI(line,modernSeen))return null;
    }else if(line&&!line.startsWith("#")){if(!allowed(line))return null;commands++;}
  }
  return commands?{id:l[1].slice(3),version:v}:null;
}
async function limitedBody(request,cap){
  const declared=request.headers.get("content-length");
  if(declared&&(!/^\d+$/.test(declared)||Number(declared)>cap))throw Error("size");
  const reader=request.body?.getReader();if(!reader)throw Error("body");
  let total=0,parts=[];
  try{while(true){const {value,done}=await reader.read();if(done)break;total+=value.length;if(total>cap){await reader.cancel();throw Error("size");}parts.push(value);}}
  finally{reader.releaseLock();}
  if(declared&&Number(declared)!==total)throw Error("length");
  const out=new Uint8Array(total);let at=0;for(const p of parts){out.set(p,at);at+=p.length;}
  return new TextDecoder("utf-8",{fatal:true}).decode(out);
}
export async function parseReview(text){
  const obj=JSON.parse(text);
  if(!obj||typeof obj!=="object"||Array.isArray(obj)||Object.keys(obj).sort().join(",")!=="body,title"||typeof obj.body!=="string"||typeof obj.title!=="string")throw Error("shape");
  const m=/^FALCON-FAPP-REVIEW\/1\nsha256=([0-9a-f]{64})\npackage_base64=([A-Za-z0-9+/]+={0,2})\n$/.exec(obj.body);
  if(!m||m[2].length>10924)throw Error("format");
  const raw=atob(m[2]);if(btoa(raw)!==m[2])throw Error("base64");
  const meta=validPackage(raw);if(!meta||obj.title!=="FalconOS FAPP review: "+meta.id)throw Error("package");
  const digest=await sha(Uint8Array.from(raw,x=>x.charCodeAt(0)));
  if(digest!==m[1])throw Error("digest");
  return {meta,digest,base64:m[2]};
}
function pairParams(params){
  const id=params.get("id"),pkg=params.get("pkg"),app=params.get("app");
  if(!/^[0-9a-f]{64}$/.test(id||"")||!/^[0-9a-f]{64}$/.test(pkg||"")||!/^[a-z][a-z0-9-]{1,31}$/.test(app||""))return null;
  if(["id","pkg","app"].some(k=>params.getAll(k).length!==1))return null;
  return {id,pkg,app};
}
// HTML form navigations must retain the same-origin Origin header.
// no-referrer can cause browsers to send Origin: null for form POSTs.
const FORM_COOKIE="__Host-falcon-publish-form";
const FORM_TTL=900;
function formMessage(nonce,expires,pair){
  return new TextEncoder().encode(JSON.stringify(["falcon-form-origin-v2",nonce,expires,pair?["/pair",pair.id,pair.pkg,pair.app]:["/code"]]));
}
async function formKey(env){
  return crypto.subtle.importKey("raw",new TextEncoder().encode(env.IP_HASH_SECRET),{name:"HMAC",hash:"SHA-256"},false,["sign","verify"]);
}
async function formPage(env,pair=null){
  const nonce=hex(crypto.getRandomValues(new Uint8Array(32)));
  const expires=Math.floor(Date.now()/1000)+FORM_TTL;
  const mac=hex(await crypto.subtle.sign("HMAC",await formKey(env),formMessage(nonce,expires,pair)));
  return page(env,null,pair,false,{nonce,token:expires+"."+mac});
}
async function validFormSession(request,env,form,pair){
  const cookies=(request.headers.get("cookie")||"").split(";").map(s=>s.trim()).filter(s=>s.startsWith(FORM_COOKIE+"="));
  const nonce=cookies.length===1?cookies[0].slice(FORM_COOKIE.length+1):"";
  const match=/^([0-9]{1,12})\.([0-9a-f]{64})$/.exec(form.get("form_token")||"");
  if(!/^[0-9a-f]{64}$/.test(nonce)||!match||form.getAll("form_token").length!==1)return false;
  const expires=Number(match[1]),now=Math.floor(Date.now()/1000);
  if(!Number.isSafeInteger(expires)||expires<now||expires>now+FORM_TTL)return false;
  const signature=Uint8Array.from(match[2].match(/../g),s=>parseInt(s,16));
  return crypto.subtle.verify("HMAC",await formKey(env),signature,formMessage(nonce,expires,pair));
}
function page(env,code=null,pair=null,approved=false,session=null){
  const key=env.TURNSTILE_SITE_KEY||"";
  if(!/^[A-Za-z0-9_-]{10,100}$/.test(key))return json(503,{error:"not configured"});
  let form=code?'<h2>Single-use code</h2><p>Select and copy this code. Open Codedium F10, press Ctrl+V or type it, then Enter within 10 minutes:</p><pre>'+code+'</pre><p>Do not share it. It authorizes one public review submission, not GitHub access.</p>':'<p>Complete verification to request a one-use code. Then enter it in Codedium. Your package will be public and requires maintainer approval.</p><p>If verification does not load in Falco, open this page in an up-to-date supported browser on another device. Verification remains required; type the resulting code in Codedium F10.</p><noscript><p>JavaScript is required for human verification. Use a supported browser.</p></noscript><form method="post" action="/code"><div class="cf-turnstile" data-sitekey="'+key+'" data-action="publish"></div><p><label><input type="checkbox" name="short" value="1"> 10-character code (FalconOS Build 111 or newer)</label></p><button>Get submission code</button></form><script src="https://challenges.cloudflare.com/turnstile/v0/api.js" async defer></script>';
  if(pair){
    form=approved?'<h2>Device approved</h2><p>Return to CodeDium and press Enter to submit <strong>'+pair.app+'</strong>. No code to type.</p><p>Approval expires in 10 minutes and is single use. Your package is not yet submitted.</p>':'<h2>Approve FalconOS device</h2><p>Application: <strong>'+pair.app+'</strong></p><p>Package SHA-256:</p><pre>'+pair.pkg+'</pre><p>Only approve a QR code displayed on your own computer. This permits one public review request for this exact package, not automatic publication.</p><form method="post" action="/pair"><input type="hidden" name="id" value="'+pair.id+'"><input type="hidden" name="pkg" value="'+pair.pkg+'"><input type="hidden" name="app" value="'+pair.app+'"><div class="cf-turnstile" data-sitekey="'+key+'" data-action="publish"></div><button>Approve this device and application</button></form><script src="https://challenges.cloudflare.com/turnstile/v0/api.js" async defer></script>';
  }
  const cookie=session?{"set-cookie":FORM_COOKIE+"="+session.nonce+"; Path=/; Max-Age="+FORM_TTL+"; Secure; HttpOnly; SameSite=Strict"}:{};
  if(session)form=form.replace(/<form method="post" action="\/(?:code|pair)">/,opening=>opening+'<input type="hidden" name="form_token" value="'+session.token+'">');
  return new Response('<!doctype html><html lang="en"><meta charset="utf-8"><meta name="referrer" content="same-origin"><meta name="viewport" content="width=device-width"><title>FalconOS Publish</title><style>body{font:17px system-ui;max-width:600px;margin:60px auto;padding:20px;color:#172538}button{padding:12px;margin-top:16px}pre{overflow-wrap:anywhere;white-space:pre-wrap;background:#eef2f8;padding:15px}</style><h1>FalconOS application review</h1>'+form+'</html>',{headers:{...HEADERS,...cookie,"referrer-policy":"same-origin","content-type":"text/html; charset=utf-8","content-security-policy":"default-src 'none'; script-src https://challenges.cloudflare.com; frame-src https://challenges.cloudflare.com; style-src 'unsafe-inline'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'"}});
}
async function quota(db,key,limit,day){
  return !!await db.prepare("INSERT INTO quota(k,n,day) VALUES(?1,1,?2) ON CONFLICT(k) DO UPDATE SET n=n+1 WHERE n<?3 RETURNING n").bind(key,day,limit).first();
}
async function handle(request,env,fetcher,trace){
  trace.stage="request";
  const url=new URL(request.url);
  if(url.hostname!==env.PUBLISH_HOST)return json(404,{error:"unknown host"});
  if(!env.DB||!env.GITHUB_TOKEN||!env.TURNSTILE_SECRET||!env.IP_HASH_SECRET)return json(503,{error:"not configured"});
  if(request.method==="GET"&&url.pathname==="/")return formPage(env);
  if(request.method==="GET"&&url.pathname==="/pair"){
    const pair=pairParams(url.searchParams);
    return pair?formPage(env,pair):json(400,{error:"invalid pairing"});
  }
  if(request.method!=="POST")return json(405,{error:"method"});
  const ip=request.headers.get("CF-Connecting-IP");
  if(!ip)return json(403,{error:"missing edge identity"});
  const day=new Date().toISOString().slice(0,10);
  trace.stage="request-identity";
  const iphash=await sha(env.IP_HASH_SECRET+"\0"+ip);
  if(url.pathname==="/code"||url.pathname==="/pair"){
    const origin=request.headers.get("origin"),site=request.headers.get("sec-fetch-site");
    // Never accept explicitly foreign origins. Privacy browsers may omit Origin
    // or send "null"; only a signed, cookie-bound, unexpired form can recover.
    if(url.protocol!=="https:"||(site&&site!=="same-origin"&&site!=="none")||(origin!==null&&origin!=="null"&&origin!==url.origin))return json(403,{error:"origin"});
    if(!/^application\/x-www-form-urlencoded(?:;|$)/i.test(request.headers.get("content-type")||""))return json(415,{error:"type"});
    let form;try{form=new URLSearchParams(await limitedBody(request,4096));}catch{return json(400,{error:"body"});}
    const pair=url.pathname==="/pair"?pairParams(form):null;
    trace.stage="form-session";
    if(origin!==url.origin&&((url.pathname==="/pair"&&!pair)||!await validFormSession(request,env,form,pair)))return json(403,{error:"origin"});
    if(url.pathname==="/pair"&&!pair)return json(400,{error:"invalid pairing"});
    const token=form.get("cf-turnstile-response");
    if(!token||token.length>2048||form.getAll("cf-turnstile-response").length!==1)return json(400,{error:"verification required"});
    trace.stage="verification-quota";
    if(!await quota(env.DB,"code-attempt:"+day+":"+iphash,LIMITS.verificationAttempts,day))return limitResponse("limit","verification-attempts-per-ip",LIMITS.verificationAttempts);
    trace.stage="turnstile-request";
    // Cloudflare's documented JSON transport; manual redirects are supported
    // by older Workers runtimes as well. Never follow redirects with secrets.
    const verified=await fetcher("https://challenges.cloudflare.com/turnstile/v0/siteverify",{method:"POST",redirect:"manual",headers:{"content-type":"application/json","accept":"application/json"},body:JSON.stringify({secret:env.TURNSTILE_SECRET,response:token,remoteip:ip})});
    if(verified.status>=300&&verified.status<400)return json(503,{error:"verification unavailable",stage:"turnstile-response",kind:"unexpected-redirect"});
    if(!verified.ok)return json(503,{error:"verification unavailable",stage:"turnstile-response",kind:"upstream-http",upstream_status:verified.status});
    trace.stage="turnstile-response";
    const check=await verified.json();
    if(check.success!==true){
      const errors=Array.isArray(check["error-codes"])?check["error-codes"]:[];
      if(errors.some(x=>x==="invalid-input-secret"||x==="missing-input-secret"))return json(503,{error:"verification unavailable",stage:"turnstile-response",kind:"verification-configuration"});
      if(errors.includes("internal-error"))return json(503,{error:"verification unavailable",stage:"turnstile-response",kind:"upstream-internal"});
      return json(403,{error:"verification failed"});
    }
    if(check.hostname!==env.PUBLISH_HOST||check.action!=="publish")return json(403,{error:"verification failed"});
    trace.stage="approval-quota";
    if(!await quota(env.DB,"codes:"+day+":"+iphash,LIMITS.approvals,day))return limitResponse("limit","approvals-per-ip",LIMITS.approvals);
    if(!await quota(env.DB,"codes-global:"+day,LIMITS.approvalsGlobal,day))return limitResponse("limit","approvals-global",LIMITS.approvalsGlobal);
    if(pair){
      trace.stage="pairing-write";
      const now=Math.floor(Date.now()/1000);
      const admitted=await env.DB.prepare("INSERT INTO pairings(hash,digest,app,expires,used) VALUES(?1,?2,?3,?4,0) ON CONFLICT(hash) DO NOTHING RETURNING hash").bind(pair.id,pair.pkg,pair.app,now+600).first();
      if(!admitted)return json(409,{error:"pairing already authorized or used; generate a new QR"});
      return page(env,null,pair,true);
    }
    trace.stage="code-write";
    const code=form.get("short")==="1"?shortCode():"fp_"+hex(crypto.getRandomValues(new Uint8Array(16)));
    await env.DB.prepare("INSERT INTO codes(hash,expires) VALUES(?1,?2)").bind(await codeHash(env,code),Math.floor(Date.now()/1000)+600).run();
    return page(env,code);
  }
  if(url.pathname!=="/v1/reviews")return json(404,{error:"route"});
  const auth=request.headers.get("authorization")||"",code=auth.startsWith("Bearer ")?auth.slice(7):"";
  if(!CODE.test(code)&&!SHORT.test(code))return json(401,{error:"one-time code required"});
  if(!/^application\/json(?:;|$)/i.test(request.headers.get("content-type")||""))return json(415,{error:"type"});
  trace.stage="review-quota";
  if(!await quota(env.DB,"review-attempt:"+day+":"+iphash,LIMITS.reviewAttempts,day))return limitResponse("limit","review-attempts-per-ip",LIMITS.reviewAttempts);
  if(SHORT.test(code)&&!await quota(env.DB,"short-attempt-global:"+day,LIMITS.shortAttemptsGlobal,day))return limitResponse("short code attempt limit","short-code-attempts-global",LIMITS.shortAttemptsGlobal);
  let item;try{item=await parseReview(await limitedBody(request,16384));}catch{return json(422,{error:"invalid package"});}
  trace.stage="review-authorization";
  const now=Math.floor(Date.now()/1000),hash=await codeHash(env,code);
  let consumed=await env.DB.prepare("DELETE FROM codes WHERE hash=?1 AND expires>=?2 RETURNING hash").bind(hash,now).first();
  if(!consumed&&CODE.test(code)){
    consumed=await env.DB.prepare("UPDATE pairings SET used=1 WHERE hash=?1 AND digest=?2 AND app=?3 AND used=0 AND expires>=?4 RETURNING hash").bind(hash,item.digest,item.meta.id,now).first();
  }
  if(!consumed)return json(401,{error:"invalid, unapproved, used or expired code"});
  trace.stage="submission-quota";
  if(!await quota(env.DB,"reviews:"+day+":"+iphash,LIMITS.reviews,day))return limitResponse("daily limit","reviews-per-ip",LIMITS.reviews);
  if(!await quota(env.DB,"reviews-global:"+day,LIMITS.reviewsGlobal,day))return limitResponse("daily limit","reviews-global",LIMITS.reviewsGlobal);
  // Unknown upstream outcome stays reserved to avoid duplicate issues.
  trace.stage="submission-reserve";
  const reserved=await env.DB.prepare("INSERT INTO submissions(digest,created) VALUES(?1,?2) ON CONFLICT(digest) DO NOTHING RETURNING digest").bind(item.digest,Math.floor(Date.now()/1000)).first();
  if(!reserved)return json(409,{error:"package already submitted"});
  trace.stage="github-request";
  const response=await fetcher("https://api.github.com/repos/"+REPO+"/issues",{method:"POST",redirect:"manual",headers:{"authorization":"Bearer "+env.GITHUB_TOKEN,"accept":"application/vnd.github+json","content-type":"application/json","user-agent":"FalconOS-Publish-Relay","x-github-api-version":"2022-11-28"},body:JSON.stringify({title:"FalconOS FAPP review: "+item.meta.id,body:"FALCON-FAPP-REVIEW/1\nsha256="+item.digest+"\npackage_base64="+item.base64+"\n"})});
  if(response.status!==201)return json(502,{error:"review service rejected request"});
  trace.stage="github-response";
  const result=await response.json();
  if(!Number.isSafeInteger(result.number)||result.number<1)return json(502,{error:"review response"});
  trace.stage="submission-record";
  await env.DB.prepare("UPDATE submissions SET issue=?2 WHERE digest=?1").bind(item.digest,result.number).run();
  return json(201,{status:"review-created",issue:result.number});
}
function errorKind(error){
  // Only log an allowlisted category, never the exception message, URL,
  // cookies, token, query arguments, IP, package content or secret.
  const m=String(error?.message||"");
  if(/illegal invocation|incorrect this reference/i.test(m))return "runtime-invocation";
  if(/redirect/i.test(m))return "redirect-policy";
  if(/unsupported|invalid.*(option|argument)|not implemented/i.test(m))return "runtime-option";
  if(/no such (table|column)|has no column|on conflict clause does not match/i.test(m))return "database-schema";
  if(/D1_|SQLITE|database is locked|database is busy/i.test(m))return "database-error";
  if(/network|fetch failed|timeout|connection|socket/i.test(m))return "upstream-connection";
  if(error instanceof SyntaxError)return "response-format";
  if(error instanceof TypeError)return "runtime-type-error";
  return "unexpected";
}
export function createWorker(fetcher=(input,init)=>globalThis.fetch(input,init)){return {
  async fetch(request,env){
    const trace={stage:"request"};
    try{return await handle(request,env,fetcher,trace);}
    catch(error){
      const kind=errorKind(error),reference=crypto.randomUUID();
      console.error(JSON.stringify({event:"publish-error",reference,stage:trace.stage,kind}));
      return json(503,{error:"review service unavailable",stage:trace.stage,kind,reference});
    }
  },
  async scheduled(_event,env){if(!env.DB)return;await env.DB.batch([env.DB.prepare("DELETE FROM codes WHERE expires<?1").bind(Math.floor(Date.now()/1000)),env.DB.prepare("DELETE FROM pairings WHERE expires<?1").bind(Math.floor(Date.now()/1000)-86400),env.DB.prepare("DELETE FROM quota WHERE day<?1").bind(new Date(Date.now()-2*86400000).toISOString().slice(0,10))]);}
};}
export default createWorker();
