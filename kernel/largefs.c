/* LFS1 streaming extent journal, separate from PFS1/XFS1/JFS2.
 * All sector access is relative to an explicitly selected validated 0xFA
 * partition. No format, no partition writes, no reuse of incomplete extents.
 * Files have a bounded metadata index, SHA-256 and commit footer. Payload
 * verification is explicit (lfs_verify), so boot never reads gigabytes.
 * Interrupted extents with an all-zero footer can be retried from byte zero
 * for the identical path and length without allocating new disk space.
 */
#include "largefs.h"
#define INTENT 0x3146534cu
#define COMMIT 0x3143464cu
#define BLOCK 5120u
typedef struct{char path[56];u32 sector,len,seq;u8 hash[32];bool present;} entry;
static entry entries[LFS_SLOTS],abandoned[LFS_SLOTS];
static u8 header[512],footer[512],buffer[BLOCK],read_buffer[BLOCK];
static u32 cursor,capacity,sequence,used,received,blocks_written,total,current_slot,write_pos;
static bool fresh_extent;
static bool mounted,readonly,writing;
static i32 mounted_disk=-1;
static sha256_ctx digest;
static u32 rd(const u8*p){return(u32)p[0]|((u32)p[1]<<8)|((u32)p[2]<<16)|((u32)p[3]<<24);}
static void wr(u8*p,u32 n){for(u32 i=0;i<4;i++)p[i]=(u8)(n>>(8u*i));}
static bool eq(const u8*a,const u8*b,u32 n){u8 d=0;for(u32 i=0;i<n;i++)d|=a[i]^b[i];return d==0;}
static bool zero(const u8*p,u32 n){for(u32 i=0;i<n;i++)if(p[i])return false;return true;}
static bool valid_path(const char*p){
    const char*prefix="/home/falcon/Downloads/";if(!p)return false;
    while(*prefix)if(*p++!=*prefix++)return false;
    u32 n=0;while(p[n]){
        char c=p[n];if(n>=32||!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='-'||c=='_'))return false;n++;
    }
    return n&&!(n==1&&p[0]=='.')&&!(n==2&&p[0]=='.'&&p[1]=='.');
}
static i32 find(const char*p){if(!p)return -1;for(u32 i=0;i<LFS_SLOTS;i++)if(entries[i].present&&k_strcmp(entries[i].path,p)==0)return (i32)i;return -1;}
static i32 free_slot(void){for(u32 i=0;i<LFS_SLOTS;i++)if(!entries[i].present)return(i32)i;return -1;}
static bool io(u32 pos,u8*p,u32 n,bool write){
    return mounted_disk==SET.install_disk&&pos>=LFS_START&&n&&pos<capacity&&n<=capacity-pos&&diskdb_store_io(pos,p,n,write);
}
static u32 sectors(u32 n){return n/512u+(n%512u!=0u);}
static bool header_ok(void){
    u8 hash[32];sha256_hash(header,96,hash);
    return rd(header)==INTENT&&rd(header+4)!=0&&rd(header+8)<=LFS_MAX_BYTES&&
        rd(header+12)==sectors(rd(header+8))&&valid_path((const char*)(header+16))&&
        eq(hash,header+96,32);
}
static bool footer_ok(void){
    u8 hash[32];sha256_hash(footer,80,hash);
    return rd(footer)==COMMIT&&rd(footer+4)==rd(header+4)&&rd(footer+8)==rd(header+8)&&
        eq(footer+16,header+96,32)&&eq(hash,footer+80,32);
}
static void remember_abandoned(u32 pos){
    for(u32 i=0;i<LFS_SLOTS;i++)if(!abandoned[i].present){
        entry*e=&abandoned[i];e->present=true;e->sector=pos;e->len=rd(header+8);e->seq=rd(header+4);
        k_strcpy(e->path,(const char*)(header+16));return;
    }
}
static void add(u32 slot,u32 pos){
    entry*e=&entries[slot];e->present=true;e->sector=pos;e->len=rd(header+8);e->seq=rd(header+4);
    k_strcpy(e->path,(const char*)(header+16));k_memcpy(e->hash,footer+48,32);
}
bool lfs_mount(void){
    mounted=readonly=writing=false;mounted_disk=SET.install_disk;
    k_memset(entries,0,sizeof entries);k_memset(abandoned,0,sizeof abandoned);capacity=diskdb_store_capacity();cursor=LFS_START;sequence=0;
    if(capacity<=LFS_START+2u)return false;
    while(cursor+2u<=capacity){
        if(!io(cursor,header,1,false))return false;
        if(zero(header,sizeof header)){mounted=true;return true;}
        if(!header_ok()||rd(header+4)<=sequence){mounted=true;readonly=true;return true;}
        u32 n=rd(header+12);if(n>capacity-cursor-2u){mounted=true;readonly=true;return true;}
        if(!io(cursor+1u+n,footer,1,false))return false;
        if(footer_ok()){
            i32 slot=free_slot();if(slot<0||find((const char*)(header+16))>=0){mounted=true;readonly=true;return true;}
            add((u32)slot,cursor);
        }else if(zero(footer,sizeof footer))remember_abandoned(cursor);
        /* Nonzero damaged commit metadata is ambiguous: never overwrite it.
         * A zero footer proves no committed record exists at this extent. */
        sequence=rd(header+4);cursor+=n+2u;
    }
    mounted=true;return true;
}
bool lfs_ready(void){return mounted&&!readonly&&!writing&&mounted_disk==SET.install_disk;}
u64 lfs_free_bytes(void){return lfs_ready()&&cursor<=capacity&&capacity-cursor>2u?(u64)(capacity-cursor-2u)*512u:0;}
u64 lfs_retry_bytes(void){u64 n=0;if(!lfs_ready())return 0;for(u32 i=0;i<LFS_SLOTS;i++)if(abandoned[i].present)n+=abandoned[i].len;return n;}
bool lfs_exists(const char*p){return mounted&&mounted_disk==SET.install_disk&&find(p)>=0;}
bool lfs_info(u32 i,char*path,u32*len){
    if(!mounted||mounted_disk!=SET.install_disk||i>=LFS_SLOTS||!entries[i].present||!path)return false;
    k_strcpy(path,entries[i].path);if(len)*len=entries[i].len;return true;
}
bool lfs_begin(const char*path,u32 n){
    if(!lfs_ready()||!valid_path(path)||n>LFS_MAX_BYTES||find(path)>=0)return false;
    i32 slot=free_slot();u32 count=sectors(n);
    if(slot<0)return false;
    fresh_extent=true;write_pos=cursor;
    for(u32 i=0;i<LFS_SLOTS;i++){
        entry*e=&abandoned[i];if(!e->present||e->len!=n||k_strcmp(e->path,path)!=0)continue;
        /* Re-read and validate both ends immediately before reuse. No stale
         * RAM index authorizes overwriting an existing or ambiguous commit. */
        if(!io(e->sector,header,1,false)||!header_ok()||rd(header+4)!=e->seq||
           rd(header+8)!=n||k_strcmp((const char*)(header+16),path)!=0||
           !io(e->sector+1u+count,footer,1,false)||!zero(footer,512)){
            e->present=false;continue;
        }
        fresh_extent=false;write_pos=e->sector;e->present=false;break;
    }
    if(fresh_extent){
        if(sequence==0xffffffffu||cursor>capacity||capacity-cursor<2u||count>capacity-cursor-2u)return false;
        if(!io(cursor,header,1,false)||!zero(header,512)||!io(cursor+1u+count,footer,1,false)||!zero(footer,512))return false;
        k_memset(header,0,512);wr(header,INTENT);wr(header+4,sequence+1u);wr(header+8,n);wr(header+12,count);
        k_strcpy((char*)(header+16),path);sha256_hash(header,96,header+96);
        if(!io(cursor,header,1,true)){readonly=true;return false;}
    }
    total=n;received=used=blocks_written=0;current_slot=(u32)slot;sha256_init(&digest);writing=true;return true;
}
static bool flush(void){
    if(!used)return true;u32 count=sectors(used);
    if(used%512u)k_memset(buffer+used,0,count*512u-used);
    if(!io(write_pos+1u+blocks_written,buffer,count,true))return false;
    blocks_written+=count;used=0;return true;
}
static void close_extent(void){
    if(fresh_extent){sequence=rd(header+4);cursor+=rd(header+12)+2u;}
    writing=false;used=0;
}
void lfs_abort(void){
    if(!writing)return;
    if(io(write_pos+1u+rd(header+12),footer,1,false)&&zero(footer,512))remember_abandoned(write_pos);
    close_extent();
}
bool lfs_append(const u8*p,u32 n){
    if(!writing||(!p&&n)||n>total-received)return false;
    sha256_update(&digest,p,n);received+=n;
    while(n){u32 take=BLOCK-used;if(take>n)take=n;k_memcpy(buffer+used,p,take);used+=take;p+=take;n-=take;
        if(used==BLOCK&&!flush()){lfs_abort();return false;}
    }return true;
}
bool lfs_finish(void){
    if(!writing||received!=total){lfs_abort();return false;}
    if(!flush()||blocks_written!=rd(header+12)){lfs_abort();return false;}
    k_memset(footer,0,512);wr(footer,COMMIT);wr(footer+4,rd(header+4));wr(footer+8,total);
    k_memcpy(footer+16,header+96,32);sha256_final(&digest,footer+48);sha256_hash(footer,80,footer+80);
    if(!io(write_pos+1u+blocks_written,footer,1,true)){lfs_abort();return false;}
    add(current_slot,write_pos);close_extent();return true;
}
i32 lfs_read_at(const char*path,u32 offset,u8*out,u32 n){
    if(!mounted||!out||mounted_disk!=SET.install_disk)return -1;
    i32 i=find(path);if(i<0)return -1;entry*e=&entries[i];if(offset>e->len)return -1;
    if(n>e->len-offset)n=e->len-offset;if(n>0x7fffffffu)n=0x7fffffffu;
    u32 left=n;while(left){
        u32 start=offset/512u,skip=offset%512u;
        u32 count=sectors(left>BLOCK-skip?BLOCK:skip+left);if(count>10u)count=10u;
        if(!io(e->sector+1u+start,read_buffer,count,false))return -1;
        u32 take=count*512u-skip;if(take>left)take=left;
        k_memcpy(out,read_buffer+skip,take);out+=take;left-=take;offset+=take;
    }return(i32)n;
}
bool lfs_verify(const char*path){
    i32 i=find(path);if(i<0||writing)return false;
    static u8 part[BLOCK];sha256_ctx c;sha256_init(&c);u32 offset=0,n=entries[i].len;
    while(offset<n){u32 take=n-offset;if(take>sizeof part)take=sizeof part;
        if(lfs_read_at(path,offset,part,take)!=(i32)take)return false;
        sha256_update(&c,part,take);offset+=take;
    }
    u8 hash[32];sha256_final(&c,hash);return eq(hash,entries[i].hash,32);
}
