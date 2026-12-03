/* Maintainer-only CI integration fixture, using the already authorized short-lived
 * Cloudflare deployment credential. Never exposes a public verification bypass.
 * At most one public review issue for this fixed, conspicuous test package.
 * API tokens stay in this step, not in the QEMU guest or artifact. */
import {randomBytes,createHash} from "node:crypto";
import {readFileSync,writeFileSync,existsSync,unlinkSync} from "node:fs";
const mode=process.argv[2],account=process.env.CLOUDFLARE_ACCOUNT_ID||"",apiToken=process.env.CLOUDFLARE_API_TOKEN||"";
const id="ci-publish-relay-check";
const source="# app-id: "+id+"\n# app-name: Codedium Demo\n# app-version: 1.0.0\n# app-summary: Built inside FalconOS\nclear\necho Hello from Codedium\nuname\necho server relay test do not publish\n";
const pkg="FAPP/1\nid="+id+"\nname=Codedium Demo\nversion=1.0.0\nsummary=Built inside FalconOS\n\n"+source;
const hash=s=>createHash("sha256").update(s).digest("hex");
const digest=hash(pkg);

if(!/^[a-f0-9]{32}$/i.test(account)||!apiToken)throw Error("Missing deployment credential");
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
if(mode!=="probe")throw Error("Expected probe");
const prior=await existing();
if(prior){await confirm(prior);console.log("PASS: existing identical public review verified, no duplicate.");process.exit(0);}
const code="fp_"+randomBytes(16).toString("hex"),codeHash=hash(code);
const inserted=await query("INSERT INTO codes(hash,expires) VALUES(?,?)",[codeHash,String(Math.floor(Date.now()/1000)+600)]);
if(inserted.meta?.changes!==1)throw Error("Temporary code not staged");
try{
 const body=JSON.stringify({title:"FalconOS FAPP review: "+id,body:"FALCON-FAPP-REVIEW/1\nsha256="+digest+"\npackage_base64="+Buffer.from(pkg).toString("base64")+"\n"});
 const response=await fetch("https://publish.falconos.tech/v1/reviews",{method:"POST",redirect:"error",headers:{authorization:"Bearer "+code,"content-type":"application/json"},body,signal:AbortSignal.timeout(30000)});
 let result;try{result=await response.json();}catch{throw Error("Review relay non-JSON HTTP "+response.status);}
 if(response.status!==201)throw Error("Actual relay HTTP "+response.status+" / "+String(result.stage||result.error||"unknown")+" / upstream "+String(Number.isInteger(result.upstream)?result.upstream:"unknown"));
 const issue=await existing();if(issue!==result.issue)throw Error("D1 issue mismatch");
 await confirm(issue);console.log("PASS: real review relay created and verified public Marketplace issue #"+issue+". No app published.");
}finally{await query("DELETE FROM codes WHERE hash=?",[codeHash]);}
