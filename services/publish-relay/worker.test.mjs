import test from "node:test";
import assert from "node:assert/strict";
import {webcrypto} from "node:crypto";
import {validPackage,parseReview,createWorker} from "./worker.mjs";
if(!globalThis.crypto)globalThis.crypto=webcrypto;
const pkg="FAPP/1\nid=demo-app\nname=Demo App\nversion=1.0.0\nsummary=Fixture for review\n\necho hello\n";
async function payload(s=pkg){const digest=Buffer.from(await crypto.subtle.digest("SHA-256",new TextEncoder().encode(s))).toString("hex");return JSON.stringify({title:"FalconOS FAPP review: demo-app",body:"FALCON-FAPP-REVIEW/1\nsha256="+digest+"\npackage_base64="+Buffer.from(s).toString("base64")+"\n"});}
test("strict FAPP validation and canonical digest",async()=>{
 assert.equal(validPackage(pkg).id,"demo-app");
 assert.equal(validPackage(pkg.replace("echo hello","update install")),null);
 assert.equal(validPackage(pkg.replace("echo hello","echo hi; uname")),null);
 assert.equal(validPackage(pkg.replace("echo hello","#ui:button=Unsafe|update install\nuname")),null);
 assert.equal((await parseReview(await payload())).meta.id,"demo-app");
 await assert.rejects(parseReview(await payload(pkg.replace("echo hello","update install"))));
 const p=JSON.parse(await payload());p.body=p.body.replace(/sha256=./,"sha256=z");await assert.rejects(parseReview(JSON.stringify(p)));
});
test("unconfigured or arbitrary routes never call GitHub",async()=>{
 let calls=0;const w=createWorker(async()=>{calls++;throw Error("unexpected");});
 const req=new Request("https://publish.falconos.tech/v1/reviews",{method:"POST",body:"{}"});
 assert.equal((await w.fetch(req,{PUBLISH_HOST:"publish.falconos.tech"})).status,503);
 const env={PUBLISH_HOST:"publish.falconos.tech",DB:{},GITHUB_TOKEN:"fixture",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"fixture"};
 assert.equal((await w.fetch(new Request("https://publish.falconos.tech/arbitrary",{method:"POST",headers:{"CF-Connecting-IP":"192.0.2.1"}}),env)).status,404);
 assert.equal((await w.fetch(new Request("https://publish.falconos.tech/v1/reviews",{method:"POST",headers:{"CF-Connecting-IP":"192.0.2.1","authorization":"Bearer github_pat_not_allowed"},body:"{}"}),env)).status,401);
 assert.equal(calls,0);
});
test("single-use relay only sends server token to fixed repository",async()=>{
 let consumed=false,reserved=false,calls=0;
 const DB={prepare(sql){return {bind(){return {async first(){if(sql.startsWith("DELETE FROM codes")){if(consumed)return null;consumed=true;return {hash:"fixture"};}if(sql.startsWith("UPDATE pairings"))return null;if(sql.startsWith("INSERT INTO submissions")){if(reserved)return null;reserved=true;return {digest:"fixture"};}return {n:1};},async run(){return {};}};}};}};
 const env={PUBLISH_HOST:"publish.falconos.tech",DB,GITHUB_TOKEN:"SERVER_ONLY",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"fixture"};
 const w=createWorker(async(url,options)=>{calls++;assert.equal(url,"https://api.github.com/repos/hanefimert2016-oss/FalconOS-Marketplace/issues");assert.equal(options.redirect,"manual");assert.equal(options.headers.authorization,"Bearer SERVER_ONLY");assert(!options.body.includes("fp_012345"));return new Response('{"number":12}',{status:201});});
 const make=async()=>new Request("https://publish.falconos.tech/v1/reviews",{method:"POST",headers:{"CF-Connecting-IP":"192.0.2.1","authorization":"Bearer fp_0123456789abcdef0123456789abcdef","content-type":"application/json"},body:await payload()});
 assert.equal((await w.fetch(await make(),env)).status,201);
 assert.equal((await w.fetch(await make(),env)).status,401);assert.equal(calls,1);
});

