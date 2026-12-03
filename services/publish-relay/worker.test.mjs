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
 const DB={prepare(sql){return {bind(){return {async run(){let changes=1;if(sql.startsWith("DELETE FROM codes")){changes=consumed?0:1;consumed=true;}if(sql.startsWith("INSERT INTO submissions")){changes=reserved?0:1;reserved=true;}return {success:true,meta:{changes}};}};}};}};
 const env={PUBLISH_HOST:"publish.falconos.tech",DB,GITHUB_TOKEN:"SERVER_ONLY",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"fixture"};
 const w=createWorker(async(url,options)=>{calls++;assert.equal(url,"https://api.github.com/repos/hanefimert2016-oss/FalconOS-Marketplace/issues");assert.equal(options.redirect,"manual");assert.equal(options.headers.authorization,"Bearer SERVER_ONLY");assert(!options.body.includes("fp_012345"));return new Response('{"number":12}',{status:201});});
 const make=async()=>new Request("https://publish.falconos.tech/v1/reviews",{method:"POST",headers:{"CF-Connecting-IP":"192.0.2.1","authorization":"Bearer fp_0123456789abcdef0123456789abcdef","content-type":"application/json"},body:await payload()});
 assert.equal((await w.fetch(await make(),env)).status,201);
 assert.equal((await w.fetch(await make(),env)).status,401);assert.equal(calls,1);
});

test("HTML form policy permits same-origin POST, rejects null and foreign origins, still requires Turnstile",async()=>{
 const origin="https://publish.falconos.tech";
 let checked=0,created=0;
 const DB={prepare(sql){return {bind(...params){return {async run(){if(sql.startsWith("INSERT INTO codes")){assert.match(params[0],/^[a-f0-9]{64}$/);assert(params[1]>Date.now()/1000);created++;}else assert.match(sql,/^INSERT INTO quota/);return {success:true,meta:{changes:1}};}};}};}};
 const env={PUBLISH_HOST:"publish.falconos.tech",DB,GITHUB_TOKEN:"fixture",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"fixture",TURNSTILE_SITE_KEY:"fixture_site_key"};
 const w=createWorker(async(url,options)=>{
   checked++;assert.equal(url,"https://challenges.cloudflare.com/turnstile/v0/siteverify");
   assert.equal(options.body.get("response"),"fixture-challenge");
   return new Response(JSON.stringify({success:true,hostname:env.PUBLISH_HOST,action:"publish"}),{status:200});
 });
 const get=await w.fetch(new Request(origin+"/"),env);
 assert.equal(get.status,200);
 assert.equal(get.headers.get("referrer-policy"),"same-origin");
 assert.match(await get.text(),/method="post" action="\/code"/);
 const make=(value,body="cf-turnstile-response=fixture-challenge")=>new Request(origin+"/code",{method:"POST",headers:{"CF-Connecting-IP":"192.0.2.1","content-type":"application/x-www-form-urlencoded",...(value===undefined?{}:{origin:value})},body});
 for(const value of [undefined,"null","https://evil.example"]){
   const r=await w.fetch(make(value),env);assert.equal(r.status,403);assert.equal((await r.json()).error,"origin");
 }
 assert.equal((await w.fetch(make(origin,""),env)).status,400);
 assert.equal(checked,0);assert.equal(created,0);
 const valid=await w.fetch(make(origin),env);
 assert.equal(valid.status,200);assert.match(await valid.text(),/fp_[0-9a-f]{32}/);
 assert.equal(checked,1);assert.equal(created,1);
});

