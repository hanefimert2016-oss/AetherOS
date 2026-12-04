"""Host-only QuickJS preflight. Public HTTPS scripts, bounded DOM snapshot.
This is deliberately not a native-renderer or QEMU test. No ISO is generated.
No secrets, credentials, browser cookies, arbitrary HTTP targets or writes.
"""
import argparse
import ctypes as C
import html
from html.parser import HTMLParser
import json
from pathlib import Path
import subprocess
import tempfile
import time
from urllib.parse import urljoin, urlsplit
from urllib.request import Request, build_opener, HTTPRedirectHandler
from urllib.error import HTTPError

N=3072
U=C.c_uint32
I=C.c_int32
B=C.c_ubyte
S=C.c_char
class Node(C.Structure):
    _fields_=[("id",S*32),("klass",S*256),("tag",S*32),("text",S*224),("parent",I),("hidden",B),("removed",B)]
class Page(C.Structure):
    _fields_=[("count",U),("nodes",Node*N)]
class DataScript(C.Structure):
    _fields_=[("offset",U),("size",U),("parent_ref",U),("before",U),("attrs",S*512)]
class Fetch(C.Structure):
    _fields_=[("offset",U),("size",U),("status",U),("url",S*2048),("content_type",S*128)]
class Rect(C.Structure):
    _fields_=[("x",I),("y",I),("w",I),("h",I)]+[(n,U) for n in "valid clip pad_top pad_right pad_bottom pad_left color bg font_px opacity display position inline_run".split()]
class Module(C.Structure):
    _fields_=[("offset",U),("size",U),("url",S*2048)]
class Input(C.Structure):
    _fields_=[(x,U) for x in "size module module_count pool_used external_root import_map_size viewport viewport_height meta_count data_count data_used fetch_count fetch_used current_script".split()]+[
        ("epoch_seconds",C.c_uint64),("uptime_ms",C.c_uint64),("page",Page),
        ("source",S*(256*1024)),("root",S*2048),("document_url",S*2048),("import_map",S*(64*1024)),
        ("attrs",(S*384)*N),("root_attrs",(S*512)*3),("meta_attrs",(S*384)*32),
        ("data_scripts",DataScript*32),("data_pool",S*(256*1024)),("cookie",S*4096),
        ("fetches",Fetch*8),("fetch_pool",B*(512*1024)),("inline_styles",(S*384)*N),("rects",Rect*N),
        ("modules",Module*120),("pool",S*(8*1024*1024))]
class Output(C.Structure):
    _fields_=[("status",U),("failure",U),("fetch_pending",U),("missing",S*2048),("detail",S*768),("cookie",S*4096),("page",Page),("style_used",U),("style_off",U*N),("style_pool",S*(256*1024)),("media_video_size",U),("media_audio_size",U),("media_video",B*(48*1024)),("media_audio",B*(48*1024))]
VOID=set("area base br col embed hr img input link meta param source track wbr".split())
IGNORED={"head","html","body","title","style","script","template","noscript"}
def fit(s,cap):
    if isinstance(s,bytes): b=s
    else:b=str(s).encode("utf-8","replace")
    return b[:cap-1].decode("utf-8","ignore").encode()
def put(obj,field,offset,blob,cap):
    if offset<0 or len(blob)>cap-offset: raise RuntimeError("IPC byte limit")
    C.memmove(C.addressof(obj)+getattr(type(obj),field).offset+offset,blob,len(blob))
def serialize_attrs(attrs):
    return " ".join(k+'="'+html.escape(v or "",quote=True)+'"' for k,v in attrs)
