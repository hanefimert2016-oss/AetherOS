/* FEXE/1 is a non-executable package that preserves original Windows PE
 * bytes. It is intentionally distinct from runnable FAPP/1. No PE mapping,
 * Windows import calls, or native execution occur in this module. */
#include "winpack.h"
static u16 le16(const u8*p){return(u16)(p[0]|((u16)p[1]<<8));}
static u32 le32(const u8*p){return(u32)p[0]|((u32)p[1]<<8)|((u32)p[2]<<16)|((u32)p[3]<<24);}
static void put32(u8*p,u32 v){for(u32 i=0;i<4;i++)p[i]=(u8)(v>>(8u*i));}
static bool equal(const u8*a,const u8*b,u32 n){u8 d=0;for(u32 i=0;i<n;i++)d|=a[i]^b[i];return d==0;}
static bool read_exact(winpack_read_fn rd,void*c,u32 off,u8*p,u32 n,u32 len){
    return rd&&off<=len&&n<=len-off&&rd(c,off,p,n)==(i32)n;
}
bool winpack_pe(winpack_read_fn rd,void*c,u32 len,pe_info_t*out){
    u8 dos[64],coff[24],opt[112],section[40];
    if(!out||!read_exact(rd,c,0,dos,64,len)||dos[0]!='M'||dos[1]!='Z')return false;
    u32 pe=le32(dos+60);if(pe<64||!read_exact(rd,c,pe,coff,24,len)||le32(coff)!=0x4550u)return false;
    u16 machine=le16(coff+4),count=le16(coff+6),optional=le16(coff+20),flags=le16(coff+22);
    if((machine!=0x14cu&&machine!=0x8664u)||!count||count>96||!(flags&2u)||(flags&0x2000u))return false;
    u32 op=pe+24u;if(optional<96||op>len||optional>len-op||!read_exact(rd,c,op,opt,96,len))return false;
    bool x64=machine==0x8664u;
    if(le16(opt)!=(x64?0x20bu:0x10bu)||optional<(x64?112u:96u))return false;
    u32 entry=le32(opt+16),image=le32(opt+56),heads=le32(opt+60);
    u16 subsystem=le16(opt+68);u32 table=op+optional;
    if(!entry||entry>=image||!heads||heads>len||table>len||count>(len-table)/40u)return false;
    if(table+count*40u>heads)return false;
    bool executable=false;
    for(u32 i=0;i<count;i++){
        if(!read_exact(rd,c,table+i*40u,section,40,len))return false;
        u32 vs=le32(section+8),va=le32(section+12),raw=le32(section+16),off=le32(section+20),attr=le32(section+36);
        u32 extent=vs>raw?vs:raw;
        if(va>image||extent>image-va||(raw&&(off<heads||off>len||raw>len-off)))return false;
        if((attr&0x20000000u)&&entry>=va&&entry-va<raw)executable=true;
    }
    if(!executable)return false;
    *out=(pe_info_t){machine,entry,count,subsystem,x64};return true;
}
static bool filename(const char*s){
    if(!s)return false;u32 n=0;while(s[n]){
        char c=s[n];if(n>=55||!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'))return false;n++;
    }return n>=5&&s[n-4]=='.'&&(s[n-3]=='e'||s[n-3]=='E')&&(s[n-2]=='x'||s[n-2]=='X')&&(s[n-1]=='e'||s[n-1]=='E');
}
bool winpack_create(winpack_read_fn rd,void*src,u32 len,const char*name,winpack_write_fn wr,void*dst){
    pe_info_t pe;if(!wr||len>0x80000000u-FEXE_HEADER-FEXE_TRAILER||!filename(name)||!winpack_pe(rd,src,len,&pe))return false;
    u8 hdr[FEXE_HEADER]={0};k_memcpy(hdr,"FEXE/1\n",7);put32(hdr+8,len);put32(hdr+12,pe.machine);
    put32(hdr+16,pe.entry);put32(hdr+20,pe.sections);put32(hdr+24,pe.subsystem);
    k_strcpy((char*)(hdr+32),name);sha256_ctx digest;sha256_init(&digest);sha256_update(&digest,hdr,sizeof hdr);
    if(!wr(dst,hdr,sizeof hdr))return false;
    static u8 chunk[5120];u32 at=0;
    while(at<len){u32 n=len-at;if(n>sizeof chunk)n=sizeof chunk;
        if(!read_exact(rd,src,at,chunk,n,len))return false;
        sha256_update(&digest,chunk,n);if(!wr(dst,chunk,n))return false;at+=n;
    }
    u8 hash[32];sha256_final(&digest,hash);return wr(dst,hash,32);
}
typedef struct{winpack_read_fn rd;void*ctx;u32 len;} slice;
static i32 payload(void*c,u32 off,u8*p,u32 n){
    slice*s=c;if(off>s->len||n>s->len-off)return -1;
    return s->rd(s->ctx,FEXE_HEADER+off,p,n);
}
bool winpack_verify(winpack_read_fn rd,void*c,u32 total,pe_info_t*out){
    u8 hdr[FEXE_HEADER],expected[32],actual[32];if(total<FEXE_HEADER+FEXE_TRAILER||!read_exact(rd,c,0,hdr,sizeof hdr,total)||!equal(hdr,(const u8*)"FEXE/1\n",7))return false;
    u32 len=le32(hdr+8);if(len!=total-FEXE_HEADER-FEXE_TRAILER||!filename((const char*)(hdr+32)))return false;
    slice s={rd,c,len};pe_info_t pe;
    if(!winpack_pe(payload,&s,len,&pe)||pe.machine!=le32(hdr+12)||pe.entry!=le32(hdr+16)||pe.sections!=le32(hdr+20)||pe.subsystem!=le32(hdr+24))return false;
    sha256_ctx hash;sha256_init(&hash);static u8 chunk[5120];u32 end=total-32u;
    for(u32 at=0;at<end;){u32 n=end-at;if(n>sizeof chunk)n=sizeof chunk;if(!read_exact(rd,c,at,chunk,n,total))return false;sha256_update(&hash,chunk,n);at+=n;}
    if(!read_exact(rd,c,end,expected,32,total))return false;
    sha256_final(&hash,actual);if(!equal(actual,expected,32))return false;if(out)*out=pe;return true;
}