test("CodeDium SDK 1.1 bounded commands and 12 GUI actions",()=>{
 const body="let total 0\nrepeat 32 add total 1\nwhen @total ge 32 show @total\nlspci\nbatteryinfo\n";
 const extended=pkg.replace("echo hello\n",Array.from({length:12},(_,i)=>"#ui:button=Button "+i+"|add total 1\n").join("")+body);
 assert.equal(validPackage(extended).id,"demo-app");
 for(const bad of ["repeat 65 add total 1","repeat 2 reboot","when 1 eq 1 update install","let total 2147483648","let x @","show @total; reboot","lspci -v","let _bad 1","vars extra"]){
   assert.equal(validPackage(pkg.replace("echo hello",bad)),null,bad);
 }
 assert.equal(validPackage(extended.replace(body,"#ui:button=Extra|show @total\n"+body)),null);
});

test("CodeDium SDK 1.2 extended numeric grammar",()=>{
 const valid=["min x 1","max x @y","clamp x -5 5","abs x","neg x","inc x","dec x","swap x y","unsetvar x","repeat 64 inc x","when @x ge 1 clamp x 0 9","when 1 eq 1 unsetvar x"];
 for(const line of valid)assert.equal(validPackage(pkg.replace("echo hello",line)).id,"demo-app",line);
 for(const line of ["abs x 1","swap x @y","clamp x 0","repeat 65 inc x","repeat 2 unsetvar x","when 1 eq 1 unsetvar x;reboot"]){
   assert.equal(validPackage(pkg.replace("echo hello",line)),null,line);
 }
});

test("SDK 1.3 declarative GUI policy",()=>{
 const body="let count 25\n#ui:theme=midnight\n#ui:accent=teal\n#ui:layout=grid\n#ui:badge=LOCAL\n#ui:card=Count|@count\n#ui:progress=Goal|@count|100\n#ui:note=Local data only\n#ui:button=Add|inc count";
 assert.equal(validPackage(pkg.replace("echo hello",body)).id,"demo-app");
 for(const bad of ["#ui:theme=light","#ui:progress=Bad|1|0","#ui:card=Bad|@Invalid","#ui:note=<bad>","#ui:card=x|1|2","#ui:accent=custom"]){
   assert.equal(validPackage(pkg.replace("echo hello",body+"\n"+bad)),null,bad);
 }
 assert.equal(validPackage(pkg.replace("echo hello",body+("\n#ui:card=Extra|1").repeat(6))),null);
});

test("SDK 1.4 literal input, clipped canvas and 8 KiB limit",()=>{
 const body="echo ready\n#ui:input=Name|name\n#ui:canvas=Logo\n#ui:rect=0|0|500|500|#abcdef\n#ui:line=0|0|1000|1000|#ffffff\n#ui:circle=500|500|200|#000000\n#ui:button=Show|showtext name\ntextlen name count";
 const good=pkg.replace("echo hello",body);assert.equal(validPackage(good).id,"demo-app");
 for(const bad of ["#ui:input=Same|name","#ui:canvas=Second","#ui:rect=900|0|200|20|#ffffff","#ui:circle=10|10|20|#ffffff","#ui:line=0|0|1000|1000|bad","repeat 2 showtext name"]){
   assert.equal(validPackage(good+bad+"\n"),null,bad);
 }
 let long=good;while(long.length<7900)long+="# "+"a".repeat(60)+"\n";
 assert.equal(validPackage(long).id,"demo-app");while(long.length<=8191)long+="# x\n";assert.equal(validPackage(long),null);
});

test("publish explains supported-browser fallback without removing verification",async()=>{
 const env={PUBLISH_HOST:"publish.falconos.tech",DB:{},GITHUB_TOKEN:"fixture",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"fixture",TURNSTILE_SITE_KEY:"fixture_site_key"};
 const w=createWorker(async()=>{throw Error("unexpected");});
 const page=await w.fetch(new Request("https://publish.falconos.tech/"),env);
 assert.equal(page.status,200);const body=await page.text();
 assert(body.includes("up-to-date supported browser"));assert(body.includes("cf-turnstile"));assert(body.includes("https://challenges.cloudflare.com/turnstile/v0/api.js"));
 const rejected=await w.fetch(new Request("https://publish.falconos.tech/code",{method:"POST",headers:{"origin":"https://publish.falconos.tech","content-type":"application/x-www-form-urlencoded","CF-Connecting-IP":"192.0.2.1"},body:"no-token=1"}),env);
 assert.equal(rejected.status,400);
});