test("real SQLite-backed form and review: quotas, challenge rejection, hashed one-use code and replay",async()=>{
 const {DatabaseSync}=await import("node:sqlite");
 const {readFileSync}=await import("node:fs");
 const db=new DatabaseSync(":memory:");
 db.exec(readFileSync(new URL("./schema.sql",import.meta.url),"utf8"));
 const DB={prepare(sql){return {bind(...args){return {async first(){return db.prepare(sql).get(...args)??null;},async run(){const r=db.prepare(sql).run(...args);return {success:true,meta:{changes:r.changes}};}};}};}};
 const host="https://publish.falconos.tech";
 const env={PUBLISH_HOST:"publish.falconos.tech",DB,GITHUB_TOKEN:"SERVER_ONLY",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"fixture",TURNSTILE_SITE_KEY:"fixture_site_key"};
 let githubCalls=0;
 const w=createWorker(async(url,options)=>{
  if(url==="https://challenges.cloudflare.com/turnstile/v0/siteverify"){
   const token=options.body.get("response");
   return new Response(JSON.stringify(token==="valid"?{success:true,hostname:env.PUBLISH_HOST,action:"publish"}:{success:false}),{status:200});
  }
  githubCalls++;assert.equal(url,"https://api.github.com/repos/hanefimert2016-oss/FalconOS-Marketplace/issues");return new Response('{"number":1}',{status:201});
 });
 const form=token=>new Request(host+"/code",{method:"POST",headers:{"CF-Connecting-IP":"192.0.2.1",origin:host,"content-type":"application/x-www-form-urlencoded"},body:new URLSearchParams({"cf-turnstile-response":token})});
 assert.equal((await w.fetch(form("invalid"),env)).status,403);
 assert.equal(db.prepare("SELECT count(*) AS n FROM codes").get().n,0);
 let code;
 for(let i=0;i<3;i++){
  const response=await w.fetch(form("valid"),env);assert.equal(response.status,200);
  code=(await response.text()).match(/fp_[0-9a-f]{32}/)[0];
 }
 assert.equal((await w.fetch(form("valid"),env)).status,429);
 const hashes=db.prepare("SELECT hash FROM codes").all();assert.equal(hashes.length,3);assert(hashes.every(x=>/^[a-f0-9]{64}$/.test(x.hash)&&!x.hash.includes(code)));
 const submit=async()=>new Request(host+"/v1/reviews",{method:"POST",headers:{"CF-Connecting-IP":"192.0.2.1",authorization:"Bearer "+code,"content-type":"application/json"},body:await payload()});
 assert.equal((await w.fetch(await submit(),env)).status,201);
 assert.equal((await w.fetch(await submit(),env)).status,401);assert.equal(githubCalls,1);
 db.close();
});

test("Siteverify production transport fails closed and reports safe diagnostics",async()=>{
 const origin="https://publish.falconos.tech";
 let created=0;
 const DB={prepare(sql){return {bind(){return {async run(){if(sql.startsWith("INSERT INTO codes"))created++;return {success:true,meta:{changes:1}};}};}};}};
 const env={PUBLISH_HOST:"publish.falconos.tech",DB,GITHUB_TOKEN:"fixture",TURNSTILE_SECRET:" fixture-secret ",IP_HASH_SECRET:"fixture",TURNSTILE_SITE_KEY:"fixture_site_key"};
 const make=()=>new Request(origin+"/code",{method:"POST",headers:{"CF-Connecting-IP":"192.0.2.1",origin,"content-type":"application/x-www-form-urlencoded"},body:"cf-turnstile-response=fixture-challenge"});
 const scenarios=[
  {status:400,body:{success:false,"error-codes":["invalid-input-response"]},expected:403},
  {status:200,body:{success:false,"error-codes":["invalid-input-secret","DO_NOT_ECHO"]},expected:503,stage:"turnstile-config"},
  {status:200,body:{success:false,"error-codes":["internal-error"]},expected:503,stage:"turnstile-upstream"},
  {status:302,body:{success:false},expected:503,stage:"turnstile-redirect"},
  {status:200,body:{success:true,hostname:"evil.example",action:"publish"},expected:403},
  {status:200,body:{success:true,hostname:env.PUBLISH_HOST,action:"login"},expected:403},
  {network:true,expected:503,stage:"turnstile-network"},
  {status:200,text:"not json",expected:503,stage:"turnstile-response"}
 ];
 for(const x of scenarios){
  const w=createWorker(async(url,opts)=>{
   assert.equal(url,"https://challenges.cloudflare.com/turnstile/v0/siteverify");
   assert.equal(opts.method,"POST");
   assert.equal(opts.redirect,"manual");
   assert(opts.body instanceof FormData);
   assert.equal(opts.body.get("secret"),"fixture-secret");
   assert.equal(opts.body.get("response"),"fixture-challenge");
   if(x.network)throw new TypeError("simulated secret-bearing upstream error");
   return new Response(x.text||JSON.stringify(x.body),{status:x.status});
  });
  const r=await w.fetch(make(),env);
  assert.equal(r.status,x.expected);
  const raw=await r.text();assert(!raw.includes("fixture-secret")&&!raw.includes("DO_NOT_ECHO"));
  if(x.stage)assert.equal(JSON.parse(raw).stage,x.stage);
 }
 assert.equal(created,0);
});

