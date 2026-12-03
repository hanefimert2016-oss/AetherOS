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
 const DB={prepare(sql){return {bind(){return {async first(){if(sql.startsWith("DELETE FROM codes")){if(consumed)return null;consumed=true;return {hash:"fixture"};}if(sql.startsWith("INSERT INTO submissions")){if(reserved)return null;reserved=true;return {digest:"fixture"};}return {n:1};},async run(){return {};}};}};}};
 const env={PUBLISH_HOST:"publish.falconos.tech",DB,GITHUB_TOKEN:"SERVER_ONLY",TURNSTILE_SECRET:"fixture",IP_HASH_SECRET:"fixture"};
 const w=createWorker(async(url,options)=>{calls++;assert.equal(url,"https://api.github.com/repos/hanefimert2016-oss/FalconOS-Marketplace/issues");assert.equal(options.redirect,"error");assert.equal(options.headers.authorization,"Bearer SERVER_ONLY");assert(!options.body.includes("fp_012345"));return new Response('{"number":12}',{status:201});});
 const make=async()=>new Request("https://publish.falconos.tech/v1/reviews",{method:"POST",headers:{"CF-Connecting-IP":"192.0.2.1","authorization":"Bearer fp_0123456789abcdef0123456789abcdef","content-type":"application/json"},body:await payload()});
 assert.equal((await w.fetch(await make(),env)).status,201);
 assert.equal((await w.fetch(await make(),env)).status,401);assert.equal(calls,1);
});

test("HTML form policy permits same-origin POST, rejects null and foreign origins, still requires Turnstile",async()=>{
 const origin="https://publish.falconos.tech";
 let checked=0,created=0;
 const DB={prepare(sql){return {bind(...params){return {async first(){return {n:1};},async run(){assert.match(sql,/^INSERT INTO codes/);assert.match(params[0],/^[a-f0-9]{64}$/);assert(params[1]>Date.now()/1000);created++;return {};}};}};}};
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