test("short code requires genuine server verification, expires, and is single-use",async()=>{
 const codes=new Map(),quotas=new Map();let reviews=0,verified=false;
 const DB={prepare(sql){return {bind(...args){return {
   async first(){
     if(sql.startsWith("INSERT INTO quota")){const [key,day,limit]=args;const n=quotas.get(key)||0;if(n>=limit)return null;quotas.set(key,n+1);return {n:n+1};}
     if(sql.startsWith("DELETE FROM codes")){const [hash,now]=args;if(!codes.has(hash)||codes.get(hash)<now)return null;codes.delete(hash);return {hash};}
     if(sql.startsWith("INSERT INTO submissions"))return {digest:args[0]};
     throw Error("unexpected SQL");
   },
   async run(){if(sql.startsWith("INSERT INTO codes"))codes.set(args[0],args[1]);return {};}
 };}};}};
 const env={PUBLISH_HOST:"publish.falconos.tech",DB,GITHUB_TOKEN:"SERVER_ONLY",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"test-private-salt",TURNSTILE_SITE_KEY:"fixture_site_key"};
 const w=createWorker(async(url,options)=>{
   if(url.endsWith("/siteverify"))return Response.json({success:verified,hostname:"publish.falconos.tech",action:"publish"});
   reviews++;assert.equal(options.headers.authorization,"Bearer SERVER_ONLY");return new Response('{"number":12}',{status:201});
 });
 const issue=()=>new Request("https://publish.falconos.tech/code",{method:"POST",headers:{origin:"https://publish.falconos.tech","content-type":"application/x-www-form-urlencoded","CF-Connecting-IP":"192.0.2.1"},body:"cf-turnstile-response=fixture&short=1"});
 assert.equal((await w.fetch(issue(),env)).status,403);assert.equal(codes.size,0);
 verified=true;const page=await w.fetch(issue(),env);assert.equal(page.status,200);
 const code=/<pre>([1-9a-hjkmnp-z]{10})<\/pre>/.exec(await page.text())[1];
 assert.equal(codes.size,1);assert.notEqual([...codes.keys()][0],code);
 const make=async(token)=>new Request("https://publish.falconos.tech/v1/reviews",{method:"POST",headers:{"CF-Connecting-IP":"192.0.2.2",authorization:"Bearer "+token,"content-type":"application/json"},body:await payload()});
 assert.equal((await w.fetch(await make(code),env)).status,201);
 assert.equal((await w.fetch(await make(code),env)).status,401);assert.equal(reviews,1);
 const another=/<pre>([1-9a-hjkmnp-z]{10})<\/pre>/.exec(await(await w.fetch(issue(),env)).text())[1];
 for(const key of codes.keys())codes.set(key,0);
 assert.equal((await w.fetch(await make(another),env)).status,401);assert.equal(reviews,1);
 const day=new Date().toISOString().slice(0,10);quotas.set("short-attempt-global:"+day,10000);
 assert.equal((await w.fetch(await make(another),env)).status,429);assert.equal(reviews,1);
});