test("responsive publish portal preserves strict CSP and native form",async()=>{
 const env={PUBLISH_HOST:"publish.falconos.tech",DB:{},GITHUB_TOKEN:"fixture",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"fixture",TURNSTILE_SITE_KEY:"fixture_site_key"};
 const response=await createWorker().fetch(new Request("https://publish.falconos.tech/"),env);
 assert.equal(response.status,200);
 assert.match(response.headers.get("content-security-policy"),/form-action 'self'/);
 assert.match(response.headers.get("content-security-policy"),/script-src https:\/\/challenges\.cloudflare\.com 'nonce-[a-f0-9]{32}'/);
 const body=await response.text();
 assert.match(body,/FalconOS Developer Platform/);
 assert.match(body,/data-size="flexible"/);
 assert.match(body,/prefers-color-scheme:dark/);
 assert.match(body,/method="post" action="\/code"/);
 assert(!body.includes("fixture-secret"));
});

test("explicit GitHub rejection releases reservation, ambiguous outcome stays reserved, credentials never echoed",async()=>{
 const {DatabaseSync}=await import("node:sqlite");
 const {readFileSync}=await import("node:fs");
 const db=new DatabaseSync(":memory:");
 db.exec(readFileSync(new URL("./schema.sql",import.meta.url),"utf8"));
 const DB={prepare(sql){return {bind(...args){return {async first(){return db.prepare(sql).get(...args)??null;},async run(){return {success:true,meta:{changes:db.prepare(sql).run(...args).changes}};}};}};}};
 const env={PUBLISH_HOST:"publish.falconos.tech",DB,GITHUB_TOKEN:" SERVER_ONLY ",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"fixture"};
 const token="fp_0123456789abcdef0123456789abcdef";
 const hash=Buffer.from(await crypto.subtle.digest("SHA-256",new TextEncoder().encode(token))).toString("hex");
 const add=()=>db.prepare("INSERT INTO codes(hash,expires) VALUES(?,?)").run(hash,Math.floor(Date.now()/1000)+600);
 const make=async()=>new Request("https://publish.falconos.tech/v1/reviews",{method:"POST",headers:{"CF-Connecting-IP":"192.0.2.1",authorization:"Bearer "+token,"content-type":"application/json"},body:await payload()});
 let upstream=403,calls=0;
 const w=createWorker(async(url,opts)=>{calls++;assert.equal(opts.redirect,"manual");assert.equal(opts.headers.authorization,"Bearer SERVER_ONLY");assert.equal(url,"https://api.github.com/repos/hanefimert2016-oss/FalconOS-Marketplace/issues");if(upstream===0)throw new TypeError("SERVER_ONLY");return new Response(upstream===201?'{"number":23}':'{"message":"SERVER_ONLY"}',{status:upstream});});
 add();let r=await w.fetch(await make(),env);assert.equal(r.status,502);let data=await r.json();assert.equal(data.stage,"github-permission");assert.equal(data.upstream,403);assert(!JSON.stringify(data).includes("SERVER_ONLY"));assert.equal(db.prepare("SELECT count(*) AS n FROM submissions").get().n,0);
 assert.equal((await w.fetch(await make(),env)).status,401);
 // A fresh code may retry a definite failure, but not an ambiguous one.
 upstream=0;add();r=await w.fetch(await make(),env);assert.equal(r.status,503);assert.equal((await r.json()).stage,"github-transport");
 assert.equal(db.prepare("SELECT count(*) AS n FROM submissions").get().n,1);
 add();assert.equal((await w.fetch(await make(),env)).status,409);assert.equal(calls,2);
 db.close();
});
