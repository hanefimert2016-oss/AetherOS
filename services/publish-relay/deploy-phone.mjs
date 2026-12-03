/* Phone setup: fixed host and service; no token printed or committed. */
import {writeFileSync,unlinkSync} from "node:fs";
import {randomBytes} from "node:crypto";
import {spawnSync} from "node:child_process";
const account=process.env.CLOUDFLARE_ACCOUNT_ID||"", token=process.env.CLOUDFLARE_API_TOKEN||"", siteKey=process.env.TURNSTILE_SITE_KEY||"", cli=process.env.WRANGLER_BIN;
const host="publish.falconos.tech", name="falconos-publish";
if(!/^[0-9a-f]{32}$/i.test(account)||!token||!/^[A-Za-z0-9_-]{10,100}$/.test(siteKey)||siteKey.startsWith("REPLACE_")||!cli)throw Error("Missing or invalid deployment configuration");
const endpoint="https://api.cloudflare.com/client/v4/accounts/"+account;
async function api(method,path,body){
 const response=await fetch(endpoint+path,{method,redirect:"error",headers:{"Authorization":"Bearer "+token,"Content-Type":"application/json"},...(body===undefined?{}:{body:JSON.stringify(body)}),signal:AbortSignal.timeout(30000)});
 let data;try{data=await response.json();}catch{throw Error("Cloudflare API returned invalid JSON, HTTP "+response.status);}
 if(!response.ok||data.success!==true){
  const codes=(Array.isArray(data.errors)?data.errors:[]).map(e=>String(e.code)).filter(x=>/^\d+$/.test(x)).join(",");
  throw Error("Cloudflare API failed, HTTP "+response.status+" (codes "+codes+"). Check token scope.");
 }
 return data.result;
}
function run(args){
 const r=spawnSync(cli,args,{stdio:"inherit",env:process.env});
 if(r.error||r.status!==0)throw Error("Wrangler operation failed: "+args.slice(0,2).join(" "));
}
const dbs=await api("GET","/d1/database?name="+name+"&per_page=100");
if(!Array.isArray(dbs))throw Error("Invalid database list");
const matching=dbs.filter(db=>db.name===name);
if(matching.length>1)throw Error("Ambiguous database name");
const db=matching[0]||await api("POST","/d1/database",{name});
if(!db||db.name!==name||!/^[a-f0-9]{8}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{12}$/i.test(db.uuid||""))throw Error("Invalid D1 database response");
console.log(matching.length?"Existing D1 database retained.":"D1 database created.");
const config="wrangler.phone.generated.json";
writeFileSync(config,JSON.stringify({name,main:"worker.mjs",compatibility_date:"2026-12-03",workers_dev:false,preview_urls:false,vars:{PUBLISH_HOST:host,TURNSTILE_SITE_KEY:siteKey},d1_databases:[{binding:"DB",database_name:name,database_id:db.uuid}],routes:[{pattern:host,custom_domain:true}],triggers:{crons:["15 3 * * *"]}},null,2),{mode:0o600,flag:"wx"});
try{
 run(["d1","execute",name,"--remote","--file=schema.sql","--config",config]);
 run(["deploy","--config",config,"--keep-vars"]);
 const secretPath="/workers/scripts/"+name+"/secrets";
 let secrets=await api("GET",secretPath);
 if(!Array.isArray(secrets))throw Error("Invalid Worker secret list");
 if(!secrets.some(s=>s.name==="IP_HASH_SECRET")){
  await api("PUT",secretPath,{name:"IP_HASH_SECRET",type:"secret_text",text:randomBytes(32).toString("hex")});
  console.log("IP_HASH_SECRET securely generated.");
  secrets=await api("GET",secretPath);
 }
 const missing=["GITHUB_TOKEN","TURNSTILE_SECRET","IP_HASH_SECRET"].filter(k=>!secrets.some(s=>s.name===k));
 console.log(missing.length?"Setup required: add Worker secrets in Cloudflare dashboard: "+missing.join(", "):"Required secret names present; verify end-to-end.");
 console.log("Configured custom domain: https://"+host);
 if(process.env.GITHUB_STEP_SUMMARY)writeFileSync(process.env.GITHUB_STEP_SUMMARY,"## FalconOS Publish deployment\n\nD1 schema applied and Worker deployed. Domain: https://"+host+"\n\n"+(missing.length?"**Setup required:** Add Worker secrets: "+missing.join(", ")+". Service remains closed until configured.":"Secret names present. End-to-end verification still required.")+"\n",{flag:"a"});
}finally{unlinkSync(config);}