test("QR device approval binds a private verifier to exactly one package",async()=>{
 const pairs=new Map();let verified=false,upstream=0;
 const DB={prepare(sql){return {bind(...args){return {
   async first(){
     if(sql.startsWith("INSERT INTO quota"))return {n:1};
     if(sql.startsWith("DELETE FROM codes"))return null;
     if(sql.startsWith("INSERT INTO pairings")){const [id,digest,app,expires]=args;if(pairs.has(id))return null;pairs.set(id,{digest,app,expires,used:false});return {hash:id};}
     if(sql.startsWith("UPDATE pairings")){const [id,digest,app,now]=args,p=pairs.get(id);if(!p||p.used||p.expires<now||p.digest!==digest||p.app!==app)return null;p.used=true;return {hash:id};}
     if(sql.startsWith("INSERT INTO submissions"))return {digest:args[0]};
     throw Error("unexpected SQL "+sql);
   },async run(){return {};}
 };}};}};
 const env={PUBLISH_HOST:"publish.falconos.tech",DB,GITHUB_TOKEN:"SERVER_ONLY",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"private",TURNSTILE_SITE_KEY:"fixture_site_key"};
 const worker=createWorker(async(url)=>{if(url.endsWith("/siteverify"))return Response.json({success:verified,hostname:env.PUBLISH_HOST,action:"publish"});upstream++;return Response.json({number:12},{status:201});});
 const privateCode="fp_123456789abcdef0123456789abcdef0";
 const id=Buffer.from(await crypto.subtle.digest("SHA-256",new TextEncoder().encode(privateCode))).toString("hex");
 const digest=(await parseReview(await payload())).digest;
 const params=new URLSearchParams({id,pkg:digest,app:"demo-app"});
 const url="https://publish.falconos.tech/pair?"+params;
 const page=await worker.fetch(new Request(url),env);assert.equal(page.status,200);const html=await page.text();assert(html.includes("cf-turnstile"));assert(!html.includes(privateCode));
 const approval=()=>new Request("https://publish.falconos.tech/pair",{method:"POST",headers:{origin:"https://publish.falconos.tech","content-type":"application/x-www-form-urlencoded","CF-Connecting-IP":"192.0.2.1"},body:params+"&cf-turnstile-response=fixture"});
 const submit=async(token=privateCode,body=null)=>new Request("https://publish.falconos.tech/v1/reviews",{method:"POST",headers:{"CF-Connecting-IP":"192.0.2.2",authorization:"Bearer "+token,"content-type":"application/json"},body:body??await payload()});
 assert.equal((await worker.fetch(await submit(),env)).status,401);
 assert.equal((await worker.fetch(approval(),env)).status,403);
 verified=true;assert.equal((await worker.fetch(approval(),env)).status,200);
 assert.equal((await worker.fetch(approval(),env)).status,409);
 assert.equal((await worker.fetch(await submit("fp_"+id.slice(0,32)),env)).status,401);
 assert.equal((await worker.fetch(await submit(privateCode,await payload(pkg.replace("echo hello","echo other"))),env)).status,401);
 assert.equal(upstream,0);
 assert.equal((await worker.fetch(await submit(),env)).status,201);
 assert.equal((await worker.fetch(await submit(),env)).status,401);assert.equal(upstream,1);
});

test("HTML form origin regression: same-origin policy and strict POST origin validation",async()=>{
 const env={PUBLISH_HOST:"publish.falconos.tech",DB:{},GITHUB_TOKEN:"fixture",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"fixture",TURNSTILE_SITE_KEY:"fixture_site_key"};
 let calls=0;
 const w=createWorker(async()=>{calls++;throw Error("verification must not be called");});
 const base="https://publish.falconos.tech";
 const params=new URLSearchParams({id:"a".repeat(64),pkg:"b".repeat(64),app:"demo-app"});
 for(const route of ["/","/pair?"+params]){
   const page=await w.fetch(new Request(base+route),env);
   assert.equal(page.status,200);
   assert.equal(page.headers.get("referrer-policy"),"same-origin");
   assert.match(page.headers.get("content-security-policy"),/form-action 'self'/);
 }
 for(const route of ["/code","/pair"]){
   for(const origin of [null,"null","https://example.invalid","http://publish.falconos.tech",base]){
     const headers={"content-type":"application/x-www-form-urlencoded","CF-Connecting-IP":"192.0.2.1"};
     if(origin!==null)headers.origin=origin;
     const response=await w.fetch(new Request(base+route,{method:"POST",headers,body:params}),env);
     assert.equal(response.status,origin===base?400:403);
     assert.equal((await response.json()).error,origin===base?"verification required":"origin");
   }
 }
 assert.equal(calls,0);
});

