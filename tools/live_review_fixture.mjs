/* Maintainer-only CI integration fixture, using the already authorized short-lived
 * Cloudflare deployment credential. Never exposes a public verification bypass.
 * At most one public review issue for this fixed, conspicuous test package.
 * API tokens stay in this step, not in the QEMU guest or artifact. */
import {randomBytes,createHash} from "node:crypto";
import {readFileSync,writeFileSync,existsSync,unlinkSync} from "node:fs";
const path=process.env.FALCON_REVIEW_FIXTURE;
if(!path)throw Error("Fixture path not set");
const mode=process.argv[2],account=process.env.CLOUDFLARE_ACCOUNT_ID||"",apiToken=process.env.CLOUDFLARE_API_TOKEN||"";
const id="codedium-demo";
const source="# app-id: "+id+"\n# app-name: Codedium Demo\n# app-version: 1.0.0\n# app-summary: Built inside FalconOS\nclear\necho Hello from Codedium\nuname\necho automated build80 integration test do not publish\n";
const pkg="FAPP/1\nid="+id+"\nname=Codedium Demo\nversion=1.0.0\nsummary=Built inside FalconOS\n\n"+source;
const hash=s=>createHash("sha256").update(s).digest("hex");
const digest=hash(pkg);
const baseline=hash(pkg.replace('echo automated build80 integration test do not publish\n',''));
function write(o){writeFileSync(path,JSON.stringify(o),{mode:0o600,flag:"wx"});}
if(!/^[a-f0-9]{32}$/i.test(account)||!apiToken){
 if(mode==="mint"){write({status:"SKIPPED"});console.log("No deployment credential; live review not run.");}
 else console.log("No deployment credential; live review not verified.");
 process.exit(0);
}
const endpoint="https://api.cloudflare.com/client/v4/accounts/"+account;
async function api(method,url,body){
 const r=await fetch(endpoint+url,{method,headers:{authorization:"Bearer "+apiToken,"content-type":"application/json"},redirect:"error",...(body?{body:JSON.stringify(body)}:{}),signal:AbortSignal.timeout(20000)});
 let j;try{j=await r.json();}catch{throw Error("Cloudflare API returned non-JSON");}
 if(!r.ok||j.success!==true)throw Error("Cloudflare API HTTP "+r.status);
 return j.result;
}
const dbs=await api("GET","/d1/database?name=falconos-publish&per_page=100");
const matches=dbs.filter(d=>d.name==="falconos-publish");
if(matches.length!==1||!/^[0-9a-f-]{36}$/i.test(matches[0].uuid))throw Error("Expected exactly one FalconOS Publish database");
const url="/d1/database/"+matches[0].uuid+"/query";
async function query(sql,params=[]){
 const r=await api("POST",url,{sql,params});
 if(!Array.isArray(r)||r.length!==1||r[0].success!==true)throw Error("D1 query failed");
 return r[0];
}
async function existing(){
 const r=await query("SELECT issue FROM submissions WHERE digest=?",[digest]);
 if(!r.results?.length)return null;
 const issue=r.results[0].issue;
 if(!Number.isSafeInteger(issue)||issue<1)throw Error("Previous test submission pending: inspect Marketplace before retrying");
 return issue;
}
async function confirm(issue){
 const u="https://api.github.com/repos/hanefimert2016-oss/FalconOS-Marketplace/issues/"+issue;
 const r=await fetch(u,{headers:{accept:"application/vnd.github+json","user-agent":"FalconOS-CI-Review-Check"},redirect:"error",signal:AbortSignal.timeout(20000)});
 if(!r.ok)throw Error("Cannot verify public review HTTP "+r.status);
 const item=await r.json();
 const body="FALCON-FAPP-REVIEW/1\nsha256="+digest+"\npackage_base64="+Buffer.from(pkg).toString("base64")+"\n";
 if(item.number!==issue||item.title!=="FalconOS FAPP review: "+id||item.body!==body)throw Error("Public issue does not match fixed test package");
 return issue;
}
if(mode==="mint"){
 const issue=await existing();
 if(issue){await confirm(issue);write({status:"EXISTING",digest,issue});console.log("Existing exact test review verified, no new issue created.");}
 else{
   const code="fp_"+randomBytes(16).toString("hex"),codeHash=hash(code);
   // The runner's private file is never an artifact; D1 stores only hash.
   const r=await query("INSERT INTO codes(hash,expires) VALUES(?,?)",[codeHash,String(Math.floor(Date.now()/1000)+600)]);
   if(r.meta?.changes!==1)throw Error("Test code not staged");
   write({status:"READY",digest,baseline,code,codeHash});
   console.log("One temporary test code prepared for the real Codedium GUI; no code printed.");
 }
}else if(mode==="verify"){
 if(!existsSync(path)){console.log("Live review fixture unavailable; not verified.");process.exit(1);}
 const f=JSON.parse(readFileSync(path,"utf8"));
 try{
   if(f.status==="SKIPPED"){console.log("Live review was skipped; not verified.");process.exitCode=1;}
   else{
     const issue=await existing();
     if(!issue)throw Error("No real Marketplace review issue exists for the test package");
     await confirm(issue);
     const url="https://github.com/hanefimert2016-oss/FalconOS-Marketplace/issues/"+issue;
     console.log("PASS: exact public Marketplace review issue verified: "+url);
     writeFileSync("dist/Codedium-Marketplace-Verification.json",JSON.stringify({status:"PASS",issue,url,sha256:digest},null,2));
   }
 }finally{
   if(f.codeHash&&/^[a-f0-9]{64}$/.test(f.codeHash))await query("DELETE FROM codes WHERE hash=?",[f.codeHash]);
   unlinkSync(path);
 }
}else throw Error("Expected mint or verify");