class Snapshot(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.body=False
        self.stack=[]
        self.nodes=[]
        self.roots=["","",""]
        self.metas=[]
        self.scripts=[]
        self.script_meta=[]
        self.data=[]
        self.importmap=""
        self.capture=None
        self.skip=[]
        self.overflow=False
    def handle_starttag(self,tag,attrs):
        a=dict(attrs); raw=serialize_attrs(attrs)
        if self.skip:
            if tag==self.skip[-1]:self.skip.append(tag)
            return
        if tag in ("template","noscript"):
            self.skip.append(tag);return
        if tag in ("html","head","body"):
            self.roots[("html","head","body").index(tag)]=raw
            if tag=="body":self.body=True
            return
        if tag=="script":
            self.capture=[a,raw,[],self.stack[-1][1]+2 if self.stack else 1 if self.body else 0,len(self.nodes)];return
        if tag=="meta" and not self.body:
            if len(self.metas)<32:self.metas.append(raw)
            return
        if tag in IGNORED or not self.body:return
        if len(self.nodes)>=N:
            self.overflow=True;return
        parent=self.stack[-1][1] if self.stack else -1
        i=len(self.nodes)
        self.nodes.append([tag,a,raw,parent,""])
        if tag=="svg":
            self.skip.append("svg");return
        if tag not in VOID:self.stack.append((tag,i))
    def handle_startendtag(self,tag,attrs):
        self.handle_starttag(tag,attrs)
        if tag not in VOID:self.handle_endtag(tag)
    def handle_data(self,s):
        if self.capture is not None:self.capture[2].append(s);return
        if not self.skip and self.body and self.stack:
            n=self.nodes[self.stack[-1][1]]
            n[4]+=" ".join(s.split())
            if len(n[4])>2048:n[4]=n[4][:2048]
    def handle_endtag(self,tag):
        if self.skip:
            if tag==self.skip[-1]:self.skip.pop()
            return
        if tag=="script" and self.capture is not None:
            a,raw,chunks,parent_ref,before=self.capture;self.capture=None
            t=(a.get("type") or "").lower();src=a.get("src") or "";body="".join(chunks)
            if t=="importmap" and not self.importmap:self.importmap=body
            elif t in ("application/json","application/ld+json") and not src:self.data.append((raw,body,parent_ref,before))
            elif t in ("","module","text/javascript","application/javascript","text/ecmascript","application/ecmascript"):
                self.scripts.append((src,body,t=="module"))
                self.script_meta.append((raw,parent_ref,before))
            return
        if tag=="body":self.body=False;return
        for i in range(len(self.stack)-1,-1,-1):
            if self.stack[i][0]==tag:
                self.stack=self.stack[:i];return
    def make(self,url):
        job=Input();job.document_url=fit(url,2048);job.viewport=1024;job.viewport_height=768;job.epoch_seconds=int(time.time())
        job.page.count=len(self.nodes)
        for i,(tag,a,raw,parent,text) in enumerate(self.nodes):
            n=job.page.nodes[i];n.id=fit(a.get("id") or "",32);n.klass=fit(a.get("class") or "",256);n.tag=fit(tag,32);n.text=fit(text,224);n.parent=parent;n.hidden=int("hidden" in a)
            job.attrs[i].value=fit(raw,384)
            job.inline_styles[i].value=fit(a.get("style") or "",384)
            # Geometry unavailable without FalconOS renderer: do not invent boxes.
        for i,raw in enumerate(self.roots):job.root_attrs[i].value=fit(raw,512)
        for i,raw in enumerate(self.metas):job.meta_attrs[i].value=fit(raw,384)
        job.meta_count=len(self.metas)
        if self.importmap:
            data=self.importmap.encode()
            if len(data)>=64*1024:raise RuntimeError("import map too large")
            job.import_map=data;job.import_map_size=len(data)
        for raw,body,parent_ref,before in self.data:
            b=body.encode()
            if job.data_count>=32 or len(b)>256*1024-job.data_used:raise RuntimeError("JSON scripts exceed native IPC bounds")
            d=job.data_scripts[job.data_count];d.offset=job.data_used;d.size=len(b);d.parent_ref=parent_ref;d.before=before;d.attrs=fit(raw,512)
            put(job,"data_pool",job.data_used,b,256*1024);job.data_used+=len(b);job.data_count+=1
        return job

class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self,*args,**kwargs):return None
opener=build_opener(NoRedirect())
cache={}
def allowed(url,hosts):
    u=urlsplit(url)
    return u.scheme=="https" and u.hostname in hosts and u.port in (None,443) and not u.username and not u.password and not u.fragment