test("Privacy browser null or absent Origin needs signed host-only form cookie, exact package and Turnstile",async()=>{
 const env={PUBLISH_HOST:"publish.falconos.tech",DB:{prepare(sql){assert(sql.startsWith("INSERT INTO quota"));return {bind(){return {async first(){return {n:1};}};}};}},GITHUB_TOKEN:"fixture",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"private-fixture",TURNSTILE_SITE_KEY:"fixture_site_key"};
 const base="https://publish.falconos.tech";
 let verifies=0;
 const w=createWorker(async(url)=>{assert(url.endsWith("/siteverify"));verifies++;return Response.json({success:false});});
 const params=new URLSearchParams({id:"a".repeat(64),pkg:"b".repeat(64),app:"demo-app"});
 for(const route of ["/code","/pair"]){
   const page=await w.fetch(new Request(base+(route==="/code"?"/":"/pair?"+params)),env);
   assert.equal(page.status,200);
   const set=page.headers.get("set-cookie");
   assert.match(set,/^__Host-falcon-publish-form=[0-9a-f]{64}; Path=\/; Max-Age=900; Secure; HttpOnly; SameSite=Strict$/);
   const cookie=set.split(";")[0],token=/name="form_token" value="([0-9]+\.[0-9a-f]{64})"/.exec(await page.text())[1];
   const values=route==="/pair"?new URLSearchParams(params):new URLSearchParams();
   values.set("form_token",token);
   const post=async({origin="null",site="same-origin",session=cookie,body=values}={})=>{
     const headers={"content-type":"application/x-www-form-urlencoded","CF-Connecting-IP":"192.0.2.1"};
     if(origin!==null)headers.origin=origin;
     if(site!==null)headers["sec-fetch-site"]=site;
     if(session!==null)headers.cookie=session;
     const res=await w.fetch(new Request(base+route,{method:"POST",headers,body}),env);
     return [res.status,(await res.json()).error];
   };
   assert.deepEqual(await post(),[400,"verification required"]);
   assert.deepEqual(await post({origin:null,site:null}),[400,"verification required"]);
   assert.deepEqual(await post({session:null}),[403,"origin"]);
   assert.deepEqual(await post({origin:"https://other.invalid"}),[403,"origin"]);
   assert.deepEqual(await post({site:"cross-site"}),[403,"origin"]);
   assert.deepEqual(await post({site:"same-site"}),[403,"origin"]);
   assert.deepEqual(await post({session:cookie+"; "+cookie}),[403,"origin"]);
   const bad=new URLSearchParams(values);bad.set("form_token",token.slice(0,-1)+(token.endsWith("a")?"b":"a"));
   assert.deepEqual(await post({body:bad}),[403,"origin"]);
   bad.set("form_token","1."+token.split(".")[1]);
   assert.deepEqual(await post({body:bad}),[403,"origin"]);
   if(route==="/pair"){const altered=new URLSearchParams(values);altered.set("pkg","c".repeat(64));assert.deepEqual(await post({body:altered}),[403,"origin"]);}
   const attempt=new URLSearchParams(values);attempt.set("cf-turnstile-response","invalid-fixture");
   assert.deepEqual(await post({body:attempt}),[403,"verification failed"]);
 }
 assert.equal(verifies,2);
});

