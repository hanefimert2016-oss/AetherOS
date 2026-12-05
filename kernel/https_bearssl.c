/* Optional guest-native HTTPS over BearSSL TLS 1.2 and FalconOS TCP.
 *
 * Fail closed unless:
 * - BearSSL is explicitly compiled and an audited CA bundle is embedded;
 * - CPU RDRAND provides 256 bits of entropy, else NO TLS attempt;
 * - RTC time is plausibly valid, and BearSSL validates X.509 + hostname;
 * - Complete Content-Length authenticated HTTP response fits output.
 *
 * Neither plaintext HTTP nor COM1 host bridge is an HTTPS substitute.
 */
#include "falcon.h"
#include "falco_http.h"
#include "fmail_core.h"
#ifdef FALCON_BEARSSL
#include "bearssl.h"
/* Keep third-party standard headers in the TLS translation unit, whose
 * dedicated Makefile rule permits them. The freestanding DOM code uses
 * only FalconOS types. */
bool native_https_sri_hash(u32 bits,const void*data,u32 size,u8*out){
    if(!data||!out)return false;
    if(bits==384){br_sha384_context ctx;br_sha384_init(&ctx);br_sha384_update(&ctx,data,size);br_sha384_out(&ctx,out);return true;}
    if(bits==512){br_sha512_context ctx;br_sha512_init(&ctx);br_sha512_update(&ctx,data,size);br_sha512_out(&ctx,out);return true;}
    return false;
}
/* No Linux /dev/urandom exists inside FalconOS. Randomness is injected
 * explicitly after CPU RDRAND health/capability checks, before TLS reset. */
br_prng_seeder br_prng_seeder_system(const char **name){
    if(name)*name="falcon-rdrand-explicit";
    return (br_prng_seeder)0;
}


extern const br_x509_trust_anchor falcon_tls_anchors[];
extern const size_t falcon_tls_anchor_count;
static br_ssl_client_context CLIENT;
static br_x509_minimal_context X509;
static br_sslio_context SSLIO;
static unsigned char IO_BUFFER[BR_SSL_BUFSIZE_BIDI];
static const char *last_status="Native TLS not attempted";
static u32 last_tls_error, last_complete_bytes;
static fh_frame_policy last_frame;
static bool last_frame_ready;
bool native_https_frame_policy(fh_frame_policy*out){if(!out||!last_frame_ready)return false;*out=last_frame;return true;}
static char redirect_url[FH_URL],effective_url[FH_URL];
static char module_origin[224];static bool module_same_origin,browser_io,fetch_io,classic_io;
static u32 fetch_status;static char fetch_type[128];
/* Dedicated, enum-routed mail requests; never available to web JS. */
static bool mail_io,mail_post,mail_auth;
static u32 mail_op,mail_bytes;
static const char *mail_token,*mail_body;
static https_stream_begin_fn stream_begin;
static https_stream_data_fn stream_data;
static void *stream_context;
const char *native_https_effective_url(void){return effective_url;}
u32 native_https_response_size(void){return last_complete_bytes;}
const char *native_https_status(void){return last_status;}
u32 native_https_tls_error(void){return last_tls_error;}

