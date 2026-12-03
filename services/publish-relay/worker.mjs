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
  if(code!==null&&!CODE.test(code))return json(503,{error:"invalid code"});
  const nonce=hex(crypto.getRandomValues(new Uint8Array(16)));
  const step=code?2:1;
  const content=code?
    '<div class="eyebrow success"><span class="dot"></span> Verification complete</div><h1>Your submission code.</h1><p class="lead">Use this code in Codedium Studio to send your application for review. It expires in 10 minutes and can be used only once.</p><div class="codebox"><label for="submission">ONE-TIME CODE</label><input id="submission" readonly spellcheck="false" autocomplete="off" value="'+code+'" aria-label="One-time submission code"><button type="button" id="copy" class="primary">Copy code <span aria-hidden="true">↗</span></button><div id="copy-status" role="status"></div></div><p class="quiet">Keep this code private. It grants one review submission, not access to GitHub.</p><a class="secondary" href="/">Create another code</a>':
    '<div class="eyebrow"><span class="dot"></span> Developer portal</div><h1>Build it.<br>Share it.</h1><p class="lead">Submit your FalconOS application to the Marketplace. No GitHub account or personal access token required.</p><form method="post" action="/code"><div class="verify"><div class="small">SECURITY VERIFICATION</div><div class="cf-turnstile" data-sitekey="'+key+'" data-action="publish" data-theme="auto" data-size="flexible"></div></div><button class="primary" type="submit">Get submission code <span aria-hidden="true">→</span></button></form><p class="quiet">Submitted application source is public and reviewed before publication.</p><script src="https://challenges.cloudflare.com/turnstile/v0/api.js" async defer></script>';
  const script=code?'<script nonce="'+nonce+'">document.getElementById("copy").addEventListener("click",async()=>{const input=document.getElementById("submission"),status=document.getElementById("copy-status");try{await navigator.clipboard.writeText(input.value);status.textContent="Code copied."}catch{input.focus();input.select();input.setSelectionRange(0,input.value.length);status.textContent="Code selected. Copy it using your device."}})</script>':'';
  const css=':root{color-scheme:light dark;--bg:#f2f5fa;--card:#fff;--text:#17243b;--muted:#56657c;--line:#dce4ee;--blue:#1859d5;--soft:#eaf1ff;--green:#127153;--shadow:0 24px 70px #263e641a}*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:16px/1.55 system-ui,-apple-system,BlinkMacSystemFont,"Segoe UI",sans-serif}a{color:inherit}header{max-width:1040px;margin:auto;padding:24px 24px 0;display:flex;align-items:center;justify-content:space-between;gap:16px}.brand{display:flex;align-items:center;gap:12px;text-decoration:none;font-weight:750;letter-spacing:-.02em}.logo{height:40px;width:40px;display:grid;place-items:center;border-radius:12px;background:#1859d5;color:white;font-size:23px;font-weight:800}.brand small{display:block;font-size:11px;letter-spacing:.13em;color:var(--muted);text-transform:uppercase;font-weight:650}.nav{font-size:13px;color:var(--muted);text-decoration:none}.shell{max-width:1040px;margin:42px auto;padding:0 24px;display:grid;grid-template-columns:minmax(0,1.15fr) minmax(0,.85fr);gap:24px;align-items:start}.card{background:var(--card);border:1px solid var(--line);border-radius:24px;padding:38px;box-shadow:var(--shadow)}.eyebrow{font-size:12px;text-transform:uppercase;letter-spacing:.14em;color:var(--blue);font-weight:750;display:flex;align-items:center;gap:9px}.dot{width:8px;height:8px;border-radius:50%;background:currentColor}.success{color:var(--green)}h1{font-size:clamp(38px,6vw,62px);line-height:1.02;letter-spacing:-.05em;margin:22px 0 16px}p{margin:0 0 18px}.lead{font-size:17px;color:var(--muted);max-width:36ch}.verify,.codebox{margin:28px 0 16px;padding:16px;border:1px solid var(--line);border-radius:14px;background:var(--bg)}.small,label{display:block;font-size:11px;font-weight:750;letter-spacing:.1em;color:var(--muted);margin-bottom:12px}.cf-turnstile{width:100%;min-height:65px}.primary{display:flex;justify-content:space-between;align-items:center;width:100%;border:0;background:#1859d5;color:#fff;border-radius:12px;padding:15px 18px;font:inherit;font-weight:700;cursor:pointer}.primary:hover{background:#1248b0}.primary:focus-visible,a:focus-visible,input:focus-visible{outline:3px solid #6eabff;outline-offset:4px}.quiet{font-size:13px;color:var(--muted);margin-top:18px;margin-bottom:0}.side{padding:29px;border:1px solid var(--line);border-radius:22px;background:var(--card)}.side h2{font-size:20px;letter-spacing:-.025em;margin:0 0 20px}.steps{list-style:none;margin:0;padding:0}.steps li{display:flex;gap:14px;padding:15px 0;border-top:1px solid var(--line)}.number{width:28px;height:28px;flex:none;display:grid;place-items:center;background:var(--bg);color:var(--muted);border-radius:50%;font-size:12px;font-weight:750}.active .number{background:var(--soft);color:var(--blue)}.steps strong{font-size:14px;display:block}.steps p{font-size:13px;color:var(--muted);margin:3px 0 0}.note{background:var(--bg);border:1px solid var(--line);padding:16px;border-radius:12px;margin-top:20px;font-size:13px;color:var(--muted)}kbd{border:1px solid var(--line);background:var(--card);padding:2px 7px;border-radius:6px;font-family:inherit;font-weight:700;color:var(--text)}input{width:100%;font:15px/1.5 ui-monospace,SFMono-Regular,Consolas,monospace;color:var(--text);background:var(--card);border:1px solid var(--line);border-radius:9px;padding:14px 10px;margin-bottom:12px}#copy-status{font-size:12px;color:var(--green);margin-top:8px;min-height:18px}.secondary{display:inline-block;margin-top:20px;color:var(--blue);font-size:14px;font-weight:650}footer{max-width:1040px;margin:0 auto;padding:0 24px 32px;color:var(--muted);font-size:12px;display:flex;justify-content:space-between;gap:12px;flex-wrap:wrap}@media(max-width:730px){header{padding:20px 18px 0}.shell{grid-template-columns:1fr;margin:26px auto;padding:0 16px;gap:16px}.card{padding:25px;border-radius:20px}.side{padding:22px}h1{font-size:44px}.lead{font-size:16px}.verify{padding:12px}.nav{font-size:12px}}@media(prefers-color-scheme:dark){:root{--bg:#111827;--card:#192233;--text:#eef4ff;--muted:#b3bfd1;--line:#334258;--blue:#a2c2ff;--soft:#20395f;--green:#8de3bd;--shadow:0 24px 60px #0002}}';
  const html='<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>FalconOS Publish</title><style>'+css+'</style></head><body><header><a class="brand" href="/"><span class="logo">F</span><span>FalconOS<small>Publish</small></span></a><a class="nav" href="https://falconos.tech/">FalconOS website ↗</a></header><main class="shell"><section class="card">'+content+'</section><aside class="side"><h2>From code to Marketplace</h2><ol class="steps"><li class="'+(step===1?'active':'')+'"><span class="number">01</span><div><strong>Verify your request</strong><p>Complete the security check in your browser.</p></div></li><li class="'+(step===2?'active':'')+'"><span class="number">02</span><div><strong>Submit from Codedium</strong><p>Open your project, press <kbd>F10</kbd> and enter the one-time code.</p></div></li><li><span class="number">03</span><div><strong>Review and publish</strong><p>The Marketplace team reviews your public application source. Only approved apps are published.</p></div></li></ol><div class="note">Secure by design · GitHub credentials stay on the server. Codes are single-use and short-lived.</div></aside></main><footer><span>FalconOS Developer Platform</span><span>Powered by Cloudflare Turnstile</span></footer>'+script+'</body></html>';
  return new Response(html,{headers:{...HEADERS,"referrer-policy":"same-origin","content-type":"text/html; charset=utf-8","content-security-policy":"default-src 'none'; script-src https://challenges.cloudflare.com 'nonce-"+nonce+"'; frame-src https://challenges.cloudflare.com; style-src 'unsafe-inline'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'"}});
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
    return r?.n===3?json(200,{status:"ready",revision:"publish-review-v5"}):json(503,{status:"database-unavailable"});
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
  // Do not release reservations on a timeout or an ambiguous upstream
  // response: GitHub might have created the issue. Explicit API rejection
  // is retryable with a fresh, single-use code.
  let response;
  const secret=typeof env.GITHUB_TOKEN==="string"?env.GITHUB_TOKEN.trim():"";
  if(!secret){
    await step("release-review",()=>changed(env.DB.prepare("DELETE FROM submissions WHERE digest=? AND issue IS NULL").bind(item.digest)));
    return json(502,{error:"review service rejected request",stage:"github-credential"});
  }
  try{
    response=await fetcher("https://api.github.com/repos/"+REPO+"/issues",{
      method:"POST",redirect:"manual",
      headers:{"authorization":"Bearer "+secret,"accept":"application/vnd.github+json","content-type":"application/json","user-agent":"FalconOS-Publish-Relay","x-github-api-version":"2022-11-28"},
      body:JSON.stringify({title:"FalconOS FAPP review: "+item.meta.id,body:"FALCON-FAPP-REVIEW/1\nsha256="+item.digest+"\npackage_base64="+item.base64+"\n"})
    });
  }catch{
    console.error("falconos-publish","github-transport");
    return json(503,{error:"review service unavailable",stage:"github-transport"});
  }
  if(response.status!==201){
    const upstream=response.status;
    // A known rejecting status from the fixed HTTPS endpoint is definite.
    // Keep unknown, redirect and 5xx reservations for manual reconciliation.
    if([400,401,403,404,405,410,415,422,429].includes(upstream)){
      await step("release-review",()=>changed(env.DB.prepare("DELETE FROM submissions WHERE digest=? AND issue IS NULL").bind(item.digest)));
    }
    const stage=upstream===401?"github-credential":[403,404,410].includes(upstream)?"github-permission":upstream===429?"github-rate-limit":"github-response";
    console.error("falconos-publish",stage,upstream);
    return json(502,{error:"review service rejected request",stage,upstream});
  }
  let result;
  try{result=await response.json();}catch{return json(502,{error:"review response",stage:"github-json"});}
  if(!Number.isSafeInteger(result.number)||result.number<1)return json(502,{error:"review response",stage:"github-json"});
  if(!await step("record-review",()=>changed(env.DB.prepare("UPDATE submissions SET issue=? WHERE digest=? AND issue IS NULL").bind(result.number,item.digest))))return json(503,{error:"review record unavailable",stage:"record-review"});

  return json(201,{status:"review-created",issue:result.number});
}
export function createWorker(fetcher=(input,init)=>globalThis.fetch(input,init)){return {
  async fetch(request,env){try{return await handle(request,env,fetcher);}catch(e){const stage=["code-quota","turnstile-verify","issue-quota","store-code","consume-code","reserve-review","release-review","record-review"].includes(e?.stage)?e.stage:"request";return json(503,{error:"review service unavailable",stage});}},
  async scheduled(_event,env){if(!env.DB)return;await env.DB.batch([env.DB.prepare("DELETE FROM codes WHERE expires<?1").bind(Math.floor(Date.now()/1000)),env.DB.prepare("DELETE FROM quota WHERE day<?1").bind(new Date(Date.now()-2*86400000).toISOString().slice(0,10))]);}
};}
export default createWorker();