test("Actual SQLite schema executes quotas, pairing and one-use review; invalid verification never grants approval",async()=>{
 const {DatabaseSync}=await import("node:sqlite");
 const {readFileSync}=await import("node:fs");
 const db=new DatabaseSync(":memory:");
 try{
   db.exec(readFileSync(new URL("./schema.sql",import.meta.url),"utf8"));
   const DB={prepare(sql){return {bind(...args){
     const parameters=[];
     const query=sql.replace(/\?([0-9]+)/g,(_,n)=>{parameters.push(args[Number(n)-1]);return "?";});
     const stmt=db.prepare(query);
     return {async first(){return stmt.get(...parameters)||null;},async run(){return stmt.run(...parameters);}};
   }};}};
   const env={PUBLISH_HOST:"publish.falconos.tech",DB,GITHUB_TOKEN:"fixture",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"private-fixture",TURNSTILE_SITE_KEY:"fixture_site_key"};
   const base="https://publish.falconos.tech";
   let approve=false,github=0;
   const w=createWorker(async(url,options)=>{
     if(url.endsWith("/siteverify")){
       assert.equal(options.headers["content-type"],"application/json");
       assert.equal(options.redirect,"manual");
       assert.equal(JSON.parse(options.body).response,"fixture-token");
       return Response.json({success:approve,hostname:env.PUBLISH_HOST,action:"publish"});
     }
     github++;
     return Response.json({number:123},{status:201});
   });
   const code="fp_"+"a".repeat(32);
   const id=Buffer.from(await crypto.subtle.digest("SHA-256",new TextEncoder().encode(code))).toString("hex");
   const p=await payload(),digest=(await parseReview(p)).digest;
   const params=new URLSearchParams({id,pkg:digest,app:"demo-app","cf-turnstile-response":"fixture-token"});
   const pair=()=>new Request(base+"/pair",{method:"POST",headers:{origin:base,"content-type":"application/x-www-form-urlencoded","CF-Connecting-IP":"192.0.2.1"},body:params});
   const review=()=>new Request(base+"/v1/reviews",{method:"POST",headers:{authorization:"Bearer "+code,"content-type":"application/json","CF-Connecting-IP":"192.0.2.2"},body:p});
   assert.equal((await w.fetch(pair(),env)).status,403);
   assert.equal(db.prepare("SELECT count(*) AS n FROM pairings").get().n,0);
   assert.equal((await w.fetch(review(),env)).status,401);
   approve=true;
   const accepted=await w.fetch(pair(),env);
   assert.equal(accepted.status,200,await accepted.text());
   assert.equal((await w.fetch(review(),env)).status,201);
   assert.equal((await w.fetch(review(),env)).status,401);
   assert.equal(github,1);
   assert.equal(db.prepare("SELECT used FROM pairings").get().used,1);
   assert.equal(db.prepare("SELECT issue FROM submissions").get().issue,123);
 }finally{db.close();}
});
test("Unexpected database or upstream failures expose only safe stage and category",async()=>{
 const env={PUBLISH_HOST:"publish.falconos.tech",DB:{prepare(){throw Error("D1_ERROR: no such column: private-fixture");}},GITHUB_TOKEN:"fixture",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"private-fixture",TURNSTILE_SITE_KEY:"fixture_site_key"};
 const w=createWorker(async()=>{throw Error("unexpected");});
 const res=await w.fetch(new Request("https://publish.falconos.tech/code",{method:"POST",headers:{origin:"https://publish.falconos.tech","content-type":"application/x-www-form-urlencoded","CF-Connecting-IP":"192.0.2.1"},body:"cf-turnstile-response=fixture"}),env);
 assert.equal(res.status,503);
 const result=await res.json();
 assert.equal(result.stage,"verification-quota");
 assert.equal(result.kind,"database-schema");
 assert.match(result.reference,/^[0-9a-f-]{36}$/);
 assert(!JSON.stringify(result).includes("private-fixture"));
});

test("Siteverify transport uses canonical JSON and refuses redirects, invalid server credentials and invalid challenge",async()=>{
 const env={PUBLISH_HOST:"publish.falconos.tech",DB:{prepare(sql){assert(sql.startsWith("INSERT INTO quota"));return {bind(){return {async first(){return {n:1};}};}};}},GITHUB_TOKEN:"fixture",TURNSTILE_SECRET:"fixture-secret",IP_HASH_SECRET:"private-fixture",TURNSTILE_SITE_KEY:"fixture_site_key"};
 const base="https://publish.falconos.tech";
 const cases=[
   [()=>new Response(null,{status:302,headers:{location:"https://example.invalid/"}}),503,"unexpected-redirect"],
   [()=>new Response("unavailable",{status:503}),503,"upstream-http"],
   [()=>Response.json({success:false,"error-codes":["invalid-input-secret"]}),503,"verification-configuration"],
   [()=>Response.json({success:false,"error-codes":["internal-error"]}),503,"upstream-internal"],
   [()=>Response.json({success:false,"error-codes":["invalid-input-response"]}),403,null],
   [()=>Response.json({success:true,hostname:"example.invalid",action:"publish"}),403,null],
   [()=>Response.json({success:true,hostname:env.PUBLISH_HOST,action:"other"}),403,null]
 ];
 for(const [response,status,kind] of cases){
   let calls=0;
   const w=createWorker(async(url,opts)=>{
     calls++;assert.equal(url,"https://challenges.cloudflare.com/turnstile/v0/siteverify");
     assert.equal(opts.redirect,"manual");assert.equal(opts.headers["content-type"],"application/json");
     assert.deepEqual(JSON.parse(opts.body),{secret:"fixture-secret",response:"invalid-fixture",remoteip:"192.0.2.1"});
     return response();
   });
   const r=await w.fetch(new Request(base+"/code",{method:"POST",headers:{origin:base,"content-type":"application/x-www-form-urlencoded","CF-Connecting-IP":"192.0.2.1"},body:"cf-turnstile-response=invalid-fixture"}),env);
   const data=await r.json();assert.equal(r.status,status,JSON.stringify(data));assert.equal(data.kind??null,kind);assert.equal(calls,1);
 }
});