static bool cpu_random(unsigned char out[32]){
    u32 eax=1,ebx,ecx,edx;
    __asm__ volatile("cpuid":"+a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx));
    if(!(ecx&(1u<<30)))return false; /* RDRAND unsupported: refuse TLS */
    for(u32 i=0;i<8;i++){
        u32 value=0;
        bool got=false;
        for(u32 attempt=0;attempt<16;attempt++){
            unsigned char carry;
            __asm__ volatile("rdrand %0; setc %1":"=r"(value),"=qm"(carry));
            if(carry){got=true;break;}
        }
        if(!got)return false;
        out[i*4]=(u8)value;
        out[i*4+1]=(u8)(value>>8);
        out[i*4+2]=(u8)(value>>16);
        out[i*4+3]=(u8)(value>>24);
    }
    return true;
}
static bool cert_time(u32 *day,u32 *sec){
    rtc_time_t t;rtc_now(&t);
    if(t.year<2024||t.year>2099||t.month<1||t.month>12||
       t.day<1||t.day>31||t.hour>23||t.min>59||t.sec>59)return false;
    u32 y=t.year;
    u32 days=365u*y+(y+3)/4-(y+99)/100+(y+399)/400;
    const u8 lengths[12]={31,28,31,30,31,30,31,31,30,31,30,31};
    for(u32 i=1;i<t.month;i++){
        days+=lengths[i-1];
        if(i==2 && (y%4==0&&(y%100!=0||y%400==0)))days++;
    }
    days+=(u32)t.day-1u;
    *day=days;
    *sec=(u32)t.hour*3600u+(u32)t.min*60u+t.sec;
    return true;
}
static int tcp_read_cb(void *ctx,unsigned char *dest,size_t len){
    (void)ctx;
    if(!len)return -1;
    u32 n=(u32)(len>4096?4096:len);
    int got=native_tcp_read(dest,n,browser_io&&!mail_io?3000u:1000u);
#if defined(FALCON_QEMU_TLS_TEST) || defined(FALCON_QEMU_TLS_PUBLIC_TEST)
    outb(0xE9,got>0?'r':got==0?'0':'!');
#endif
    return got;
}
static int tcp_write_cb(void *ctx,const unsigned char *data,size_t len){
    (void)ctx;
    if(!len)return -1;
    u32 n=(u32)(len>4096?4096:len);
    int written=native_tcp_write(data,n);
#if defined(FALCON_QEMU_TLS_TEST) || defined(FALCON_QEMU_TLS_PUBLIC_TEST)
    outb(0xE9,written>0?'w':'?');
#endif
    return written;
}
static bool valid_host(const char *host){
    if(!host)return false;
    u32 count=0;
    for(;host[count];count++){
        char c=host[count];
        if(count>=200 ||
           !((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
             (c>='0'&&c<='9')||c=='-'||c=='.'))return false;
    }
    return count>0 && host[0]!='.' && host[count-1]!='.';
}
static bool valid_path(const char *path) {
    if(!path || path[0]!='/')return false;
    for(u32 i=0;path[i];i++){
        if(i>=FH_PATH-1u || path[i]<33 || path[i]>126||path[i]=='\\')return false;
    }
    return true;
}
/* Stream an exact-length entity after the same verified TLS handshake.
 * Redirects are handled only before a sink is opened. No body-sized buffer. */
static bool read_stream(void){
    static char head[8192];static u8 data[5120];static fh_info info;
    u32 n=0;i32 state=FH_MORE;
    while(n<sizeof head&&state==FH_MORE){
        int got=br_sslio_read(&SSLIO,head+n,sizeof head-n);if(got<1)break;
        n+=(u32)got;state=fh_headers(head,n,&info);
    }
    if(state==FH_REDIRECT){k_strcpy(redirect_url,info.location);last_status="HTTPS: redirect";return false;}
    if(state!=FH_DONE||!info.length||info.chunked||n-info.head>info.len){
        last_status="Large download requires exact Content-Length and identity encoding";return false;
    }
    if(!stream_begin(info.len,stream_context)){last_status="Download storage unavailable or file too large";return false;}
    u32 received=n-info.head;
    if(received&&!stream_data((const u8*)head+info.head,received,stream_context)){last_status="Download cancelled or storage write failed";return false;}
    while(received<info.len){
        u32 want=info.len-received;if(want>sizeof data)want=sizeof data;
        int got=br_sslio_read(&SSLIO,data,want);
        if(got<1||!native_net_ready()){last_status="Download interrupted; incomplete file not committed";return false;}
        if(!stream_data(data,(u32)got,stream_context)){last_status="Download cancelled or storage write failed";return false;}
        received+=(u32)got;
    }last_status="HTTPS: streamed complete authenticated entity";return true;
}
typedef struct {const char*token,*body;u32 bytes;} review_post_t;
static bool https_request(const char *host,const char *path,char *result,u32 cap,
                          const u8 *override_addr,u16 dest_port,bool allow_preview,bool browser_mode,const review_post_t*review){
    last_frame_ready=false;last_tls_error=0;last_complete_bytes=0;redirect_url[0]=0;last_status="HTTPS: invalid request or missing CA roots";
    if(result && cap)result[0]=0;
    if(!result||cap<128||cap>(browser_mode?FH_BROWSER_RAW:FH_RAW)||!valid_host(host)||!valid_path(path) ||
       falcon_tls_anchor_count==0){
#ifdef FALCON_QEMU_TLS_PUBLIC_TEST
        outb(0xE9,'v');
#endif
        return false;
    }
    if(!native_net_ready()){last_status="HTTPS: network link is down";return false;}
    unsigned char entropy[32]={0};
    u32 days=0,seconds=0;
    if(!cert_time(&days,&seconds)){
        last_status="HTTPS: invalid RTC date/time; check BIOS clock";
        return false;
    }
    if(!cpu_random(entropy)){
        k_explicit_bzero(entropy,sizeof entropy);
        last_status="HTTPS: secure random source unavailable";
#ifdef FALCON_QEMU_TLS_PUBLIC_TEST
        outb(0xE9,'t');
#endif
        return false;
    }
#if defined(FALCON_QEMU_TLS_TEST) || defined(FALCON_QEMU_TLS_PUBLIC_TEST)
    outb(0xE9,'R'); /* RNG + RTC */
#endif
    u8 addr[4];
    if(override_addr)k_memcpy(addr,override_addr,4);
    else if(!native_net_dns_query(host,addr)){
        k_explicit_bzero(entropy,sizeof entropy);
        last_status="HTTPS: DNS lookup failed";
#ifdef FALCON_QEMU_TLS_PUBLIC_TEST
        outb(0xE9,'d');
#endif
        return false;
    }
    if(!native_tcp_connect(addr,dest_port)){
        k_explicit_bzero(entropy,sizeof entropy);
        last_status="HTTPS: TCP connection failed";
#ifdef FALCON_QEMU_TLS_PUBLIC_TEST
        outb(0xE9,'c');
#endif
        return false;
    }
#if defined(FALCON_QEMU_TLS_TEST) || defined(FALCON_QEMU_TLS_PUBLIC_TEST)
    outb(0xE9,'C'); /* native TCP connected */
#endif
    bool result_ok=false;browser_io=browser_mode;
    static char request[FM_TOKEN_CAP+FH_URL+1024u];
    u32 received=0;
    last_status="HTTPS: TLS handshake or certificate check failed";
    br_ssl_client_init_full(&CLIENT,&X509,falcon_tls_anchors,falcon_tls_anchor_count);
    /* FalconOS has no saved/restored SSE/AVX state or full FPU initialization.
     * BearSSL's init_full() may auto-detect host AES-NI / PCLMUL / SSE2 and
     * then raise #UD when the TLS Finished record activates encryption.
     * Pin every hardware-selected record cipher to an audited constant-time
     * portable implementation until the kernel has correct FPU context and
     * interrupt-safe SIMD handling. NEVER weaken certificate verification.
     */
    br_ssl_engine_set_aes_cbc(&CLIENT.eng,
        &br_aes_ct64_cbcenc_vtable,&br_aes_ct64_cbcdec_vtable);
    br_ssl_engine_set_aes_ctr(&CLIENT.eng,&br_aes_ct64_ctr_vtable);
    br_ssl_engine_set_ghash(&CLIENT.eng,br_ghash_ctmul64);
    br_ssl_engine_set_chacha20(&CLIENT.eng,br_chacha20_ct_run);
    br_ssl_engine_set_poly1305(&CLIENT.eng,br_poly1305_ctmul_run);
    br_x509_minimal_set_time(&X509,days,seconds);
    br_ssl_engine_inject_entropy(&CLIENT.eng,entropy,sizeof entropy);
    k_explicit_bzero(entropy,sizeof entropy);
    br_ssl_engine_set_buffer(&CLIENT.eng,IO_BUFFER,sizeof IO_BUFFER,1);
    if(!br_ssl_client_reset(&CLIENT,host,0))goto end;
#if defined(FALCON_QEMU_TLS_TEST) || defined(FALCON_QEMU_TLS_PUBLIC_TEST)
    outb(0xE9,'S'); /* TLS context ready */
#endif
    br_sslio_init(&SSLIO,&CLIENT.eng,tcp_read_cb,NULL,tcp_write_cb,NULL);
    u32 at=0;
    const char*p=(review||(mail_io&&mail_post))?"POST ":"GET ";
    const char*middle=browser_mode||review?" HTTP/1.1\r\nHost: ":" HTTP/1.0\r\nHost: ";
    const char*suffix=review?"\r\nUser-Agent: FalconOS-Codedium/2\r\nAccept: application/json\r\nContent-Type: application/json\r\nAccept-Encoding: identity\r\nConnection: close\r\nAuthorization: Bearer ":browser_mode?"\r\nUser-Agent: FalconOS-Falco/15\r\nAccept: */*\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n":"\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n";
    char len_header[192]="";
    if(review){char number[16];k_itoa(review->bytes,number,10);k_strcpy(len_header,"\r\nContent-Length: ");k_strcat(len_header,number);k_strcat(len_header,"\r\n\r\n");}
    if(mail_io){suffix=mail_auth?"\r\nUser-Agent: FalconOS-Fmail/1\r\nAccept: application/json\r\nAccept-Encoding: identity\r\nConnection: close\r\nAuthorization: Bearer ":"\r\nUser-Agent: FalconOS-Fmail/1\r\nAccept: application/json\r\nAccept-Encoding: identity\r\nConnection: close";
        len_header[0]=0;
        if(mail_op==FM_MS_MESSAGE)k_strcpy(len_header,"\r\nPrefer: outlook.body-content-type=\"text\"");
    }
    if(classic_io)suffix="\r\nUser-Agent: FalconOS-Falco/16\r\nAccept: text/javascript, application/javascript, */*;q=0.1\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n";
    if(module_origin[0])suffix="\r\nUser-Agent: FalconOS-Falco/16\r\nAccept: text/javascript, application/javascript, */*;q=0.1\r\nOrigin: ";
    if(mail_io){if(mail_post){char number[16];k_itoa(mail_bytes,number,10);k_strcat(len_header,mail_auth?"\r\nContent-Type: application/json":"\r\nContent-Type: application/x-www-form-urlencoded");k_strcat(len_header,"\r\nContent-Length: ");k_strcat(len_header,number);}k_strcat(len_header,"\r\n\r\n");}
    const char*pieces[]={p,path,middle,host,suffix,review?review->token:mail_io&&mail_auth?mail_token:"",len_header,module_origin,
        module_origin[0]?"\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n":""};
    for(unsigned j=0;j<sizeof pieces/sizeof pieces[0];j++)
        for(u32 i=0;pieces[j][i];i++){
            if(at>=sizeof request){last_status="HTTPS: request too long";goto end;}
            request[at++]=pieces[j][i];
        }
#if defined(FALCON_QEMU_TLS_TEST) || defined(FALCON_QEMU_TLS_PUBLIC_TEST)
    outb(0xE9,'W'); /* initiating HTTPS request / TLS handshake */
#endif
    if(br_sslio_write_all(&SSLIO,request,at)<0)goto end;
    k_explicit_bzero(request,sizeof request);
    if(review&&br_sslio_write_all(&SSLIO,review->body,review->bytes)<0)goto end;
    if(mail_io&&mail_post&&br_sslio_write_all(&SSLIO,mail_body,mail_bytes)<0)goto end;
    if(br_sslio_flush(&SSLIO)<0)goto end;
#if defined(FALCON_QEMU_TLS_TEST) || defined(FALCON_QEMU_TLS_PUBLIC_TEST)
    outb(0xE9,'X'); /* TLS write+flush succeeded */
#endif
    if(stream_begin&&stream_data){result_ok=read_stream();goto end;}
    last_status="HTTPS: incomplete or unsupported HTTP response";
    static fh_info info;k_memset(&info,0,sizeof info);fh_progress progress={0};u32 informational=0;i32 framing=FH_MORE;u32 started=pit_ms();bool clean_close=false;
    for(u32 i=0;i<(browser_mode?16384u:4096u)&&received+1<cap;i++){
        if((mail_io&&pit_ms()-started>20000u)||(!browser_mode&&pit_ms()-started>60000u)){last_status="HTTPS: response time limit";break;}
        int n=br_sslio_read(&SSLIO,result+received,cap-received-1u);
        if(n<1){clean_close=br_ssl_engine_current_state(&CLIENT.eng)==BR_SSL_CLOSED&&br_ssl_engine_last_error(&CLIENT.eng)==0;break;}
        received+=(u32)n;result[received]=0;
        for(;;){
            framing=fetch_io?fh_fetch_progress(result,received,&info,&progress):browser_mode?fh_browser_progress(result,received,&info,&progress):fh_parse_expected(result,received,&info,review?201:200);
            if(framing!=FH_INTERIM)break;
            if(++informational>8||!info.head||info.head>received){framing=FH_BAD;break;}
            u32 rest=received-info.head;
            for(u32 j=0;j<rest;j++)result[j]=result[info.head+j];
            received=rest;result[received]=0;k_memset(&progress,0,sizeof progress);k_memset(&info,0,sizeof info);
        }
        if(classic_io&&info.head&&info.code==200&&(!info.mime_seen||!info.js_mime)){
            last_status="Falco classic script: invalid JavaScript MIME";framing=FH_BAD;break;
        }
        if(module_origin[0]&&info.head&&info.code==200&&!fh_module_allowed(&info,module_origin,module_same_origin)){
            last_status="Falco module: JavaScript MIME or CORS denied";framing=FH_BAD;break;
        }
        if(framing==FH_STATUS){
            static char status[64];char code[16];k_itoa(info.code,code,10);k_strcpy(status,"HTTPS: server returned HTTP ");k_strcat(status,code);
            last_status=status;break;
        }
        if(framing==FH_REDIRECT){k_strcpy(redirect_url,info.location);last_status="HTTPS: redirect";break;}
        if(framing==FH_BAD){
            if(review){
                if(info.code==401)last_status="Publish: expired or invalid submission code (401)";
                else if(info.code==403||info.code==404)last_status="Publish: review service unavailable or denied (403/404)";
                else if(info.code==409)last_status="Publish: package already submitted (409)";
                else if(info.code==422)last_status="Publish: invalid submission (422)";
                else if(info.code==502||info.code==503)last_status="Publish: review service unavailable; check existing review before retry";
                else if(info.code==429)last_status="Publish: API rate limited (429)";
                else last_status="Publish: API rejected request or invalid response";
            }else if(browser_mode&&info.error==FH_ERR_BODY)last_status="Falco: response length invalid or exceeds 8 MiB";
            else if(browser_mode&&info.error==FH_ERR_ENCODING)last_status="Falco: server ignored identity encoding; compression unsupported";
            else if(browser_mode&&info.error==FH_ERR_CHUNK)last_status="Falco: malformed or oversized HTTP chunks";
            else if(browser_mode&&info.error==FH_ERR_HEADER)last_status="Falco: invalid or oversized HTTP headers (64 KiB)";
            else last_status="HTTPS: invalid HTTP framing or body limit";
            break;
        }
        if(framing==FH_DONE){result_ok=fetch_io?fh_fetch_finish(result,&received,cap,&info,false):browser_mode?fh_browser_finish(result,&received,cap,&info):fh_finish(result,&received,cap,&info);if(result_ok)last_complete_bytes=received;break;}
    }
    /* HTTP/1.x permits close-delimited bodies. Accept them ONLY for
     * ordinary browser resources and ONLY after the TLS peer authenticated
     * the end of its stream with close_notify. TCP FIN, timeout, truncation,
     * invalid framing and incomplete explicit lengths are still rejected. */
    if(!result_ok&&browser_mode&&framing==FH_MORE&&clean_close&&
       (fetch_io?fh_fetch_finish(result,&received,cap,&info,true):fh_browser_finish_tls_close(result,&received,cap,true))){
        result_ok=true;last_complete_bytes=received;
    }
    if(!result_ok&&framing==FH_MORE){
        if(received+1>=cap)last_status="HTTPS: response exceeds buffer limit";
        else if(browser_mode||pit_ms()-started<=60000u){
            if(!info.head)last_status="HTTPS: incomplete HTTP headers";
            else if(info.length)last_status="HTTPS: incomplete Content-Length body";
            else if(info.chunked)last_status="HTTPS: incomplete chunked body";
            else last_status="HTTPS: unframed body without authenticated completion";
        }
    }
#ifdef FALCON_QEMU_BROWSER_TEST
    if(browser_mode){
        char number[16];const char*tag="\nHTTP:bytes=";while(*tag)outb(0xe9,(u8)*tag++);
        k_itoa(received,number,10);for(u32 j=0;number[j];j++)outb(0xe9,(u8)number[j]);
        tag=" header=";while(*tag)outb(0xe9,(u8)*tag++);
        k_itoa(info.head,number,10);for(u32 j=0;number[j];j++)outb(0xe9,(u8)number[j]);
        tag=" expected=";while(*tag)outb(0xe9,(u8)*tag++);
        k_itoa(info.len,number,10);for(u32 j=0;number[j];j++)outb(0xe9,(u8)number[j]);
        tag=" length/chunked/close/ok=";while(*tag)outb(0xe9,(u8)*tag++);
        outb(0xe9,info.length?'1':'0');outb(0xe9,info.chunked?'1':'0');outb(0xe9,clean_close?'1':'0');outb(0xe9,result_ok?'1':'0');outb(0xe9,'\n');
    }
#endif
    /* Preview-only: never use incomplete content as a downloadable file. */
    if(!result_ok&&allow_preview&&framing==FH_MORE&&received>0){
        framing=fh_parse(result,received,&info);
        if(framing==FH_MORE&&info.head&&info.code==200&&info.identity&&!info.chunked&&received>info.head)result_ok=true;
    }
    if(result_ok&&browser_mode&&!fetch_io&&!classic_io&&!module_origin[0]&&last_complete_bytes){last_frame=info.frame;last_frame_ready=true;}
    if(result_ok){last_status=review?"Publish: GitHub review created":"HTTPS: native TLS verified";if(fetch_io){fetch_status=info.code;k_strcpy(fetch_type,info.content_type);}}
end:
    k_explicit_bzero(request,sizeof request);
    last_tls_error=(u32)br_ssl_engine_last_error(&CLIENT.eng);
    if(!result_ok&&last_tls_error&&!redirect_url[0])last_status="HTTPS: TLS transport or certificate validation failed";
#ifdef FALCON_QEMU_TLS_PUBLIC_TEST
    /* Bounded, sanitized test-only HTTP response diagnostics. No secrets
     * should ever be logged in production builds. */
    if(!review&&!mail_io){outb(0xE9,'{');
    for(u32 j=0;j<received && j<420u;j++){
        u8 c=(u8)result[j];
        outb(0xE9,c=='\r'||c=='\n'?'|':
                     c>=32u&&c<=126u?c:'.');
    }
    outb(0xE9,'}');}
#endif
#if defined(FALCON_QEMU_TLS_TEST) || defined(FALCON_QEMU_TLS_PUBLIC_TEST)
    {
       unsigned e=(unsigned)br_ssl_engine_last_error(&CLIENT.eng);
       outb(0xE9,'e');outb(0xE9,(u8)('A'+(e&15u)));
       outb(0xE9,(u8)('A'+((e>>4)&15u)));
    }
#endif
    /* All TLS records are verified by BearSSL prior to becoming plaintext. */
#ifdef FALCON_QEMU_TLS_PUBLIC_TEST
    outb(0xE9,result_ok?'Y':'F');
#endif
    if(!result_ok)result[0]=0;
    native_tcp_close();browser_io=false;
    if(review||mail_io){k_explicit_bzero(&CLIENT,sizeof CLIENT);k_explicit_bzero(&X509,sizeof X509);k_explicit_bzero(&SSLIO,sizeof SSLIO);k_explicit_bzero(IO_BUFFER,sizeof IO_BUFFER);}
    return result_ok;
}
/* Private Fmail transport. A token can reach only graph.microsoft.com
 * and the device/refresh secret only login.microsoftonline.com. */
bool native_fmail_http(u32 op,const char*id,const char*token,const char*body,char*response,u32 cap,u32*status){
    char path[FH_PATH];const char*host;bool post,auth;
    if(status)*status=0;
    if(!status||!response||cap<128||cap>FM_HTTP_CAP||mail_io||fetch_io||classic_io||module_origin[0]||stream_begin||stream_data||
       !fm_target(op,id,path,sizeof path,&host,&post,&auth)||(auth&&!fm_bearer(token))||(!auth&&token)||
       (post&&(!body||!*body||k_strlen(body)>=FM_FORM_CAP))||(!post&&body))return false;
    mail_io=fetch_io=true;mail_post=post;mail_auth=auth;mail_op=op;mail_token=token;mail_body=body;mail_bytes=post?(u32)k_strlen(body):0;
    fetch_status=0;fetch_type[0]=0;effective_url[0]=0;
    bool ok=https_request(host,path,response,cap,NULL,443,false,true,NULL);
    *status=ok?fetch_status:0;
    mail_io=fetch_io=mail_post=mail_auth=false;mail_op=mail_bytes=0;mail_token=mail_body=0;redirect_url[0]=0;
    if(!ok||(*status!=202&&*status!=204&&(k_strncmp(fetch_type,"application/json",16)|| (fetch_type[16]&&fetch_type[16]!=';'&&fetch_type[16]!=' ')))){
        k_explicit_bzero(response,cap);*status=0;return false;
    }
    return true;
}
bool native_https_get(const char *host,const char *path,char *response,u32 capacity){
    effective_url[0]=0;return https_request(host,path,response,capacity,NULL,443,false,false,NULL);
}
/* Explicit browser path only: pinned app and OS update GETs never follow redirects. */
static bool https_follow_mode(const char *url,char *response,u32 capacity,bool preview,bool browser_mode){
    static char current[FH_URL],next[FH_URL],host[201],path[FH_PATH];
    effective_url[0]=0;
    if(!url||k_strlen(url)>=FH_URL||!fh_split(url,host,path)){last_status="HTTPS: invalid URL";return false;}
    k_strcpy(current,url);
    for(u32 hop=0;hop<=5;hop++){
        if(!fh_split(current,host,path)){last_status="HTTPS: invalid redirect";return false;}
        if(https_request(host,path,response,capacity,NULL,443,preview,browser_mode,NULL)){k_strcpy(effective_url,current);return true;}
        if(!redirect_url[0])return false;
        if(hop==5){last_status="HTTPS: redirect limit reached";return false;}
        if(!fh_resolve(current,redirect_url,next,sizeof next)){last_status="HTTPS: unsafe redirect blocked";return false;}k_strcpy(current,next);
    }return false;
}
bool native_https_follow(const char*url,char*response,u32 capacity,bool preview){
    return https_follow_mode(url,response,capacity,preview,false);
}
bool native_https_browser_follow(const char*url,char*response,u32 capacity){
    return https_follow_mode(url,response,capacity,false,true);
}
bool native_https_submit_review(const char*token,const char*body,u32 bytes,char*response,u32 capacity){
    effective_url[0]=0;
    if(!falcon_review_token_valid(token)||!body||!bytes||bytes>16384u||stream_begin||stream_data){last_status="Publish: invalid request";return false;}
    const review_post_t review={token,body,bytes};
    /* Fixed host/path, strict TLS + HTTP 201; no redirect or preview. */
    /* Proposed custom domain. Deployment must be configured separately.
     * Never follow a redirect carrying a one-time code. */
#ifndef FALCON_PUBLISH_HOST
#define FALCON_PUBLISH_HOST "publish.falconos.tech"
#endif
    return https_request(FALCON_PUBLISH_HOST,"/v1/reviews",response,capacity,NULL,443,false,false,&review);
}
/* Anonymous module GET: original document origin, no credentials or
 * redirects. Check authenticated headers before dechunking strips them. */
bool native_https_module_get(const char*document,const char*url,char*response,u32 capacity){
    static char host[201],path[FH_PATH],origin[201],origin_path[FH_PATH];
    if(module_origin[0]||stream_begin||!fh_split(document,origin,origin_path)||!fh_split(url,host,path))return false;
    k_strcpy(module_origin,"https://");k_strcat(module_origin,origin);module_same_origin=!k_strcmp(host,origin);
    bool ok=https_request(host,path,response,capacity,NULL,443,false,true,NULL);
    module_origin[0]=0;module_same_origin=false;return ok;
}
/* Anonymous classic script admitted by the caller's document CSP policy.
 * Never used for modules, crossorigin/SRI scripts, arbitrary JS fetch,
 * forms, packages or updates. Redirects cannot change host or scheme. */
bool native_https_classic_get(const char*document,const char*url,char*response,u32 capacity,char*final,u32 final_cap){
    static char host[201],path[FH_PATH],origin[201],origin_path[FH_PATH],current[FH_URL],next[FH_URL];
    if(!final||!final_cap)return false;final[0]=0;
    if(classic_io||module_origin[0]||fetch_io||stream_begin||stream_data||
       !fh_split(document,origin,origin_path)||!fh_split(url,host,path))return false;
    k_strcpy(current,url);classic_io=true;bool ok=false;
    for(u32 hop=0;hop<=5;hop++){
        if(!fh_split(current,host,path))break;
        if(https_request(host,path,response,capacity,NULL,443,false,true,NULL)){
            if((u32)k_strlen(current)<final_cap){k_strcpy(final,current);ok=true;}break;
        }
        if(!redirect_url[0])break;
        if(hop==5||!fh_same_host_redirect(current,redirect_url,next,sizeof next)){
            last_status="Falco classic script: unsafe or excessive redirect";break;
        }
        k_strcpy(current,next);
    }
    classic_io=false;return ok;
}
/* Read-only, same-origin anonymous HTTPS. Never forward credentials or
 * caller-controlled headers, never follow redirects in this broker. */
bool native_https_fetch_get(const char*document,const char*url,char*body,u32 capacity,u32*status,char*type){
    char origin[201],host[201],origin_path[FH_PATH],path[FH_PATH];
    if(!status||!type||fetch_io||module_origin[0]||stream_begin||stream_data||capacity>FH_FETCH_RAW||
       !fh_split(document,origin,origin_path)||!fh_split(url,host,path)||k_strcmp(origin,host))return false;
    fetch_io=true;fetch_status=0;fetch_type[0]=0;
    bool ok=https_request(host,path,body,capacity,NULL,443,false,true,NULL);
    fetch_io=false;*status=fetch_status;k_strcpy(type,fetch_type);
    return ok&&*status>=200u&&*status<=599u;
}
bool native_https_browser_get(const char*host,const char*path,char*response,u32 capacity){
    effective_url[0]=0;return https_request(host,path,response,capacity,NULL,443,false,true,NULL);
}
bool native_https_stream(const char*url,https_stream_begin_fn begin,https_stream_data_fn data,void*context){
    if(stream_begin||!begin||!data)return false;
    static char scratch[128];stream_begin=begin;stream_data=data;stream_context=context;
    bool ok=native_https_follow(url,scratch,sizeof scratch,false);
    stream_begin=0;stream_data=0;stream_context=0;return ok;
}
bool native_https_get_preview(const char *host,const char *path,
                              char *response,u32 capacity){
    /* Authentication is real, entity completeness is NOT guaranteed. */
    return https_request(host,path,response,capacity,NULL,443,true,false,NULL);
}
#if defined(FALCON_QEMU_TLS_TEST) || defined(FALCON_QEMU_TLS_PUBLIC_TEST)
bool native_https_ci_smoke(void){
    /* Override ONLY transport destination in CI. TLS SNI + X.509 hostname
     * validation still requires the leaf certificate for falcon.test. */
    const u8 qemu_host[4]={10,0,2,2};
    char response[256];
    bool ok=https_request("falcon.test","/falcon-test",response,sizeof response,
                          qemu_host,18443,false,false,NULL);
    return ok;
}
#endif
#endif /* FALCON_BEARSSL */