def request(url,hosts,limit,accept_error=False):
    if not allowed(url,hosts):raise RuntimeError("Denied external URL "+urlsplit(url).netloc)
    key=(url,limit,accept_error)
    if key in cache:return cache[key]
    req=Request(url,headers={"User-Agent":"Mozilla/5.0 FalconOS-QuickJS-Preflight","Accept-Encoding":"identity","Accept":"*/*"})
    try:r=opener.open(req,timeout=12)
    except HTTPError as e:
        if not accept_error or 300<=e.code<400:raise
        r=e
    with r:
        data=r.read(limit+1);status=r.status;mime=r.headers.get("Content-Type","")
    if len(data)>limit:raise RuntimeError("Response exceeds preflight capacity")
    result=(status,mime,data);cache[key]=result;return result
def classic_redirect(base,location,hosts):
    if not location or any(ord(c)<33 or ord(c)>126 or c=="\\" for c in location):
        raise RuntimeError("Invalid classic redirect")
    target=urljoin(base,location).split("#",1)[0]
    if not allowed(target,hosts) or urlsplit(base).hostname!=urlsplit(target).hostname:
        raise RuntimeError("Unsafe classic redirect")
    return target

def classic_request(url,hosts,limit):
    current=url
    for hop in range(6):
        if not allowed(current,hosts):raise RuntimeError("Denied classic script URL")
        try:
            return current,request(current,hosts,limit)
        except HTTPError as exc:
            if exc.code not in (301,302,303,307,308):raise
            location=exc.headers.get("Location");exc.close()
            if hop==5:raise RuntimeError("Classic redirect limit")
            current=classic_redirect(current,location,hosts)
    raise RuntimeError("Classic redirect limit")

def add_module(job,url,hosts,classic=False):
    if job.module_count>=120 or any(job.modules[i].url.decode()==url for i in range(job.module_count)):raise RuntimeError("Repeated module or module count limit")
    limit=8*1024*1024-job.pool_used-1
    if classic:
        url,(_,mime,data)=classic_request(url,hosts,limit)
        job.root=fit(url,2048)
    else:
        _,mime,data=request(url,hosts,limit)
    if not any(t in mime.lower() for t in ("javascript","ecmascript")):raise RuntimeError("Invalid module MIME "+mime)
    if not data or b"\0" in data:raise RuntimeError("Empty or invalid module source")
    m=job.modules[job.module_count];m.url=fit(url,2048);m.offset=job.pool_used;m.size=len(data)
    put(job,"pool",job.pool_used,data+b"\0",8*1024*1024);job.pool_used+=len(data)+1;job.module_count+=1
def add_fetch(job,url,origin):
    if not allowed(url,{origin}) or job.fetch_count>=8 or any(job.fetches[i].url.decode()==url for i in range(job.fetch_count)):raise RuntimeError("Fetch policy or replay limit")
    f=job.fetches[job.fetch_count];f.url=fit(url,2048);f.offset=job.fetch_used
    try:
        status,mime,data=request(url,{origin},512*1024-job.fetch_used,True)
    except Exception:
        status,mime,data=0,"",b""
    f.status=status;f.content_type=fit(mime,128);f.size=len(data)
    put(job,"fetch_pool",job.fetch_used,data,512*1024);job.fetch_used+=len(data);job.fetch_count+=1
def group_scripts(scripts):
    # Match the native parser: preserve barriers for classic/inline roots.
    groups=[]
    for i,(src,text,module) in enumerate(scripts):
        if not src and not text.strip():continue
        if module and src and groups and all(x[3] and x[1] for x in groups[-1]):
            groups[-1].append((i,src,text,module))
        else:groups.append([(i,src,text,module)])
    return groups