test("Raised Publish quotas preserve existing counters and enforce exact new boundaries",async()=>{
 const counts=new Map(),seen=new Map();let verifies=0,posts=0;
 const DB={prepare(sql){return {bind(...args){return {
   async first(){
     if(sql.startsWith("INSERT INTO quota")){
       const [key,day,limit]=args,prefix=key.split(":")[0],n=counts.get(prefix)||0;
       seen.set(prefix,limit);
       if(n>=limit)return null;
       counts.set(prefix,n+1);return {n:n+1};
     }
     if(sql.startsWith("DELETE FROM codes"))return {hash:"fixture"};
     if(sql.startsWith("INSERT INTO submissions"))return {digest:"fixture"};
     throw Error("unexpected SQL");
   },async run(){return {};}
 };}};}};
 const base="https://publish.falconos.tech";
 const env={PUBLISH_HOST:"publish.falconos.tech",DB,GITHUB_TOKEN:"fixture",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"private-fixture",TURNSTILE_SITE_KEY:"fixture_site_key"};
 const w=createWorker(async(url)=>{
   if(url.endsWith("/siteverify")){verifies++;return Response.json({success:true,hostname:env.PUBLISH_HOST,action:"publish"});}
   posts++;return Response.json({number:123},{status:201});
 });
 const issue=()=>new Request(base+"/code",{method:"POST",headers:{origin:base,"content-type":"application/x-www-form-urlencoded","CF-Connecting-IP":"192.0.2.1"},body:"cf-turnstile-response=fixture&short=1"});
 const review=async()=>new Request(base+"/v1/reviews",{method:"POST",headers:{"authorization":"Bearer 123456789a","content-type":"application/json","CF-Connecting-IP":"192.0.2.1"},body:await payload()});
 const denied=async(req,scope,limit)=>{
   const r=await w.fetch(req,env);
   assert.equal(r.status,429);
   const body=await r.json();
   assert.equal(body.scope,scope);assert.equal(body.limit,limit);
   assert.match(body.reset_at,/T00:00:00\.000Z$/);
 };
 // Existing users who already exhausted the former limits can continue.
 counts.set("code-attempt",12);counts.set("codes",3);counts.set("codes-global",100);
 assert.equal((await w.fetch(issue(),env)).status,200);
 assert.equal(counts.get("code-attempt"),13);assert.equal(counts.get("codes"),4);
 assert.equal(seen.get("code-attempt"),300);assert.equal(seen.get("codes"),100);assert.equal(seen.get("codes-global"),10000);
 counts.set("code-attempt",299);assert.equal((await w.fetch(issue(),env)).status,200);
 const before=verifies;await denied(issue(),"verification-attempts-per-ip",300);assert.equal(verifies,before);
 counts.set("code-attempt",0);counts.set("codes",99);assert.equal((await w.fetch(issue(),env)).status,200);
 await denied(issue(),"approvals-per-ip",100);
 counts.set("codes",0);counts.set("codes-global",10000);await denied(issue(),"approvals-global",10000);
 counts.set("review-attempt",12);counts.set("short-attempt-global",300);counts.set("reviews",3);counts.set("reviews-global",30);
 assert.equal((await w.fetch(await review(),env)).status,201);
 assert.equal(seen.get("review-attempt"),300);assert.equal(seen.get("short-attempt-global"),10000);assert.equal(seen.get("reviews"),50);assert.equal(seen.get("reviews-global"),5000);
 counts.set("review-attempt",300);await denied(await review(),"review-attempts-per-ip",300);
 counts.set("review-attempt",0);counts.set("short-attempt-global",10000);await denied(await review(),"short-code-attempts-global",10000);
 counts.set("short-attempt-global",0);counts.set("reviews",49);assert.equal((await w.fetch(await review(),env)).status,201);
 await denied(await review(),"reviews-per-ip",50);
 counts.set("reviews",0);counts.set("reviews-global",5000);await denied(await review(),"reviews-global",5000);
 assert.equal(posts,2);
});
