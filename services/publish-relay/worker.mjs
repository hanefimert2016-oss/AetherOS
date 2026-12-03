/* Fixed review relay: never forwards a caller-selected URL, repository,
 * credential or arbitrary issue body. Submitted packages are never executed. */
const REPO="hanefimert2016-oss/FalconOS-Marketplace";
const CODE=/^fp_[0-9a-f]{32}$/;
const COMMANDS=new Set(["echo","date","uname","uptime","whoami","pwd","ls","help","cal","hwinfo","free","df","clear","doctor","isostudio","storagecenter","themecreator","codedium","update"]);
const HEADERS={"cache-control":"no-store","x-content-type-options":"nosniff","referrer-policy":"no-referrer"};
function json(status,body){return new Response(JSON.stringify(body),{status,headers:{...HEADERS,"content-type":"application/json; charset=utf-8"}});}
function hex(bytes){return [...new Uint8Array(bytes)].map(b=>b.toString(16).padStart(2,"0")).join("");}
async function sha(data){return hex(await crypto.subtle.digest("SHA-256",typeof data==="string"?new TextEncoder().encode(data):data));}
function allowed(line){
  if(!line||line.length>180||/[^\x20-\x7e]|[;|<>$\\\x60&]/.test(line))return false;
  const [cmd,...args]=line.trimEnd().split(/ +/);
  return COMMANDS.has(cmd)&&(cmd==="echo"||cmd==="update"&&(args.length===0||args.length===1&&args[0]==="status")||args.length===0);
}
function field(s,n){return s.length>0&&s.length<n&&!/[|<>&$]/.test(s);}
export function validPackage(s){
  if(typeof s!=="string"||s.length<70||s.length>4095||/[^\x20-\x7e\n]/.test(s)||!s.endsWith("\n"))return null;
  const l=s.split("\n");
  if(l[0]!=="FAPP/1"||!/^id=[a-z][a-z0-9-]{1,31}$/.test(l[1])||!/^name=.{1,40}$/.test(l[2])||!/^version=.{1,24}$/.test(l[3])||!/^summary=.{1,75}$/.test(l[4])||l[5]!=="")return null;
  const v=l[3].slice(8);
  if(!/^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(?:-[a-z0-9-]+(?:\.[a-z0-9-]+)*)?$/.test(v))return null;
  const [main,pre]=v.split(/-(.*)/s);
  if(main.split(".").some(x=>Number(x)>4294967295)||pre&&pre.split(".").some(x=>/^0\d+$/.test(x)))return null;
  let title=0,desc=0,buttons=0,commands=0;
  for(const line of l.slice(6,-1)){
    if(line.length>182)return null;
    if(line.startsWith("#ui:")){
      if(line.startsWith("#ui:title=")){if(title++||!field(line.slice(10),70))return null;}
      else if(line.startsWith("#ui:text=")){if(desc++||!field(line.slice(9),164))return null;}
      else if(line.startsWith("#ui:button=")){const i=line.indexOf("|",11);if(++buttons>4||i<0||!field(line.slice(11,i),30)||!allowed(line.slice(i+1)))return null;}
      else return null;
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
  if(!m||m[2].length>5460)throw Error("format");
  const raw=atob(m[2]);if(btoa(raw)!==m[2])throw Error("base64");
  const meta=validPackage(raw);if(!meta||obj.title!=="FalconOS FAPP review: "+meta.id)throw Error("package");
  const digest=await sha(Uint8Array.from(raw,x=>x.charCodeAt(0)));
  if(digest!==m[1])throw Error("digest");
  return {meta,digest,base64:m[2]};
}
function page(env,code=null){
  const key=env.TURNSTILE_SITE_KEY||"";
  if(!/^[A-Za-z0-9_-]{10,100}$/.test(key))return json(503,{error:"not configured"});
  const form=code?'<h2>Single-use code</h2><p>Enter this in Codedium F10 within 10 minutes:</p><pre>'+code+'</pre><p>Do not share it. It authorizes one public review submission, not GitHub access.</p>':'<p>Complete verification to request a one-use code. Then enter it in Codedium. Your package will be public and requires maintainer approval.</p><form method="post" action="/code"><div class="cf-turnstile" data-sitekey="'+key+'" data-action="publish"></div><button>Get submission code</button></form><script src="https://challenges.cloudflare.com/turnstile/v0/api.js" async defer></script>';
  return new Response('<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>FalconOS Publish</title><style>body{font:17px system-ui;max-width:600px;margin:60px auto;padding:20px;color:#172538}button{padding:12px;margin-top:16px}pre{overflow-wrap:anywhere;white-space:pre-wrap;background:#eef2f8;padding:15px}</style><h1>FalconOS application review</h1>'+form+'</html>',{headers:{...HEADERS,"referrer-policy":"same-origin","content-type":"text/html; charset=utf-8","content-security-policy":"default-src 'none'; script-src https://challenges.cloudflare.com; frame-src https://challenges.cloudflare.com; style-src 'unsafe-inline'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'"}});
}
// D1 writes use the mutation result, not a returned row. A single guarded
// SQL statement keeps quota, replay prevention and deduplication atomic.
async function changed(stmt){
  const r=await stmt.run();
  if(r?.success!==true||!Number.isSafeInteger(r?.meta?.changes)||r.meta.changes<0||r.meta.changes>1)throw Error("mutation-result");
  return r.meta.changes===1;
}
async function quota(db,key,limit,day){
  return changed(db.prepare("INSERT INTO quota(k,n,day) VALUES(?,1,?) ON CONFLICT(k) DO UPDATE SET n=quota.n+1 WHERE quota.n<?").bind(key,day,limit));
}
async function step(label,fn){
  try{return await fn();}
  catch(e){
    // Never log raw upstream responses, secrets, challenge tokens or IPs.
    const kind=e instanceof TypeError?"type":e instanceof Error?"operation":"unknown";
    console.error("falconos-publish",label,kind);
    const err=new Error("service-stage");err.stage=label;throw err;
  }
}
// Use the documented Workers FormData Siteverify transport. Never follow
// redirects with a secret, and never accept a failed/mismatched challenge.
const VERIFY_CODES=new Set(["missing-input-secret","invalid-input-secret","missing-input-response","invalid-input-response","bad-request","timeout-or-duplicate","internal-error"]);
async function verifyTurnstile(env,fetcher,token,ip){
  const secret=typeof env.TURNSTILE_SECRET==="string"?env.TURNSTILE_SECRET.trim():"";
  if(!secret)return {failure:"turnstile-config",status:503};
  const data=new FormData();
  data.append("secret",secret);
  data.append("response",token);
  data.append("remoteip",ip);
  let response;
  try{
    response=await fetcher("https://challenges.cloudflare.com/turnstile/v0/siteverify",{method:"POST",body:data,redirect:"manual"});
  }catch(e){
    console.error("falconos-publish","siteverify-fetch",e instanceof TypeError?"type":"operation");
    return {failure:"turnstile-network",status:503};
  }
  const upstream=response.status;
  if(upstream>=300&&upstream<400)return {failure:"turnstile-redirect",status:503,upstream};
  let check;
  try{check=await response.json();}catch{return {failure:"turnstile-response",status:503,upstream};}
  if(!check||typeof check.success!=="boolean")return {failure:"turnstile-response",status:503,upstream};
  const codes=Array.isArray(check["error-codes"])?check["error-codes"].filter(x=>VERIFY_CODES.has(x)).slice(0,7):[];
  if(codes.includes("invalid-input-secret")||codes.includes("missing-input-secret"))return {failure:"turnstile-config",status:503,upstream,codes};
  if(codes.includes("internal-error")||codes.includes("bad-request"))return {failure:"turnstile-upstream",status:503,upstream,codes};
  if(!check.success){
    if(!response.ok&&!codes.includes("invalid-input-response")&&!codes.includes("timeout-or-duplicate")&&!codes.includes("missing-input-response"))return {failure:"turnstile-upstream",status:503,upstream,codes};
    return {failure:"verification failed",status:403,codes};
  }
  if(!response.ok)return {failure:"turnstile-upstream",status:503,upstream,codes};
  if(check.hostname!==env.PUBLISH_HOST||check.action!=="publish")return {failure:"verification failed",status:403,codes:[]};
  return {verified:true};
}
async function handle(request,env,fetcher){
  const url=new URL(request.url);
  if(url.hostname!==env.PUBLISH_HOST)return json(404,{error:"unknown host"});
  if(request.method==="GET"&&url.pathname==="/healthz"){
    const configured=!!(env.DB&&env.GITHUB_TOKEN&&env.TURNSTILE_SECRET&&env.IP_HASH_SECRET&&/^[A-Za-z0-9_-]{10,100}$/.test(env.TURNSTILE_SITE_KEY||""));
    if(!configured)return json(503,{status:"setup-required"});
    const r=await env.DB.prepare("SELECT count(*) AS n FROM sqlite_master WHERE type='table' AND name IN ('codes','quota','submissions')").first();
    return r?.n===3?json(200,{status:"ready",revision:"siteverify-form-v3"}):json(503,{status:"database-unavailable"});
  }
  if(!env.DB||!env.GITHUB_TOKEN||!env.TURNSTILE_SECRET||!env.IP_HASH_SECRET)return json(503,{error:"not configured"});
  if(request.method==="GET"&&url.pathname==="/")return page(env);
  if(request.method!=="POST")return json(405,{error:"method"});
  const ip=request.headers.get("CF-Connecting-IP");
  if(!ip)return json(403,{error:"missing edge identity"});
  const day=new Date().toISOString().slice(0,10);
  const iphash=await sha(env.IP_HASH_SECRET+"\0"+ip);
  if(url.pathname==="/code"){
    // HTML uses Referrer-Policy: same-origin so native form POST retains Origin.
    // Reject missing, opaque and foreign origins; never waive this check.
    if(request.headers.get("origin")!==url.origin)return json(403,{error:"origin"});
    if(!/^application\/x-www-form-urlencoded(?:;|$)/i.test(request.headers.get("content-type")||""))return json(415,{error:"type"});
    let form;try{form=new URLSearchParams(await limitedBody(request,4096));}catch{return json(400,{error:"body"});}
    const token=form.get("cf-turnstile-response");
    if(!token||token.length>2048||form.getAll("cf-turnstile-response").length!==1)return json(400,{error:"verification required"});
    if(!await step("code-quota",()=>quota(env.DB,"code-attempt:"+day+":"+iphash,12,day)))return json(429,{error:"limit"});
    const check=await verifyTurnstile(env,fetcher,token,ip);
    if(!check.verified){
      if(check.status===403)return json(403,{error:"verification failed",codes:check.codes||[]});
      const detail={error:"review service unavailable",stage:check.failure};
      if(Number.isInteger(check.upstream))detail.upstream=check.upstream;
      if(check.codes?.length)detail.codes=check.codes;
      console.error("falconos-publish",JSON.stringify(detail));
      return json(503,detail);
    }
    if(!await step("issue-quota",()=>quota(env.DB,"codes:"+day+":"+iphash,3,day))||!await step("issue-quota",()=>quota(env.DB,"codes-global:"+day,100,day)))return json(429,{error:"limit"});
    const code="fp_"+hex(crypto.getRandomValues(new Uint8Array(16)));
    const hash=await sha(code);
    if(!await step("store-code",()=>changed(env.DB.prepare("INSERT INTO codes(hash,expires) VALUES(?,?)").bind(hash,Math.floor(Date.now()/1000)+600))))return json(503,{error:"code storage unavailable"});
    return page(env,code);
  }
  if(url.pathname!=="/v1/reviews")return json(404,{error:"route"});
  const auth=request.headers.get("authorization")||"",code=auth.startsWith("Bearer ")?auth.slice(7):"";
  if(!CODE.test(code))return json(401,{error:"one-time code required"});
  if(!/^application\/json(?:;|$)/i.test(request.headers.get("content-type")||""))return json(415,{error:"type"});
  if(!await quota(env.DB,"review-attempt:"+day+":"+iphash,12,day))return json(429,{error:"limit"});
  let item;try{item=await parseReview(await limitedBody(request,8192));}catch{return json(422,{error:"invalid package"});}
  const codeHash=await sha(code);
  const consumed=await step("consume-code",()=>changed(env.DB.prepare("DELETE FROM codes WHERE hash=? AND expires>=?").bind(codeHash,Math.floor(Date.now()/1000))));
  if(!consumed)return json(401,{error:"invalid or expired code"});
  if(!await quota(env.DB,"reviews:"+day+":"+iphash,3,day)||!await quota(env.DB,"reviews-global:"+day,30,day))return json(429,{error:"daily limit"});
  // Unknown upstream outcome stays reserved to avoid duplicate issues.
  const reserved=await step("reserve-review",()=>changed(env.DB.prepare("INSERT INTO submissions(digest,created) VALUES(?,?) ON CONFLICT(digest) DO NOTHING").bind(item.digest,Math.floor(Date.now()/1000))));
  if(!reserved)return json(409,{error:"package already submitted"});
  const response=await fetcher("https://api.github.com/repos/"+REPO+"/issues",{method:"POST",redirect:"error",headers:{"authorization":"Bearer "+env.GITHUB_TOKEN,"accept":"application/vnd.github+json","content-type":"application/json","user-agent":"FalconOS-Publish-Relay","x-github-api-version":"2022-11-28"},body:JSON.stringify({title:"FalconOS FAPP review: "+item.meta.id,body:"FALCON-FAPP-REVIEW/1\nsha256="+item.digest+"\npackage_base64="+item.base64+"\n"})});
  if(response.status!==201)return json(502,{error:"review service rejected request"});
  const result=await response.json();
  if(!Number.isSafeInteger(result.number)||result.number<1)return json(502,{error:"review response"});
  await env.DB.prepare("UPDATE submissions SET issue=?2 WHERE digest=?1").bind(item.digest,result.number).run();
  return json(201,{status:"review-created",issue:result.number});
}
export function createWorker(fetcher=(input,init)=>globalThis.fetch(input,init)){return {
  async fetch(request,env){try{return await handle(request,env,fetcher);}catch(e){const stage=["code-quota","turnstile-verify","issue-quota","store-code","consume-code","reserve-review"].includes(e?.stage)?e.stage:"request";return json(503,{error:"review service unavailable",stage});}},
  async scheduled(_event,env){if(!env.DB)return;await env.DB.batch([env.DB.prepare("DELETE FROM codes WHERE expires<?1").bind(Math.floor(Date.now()/1000)),env.DB.prepare("DELETE FROM quota WHERE day<?1").bind(new Date(Date.now()-2*86400000).toISOString().slice(0,10))]);}
};}
export default createWorker();