def run(binary,url,fixtures,extra_hosts=(),allow_static=False):
    origin=urlsplit(url).hostname;hosts={origin,*extra_hosts}
    if origin=="github.com":hosts.add("github.githubassets.com")
    _,_,body=request(url,hosts,4*1024*1024)
    doc=Snapshot();doc.feed(body.decode("utf-8","replace"));doc.close()
    if doc.overflow or not doc.nodes:raise RuntimeError("Host snapshot incomplete")
    if not doc.scripts:
        if allow_static:return {"url":url,"nodes":len(doc.nodes),"scripts":0,"status":"STATIC_ONLY","limitations":"HTML parsed; no JS or visual compatibility claimed"}
        raise RuntimeError("Host snapshot has no scripts")
    print("PUBLIC PAGE",url,"nodes",len(doc.nodes),"scripts",len(doc.scripts),flush=True)
    failures=[];results=[]
    with tempfile.TemporaryDirectory() as tmp:
        file=Path(tmp)/"snapshot.bin"
        for group in group_scripts(doc.scripts):
            idx,src,text,module=group[0];job=None
            roots=[urljoin(url,x[1]) if x[1] else url for x in group]
            try:
                job=doc.make(url);job.module=int(module)
                if len(group)>1:
                    job.root=fit(url,2048);job.external_root=0
                    for u in dict.fromkeys(roots):add_module(job,u,hosts)
                    b=("\n".join("import "+json.dumps(u)+";" for u in roots)).encode()
                    if len(b)>=256*1024:raise RuntimeError("Module root list capacity")
                    job.source=b;job.size=len(b)
                else:
                    job.root=fit(roots[0],2048);job.external_root=int(bool(src))
                    raw,parent_ref,before=doc.script_meta[idx]
                    if not module and job.data_count<32 and len(raw.encode())<512:
                        d=job.data_scripts[job.data_count];d.offset=job.data_used;d.size=0;d.parent_ref=parent_ref;d.before=before;d.attrs=fit(raw,512)
                        job.data_count+=1;job.current_script=job.data_count
                    if src:
                        # Classic anonymous roots may follow same-host HTTPS
                        # redirects; modules still use the original strict path.
                        attrs=raw.lower()
                        classic=not module and not any(k in attrs for k in ("crossorigin","integrity"))
                        add_module(job,job.root.decode(),hosts,classic)
                    else:
                        b=text.encode()
                        if len(b)>256*1024:raise RuntimeError("Inline script capacity")
                        job.source=b;job.size=len(b)
                for attempt in range(129):
                    file.write_bytes(bytes(job))
                    result_file=Path(tmp)/"result.bin"
                    r=subprocess.run([binary,"--snapshot",str(file),str(result_file)],capture_output=True,text=True,timeout=30)
                    out=r.stdout.strip()
                    if r.returncode==0 and out.startswith("PASS "):
                        result=Output.from_buffer_copy(result_file.read_bytes())
                        changed=[j for j in range(result.page.count) if result.style_off[j]]
                        report={"index":idx,"roots":roots,"modules":job.module_count,"status":"PASS","elapsed":out,"style_changes":len(changed),"class_changes":sum(job.page.nodes[j].klass!=result.page.nodes[j].klass for j in range(min(job.page.count,result.page.count)))}
                        if fixtures is not None:
                            fixtures.mkdir(parents=True,exist_ok=True)
                            (fixtures/f"{origin}-{idx}.bin").write_bytes(bytes(job))
                            (fixtures/f"{origin}-{idx}.output.bin").write_bytes(bytes(result))
                        results.append(report);break
                    if r.returncode==10 and out.startswith("NEED_MODULE "):add_module(job,out.split(" ",1)[1],hosts);continue
                    if r.returncode==11 and out.startswith("NEED_FETCH "):add_fetch(job,out.split(" ",1)[1],origin);continue
                    raise RuntimeError((r.stderr.strip() or out or "worker exit "+str(r.returncode))[:1500])
                else:raise RuntimeError("Graph replay ceiling")
            except Exception as e:
                failure={"index":idx,"roots":roots,"error":str(e)}
                # A bounded excerpt around the first public script exception
                # locates the actual missing API instead of guessing from a count.
                import re
                match=re.search(r"(https://[^\s|()]+\.js):(\d+):(\d+)",str(e))
                if match:
                    js,line,col=match.groups()
                    for (u,_limit,_accept),(_status,_mime,data) in cache.items():
                        if u!=js:continue
                        lines=data.decode("utf-8","replace").splitlines()
                        if 0<int(line)<=len(lines):
                            c=max(0,int(col)-1)
                            failure["exception_context"]=lines[int(line)-1][max(0,c-110):c+110]
                        break
                # Capture only anonymous, public page inputs; no browser cookie or credentials.
                if job is not None and not job.cookie and fixtures is not None:
                    name=f"{origin}-{idx}.bin"
                    fixtures.mkdir(parents=True,exist_ok=True)
                    (fixtures/name).write_bytes(bytes(job))
                    failure["offline_fixture"]=name
                failures.append(failure)
            print(json.dumps((results[-1] if results and results[-1]["index"]==idx else failures[-1]),ensure_ascii=True),flush=True)
    return {"url":url,"nodes":len(doc.nodes),"scripts":len(doc.scripts),"results":results,"failures":failures,"status":"FAIL" if failures else "PASS","limitations":"Grouped initial module execution on host DOM approximation; no native CSS layout or QEMU"}
# Fixed, anonymous public targets. A diagnostic result is not an ISO gate.
DIAGNOSTIC_SITES={
    "youtube":("https://www.youtube.com/",("www.gstatic.com","s.ytimg.com","i.ytimg.com","fonts.gstatic.com","yt3.ggpht.com")),
    "wikipedia":("https://en.wikipedia.org/wiki/Computer",("upload.wikimedia.org","meta.wikimedia.org","wikimedia.org")),
    "python":("https://www.python.org/",("www.python.org","ajax.googleapis.com","cdn.jsdelivr.net","use.fontawesome.com")),
    "mozilla":("https://www.mozilla.org/en-US/",("www.mozilla.org","assets.mozilla.net","www.googletagmanager.com")),
    "mdn":("https://developer.mozilla.org/en-US/",("developer.mozilla.org","interactive-examples.mdn.mozilla.net")),
    "w3c":("https://www.w3.org/",("www.w3.org",)),
    "hackernews":("https://news.ycombinator.com/",("news.ycombinator.com",)),
    "rust":("https://www.rust-lang.org/",("www.rust-lang.org","static.rust-lang.org","rust-lang.github.io")),
    "stackoverflow":("https://stackoverflow.com/",("cdn.sstatic.net","stacks.stackoverflow.com")),
    "falcon-publish":("https://publish.falconos.tech/",("challenges.cloudflare.com",)),
    "gokhanlab-olimpiyat":("https://olimpiyat.gokhanlab.com/",()),
}
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("binary");p.add_argument("--report",default="build/falco-preflight.json");p.add_argument("--fixtures",type=Path,default=None);p.add_argument("--diagnostic-site",choices=DIAGNOSTIC_SITES);a=p.parse_args()
    binary=str(Path(a.binary).resolve())
    if int(subprocess.check_output([binary,"--abi"],text=True))!=C.sizeof(Input):raise SystemExit("QuickJS ABI size mismatch")
    reports=[]
    targets=[DIAGNOSTIC_SITES[a.diagnostic_site]] if a.diagnostic_site else [("https://falconos.tech/",()),("https://github.com/",())]
    for url,hosts in targets:
        try:reports.append(run(binary,url,a.fixtures,hosts,bool(a.diagnostic_site)))
        except Exception as e:reports.append({"url":url,"status":"FAIL","error":str(e)})
    Path(a.report).write_text(json.dumps(reports,indent=2));print(json.dumps(reports,indent=2))
    raise SystemExit(0 if all(r["status"]=="PASS" for r in reports) else 1)
